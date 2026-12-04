/*
 * Green threads, monitors and the scheduler.
 *
 * All Java threads run on one native core. Switching happens only at
 * instruction boundaries (time slice) or when a thread blocks, so no
 * locking is needed inside the VM.
 */
#include "vm.h"
#include "../platform/platform.h"
#include <stdlib.h>

uint64_t vm_time_us(void) { return plat_time_us(); }

Thread *thread_new(Object *jthread, size_t stack_slots) {
    /* The Thread struct and its Java stack live in one GC-managed long[]
     * (kept alive through the thread list), so thread stacks come out of the
     * Java heap budget rather than the small C malloc arena. */
    Thread *t = NULL;
    size_t hdr = (sizeof(Thread) + 7) & ~(size_t)7;
#ifdef PJVM_PICO
    size_t bytes = hdr + stack_slots * sizeof(Slot);
    Object *arr = vm.c_longArray ? gc_alloc_array(vm.c_longArray, (jint)((bytes + 7) / 8)) : NULL;
#else
    Object *arr = NULL;   /* host: big stacks, plenty of malloc */
#endif
    if (arr) {
        t = ARRAY_DATA(arr);
        t->in_heap = 1;
        t->stack_obj = arr;
        t->stack_base = (Slot *)((uint8_t *)t + hdr);
    } else {
        /* heap full: try the C arena */
        t = calloc(1, sizeof(Thread));
        if (t) t->stack_base = malloc(stack_slots * sizeof(Slot));
        if (t && !t->stack_base) { free(t); t = NULL; }
        if (!t) return NULL;
    }
    t->stack_end = t->stack_base + stack_slots;
    memset(t->stack_base, 0, 64 * sizeof(Slot));
    t->jthread = jthread;
    t->id = ++vm.next_thread_id;
    t->state = TS_NEW;
    /* append to list (keeps round robin order stable) */
    Thread **pp = &vm.threads;
    while (*pp) pp = &(*pp)->next;
    *pp = t;
    if (jthread) {
        *(jlong *)((uint8_t *)jthread + vm.off_Thread_vmref) = (jlong)(uintptr_t)t;
        t->daemon = *((uint8_t *)jthread + vm.off_Thread_daemon);
    }
    return t;
}

void thread_free(Thread *t) {
    Thread **pp = &vm.threads;
    while (*pp && *pp != t) pp = &(*pp)->next;
    if (*pp) *pp = t->next;
    if (t->jthread) *(jlong *)((uint8_t *)t->jthread + vm.off_Thread_vmref) = 0;
    /* release monitors still held (abrupt termination) */
    for (uint32_t i = 1; i < vm.monitor_count; i++)
        if (vm.monitors[i].owner == t) { vm.monitors[i].owner = NULL; vm.monitors[i].count = 0; }
    if (vm.current == t) vm.current = NULL;
    if (t->in_heap) return;   /* memory is reclaimed by the GC */
    free(t->stack_base);
    free(t);
}

/* ---------------- monitors ---------------- */

Monitor *monitor_get(Object *o, bool create) {
    if (o->monitor) return &vm.monitors[o->monitor];
    if (!create) return NULL;
    uint32_t idx;
    if (vm.monitor_free) {
        idx = vm.monitor_free;
        vm.monitor_free = vm.monitors[idx].next_free;
    } else {
        if (vm.monitor_count == vm.monitor_cap) {
            uint32_t nc = vm.monitor_cap ? vm.monitor_cap * 2 : 64;
            Monitor *nm = realloc(vm.monitors, nc * sizeof(Monitor));
            if (!nm) vm_fatal("out of monitors");
            vm.monitors = nm;
            vm.monitor_cap = nc;
            if (vm.monitor_count == 0) vm.monitor_count = 1;  /* index 0 unused */
        }
        idx = vm.monitor_count++;
    }
    Monitor *m = &vm.monitors[idx];
    m->owner = NULL;
    m->count = 0;
    m->obj = o;
    m->next_free = 0;
    o->monitor = idx;
    return m;
}

void monitor_free_for(Object *o) {
    uint32_t idx = o->monitor;
    if (!idx || idx >= vm.monitor_count) return;
    Monitor *m = &vm.monitors[idx];
    m->obj = NULL;
    m->owner = NULL;
    m->next_free = vm.monitor_free;
    vm.monitor_free = idx;
    o->monitor = 0;
}

bool monitor_enter(Thread *t, Object *o) {
    Monitor *m = monitor_get(o, true);
    if (!m->owner) { m->owner = t; m->count = 1; return true; }
    if (m->owner == t) { m->count++; return true; }
    return false;
}

int monitor_exit(Thread *t, Object *o) {
    Monitor *m = monitor_get(o, false);
    if (!m || m->owner != t) return -1;
    if (--m->count == 0) m->owner = NULL;
    return 0;
}

bool monitor_owned(Thread *t, Object *o) {
    Monitor *m = monitor_get(o, false);
    return m && m->owner == t;
}

/* Object.wait implementation; see natives for the re-entry protocol. */
int obj_wait(Thread *t, Object *o, jlong ms) {
    if (t->phase == 0) {
        Monitor *m = monitor_get(o, false);
        if (!m || m->owner != t) {
            throw_new(t, "java/lang/IllegalMonitorStateException", "current thread is not owner");
            return NAT_EXC;
        }
        if (t->interrupted) {
            t->interrupted = 0;
            throw_new(t, "java/lang/InterruptedException", NULL);
            return NAT_EXC;
        }
        t->saved_count = m->count;
        m->owner = NULL;
        m->count = 0;
        t->state = TS_WAITING;
        t->wait_obj = o;
        t->timed = ms > 0;
        t->wake_time = vm_time_us() + (uint64_t)ms * 1000;
        t->notified = 0;
        t->phase = 1;
        return NAT_BLOCK;
    }
    t->phase = 0;
    if (t->interrupted) {
        t->interrupted = 0;
        throw_new(t, "java/lang/InterruptedException", NULL);
        return NAT_EXC;
    }
    return NAT_OK;
}

int obj_notify(Thread *t, Object *o, bool all) {
    if (!monitor_owned(t, o)) {
        throw_new(t, "java/lang/IllegalMonitorStateException", "current thread is not owner");
        return NAT_EXC;
    }
    for (Thread *w = vm.threads; w; w = w->next) {
        if (w->state == TS_WAITING && w->wait_obj == o) {
            w->state = TS_REACQUIRE;
            w->notified = 1;
            if (!all) break;
        }
    }
    return NAT_OK;
}

/* ---------------- scheduler ---------------- */

static bool try_make_runnable(Thread *t, uint64_t now) {
    switch (t->state) {
    case TS_RUNNABLE:
        return true;
    case TS_BLOCKED: {
        Monitor *m = monitor_get(t->wait_obj, false);
        if (!m || !m->owner || m->owner == t) {
            t->state = TS_RUNNABLE;
            t->wait_obj = NULL;
            return true;
        }
        return false;
    }
    case TS_WAITING:
        if (t->interrupted || (t->timed && now >= t->wake_time)) t->state = TS_REACQUIRE;
        else return false;
        /* fall through */
    case TS_REACQUIRE: {
        Monitor *m = monitor_get(t->wait_obj, true);
        if (!m->owner) {
            m->owner = t;
            m->count = t->saved_count;
            t->wait_obj = NULL;
            t->state = TS_RUNNABLE;
            return true;
        }
        return false;
    }
    case TS_SLEEPING:
    case TS_IOWAIT:
        if (now >= t->wake_time || t->interrupted) { t->state = TS_RUNNABLE; return true; }
        if (t->state == TS_IOWAIT && plat_key_available()) { t->state = TS_RUNNABLE; return true; }
        return false;
    default:
        return false;
    }
}

Thread *sched_next(void) {
    for (;;) {
        if (vm.exit_requested) return NULL;
        /* any live non-daemon thread? */
        bool live = false;
        for (Thread *t = vm.threads; t; t = t->next)
            if (t->state != TS_TERMINATED && !t->daemon) { live = true; break; }
        if (!live) return NULL;

        uint64_t now = vm_time_us();
        Thread *start = vm.current && vm.current->next ? vm.current->next : vm.threads;
        Thread *t = start;
        do {
            if (t->state != TS_TERMINATED && try_make_runnable(t, now)) return t;
            t = t->next ? t->next : vm.threads;
        } while (t != start);

        /* nothing runnable: sleep until the earliest timed wake-up */
        uint64_t earliest = UINT64_MAX;
        bool any_timed = false;
        for (Thread *k = vm.threads; k; k = k->next) {
            if (k->state == TS_SLEEPING || k->state == TS_IOWAIT || (k->state == TS_WAITING && k->timed)) {
                any_timed = true;
                if (k->wake_time < earliest) earliest = k->wake_time;
            }
        }
        if (!any_timed) {
            bool blocked = false;
            for (Thread *k = vm.threads; k; k = k->next)
                if (k->state == TS_BLOCKED || k->state == TS_REACQUIRE || k->state == TS_WAITING) blocked = true;
            if (blocked) {
                vm_printf("\n*** deadlock: all threads are waiting\n");
                return NULL;
            }
            return NULL;
        }
        uint64_t d = earliest > now ? earliest - now : 0;
        if (d > 20000) d = 20000;
        if (d) plat_idle((uint32_t)d);
        if (plat_break_pressed()) {
            vm_printf("\n^C\n");
            vm.exit_requested = 1;
            vm.exit_code = 130;
        }
    }
}
