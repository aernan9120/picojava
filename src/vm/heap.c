/*
 * Java heap: segregated free-list allocator with a bump region and a
 * non-moving mark & sweep collector.
 *
 * Roots are found precisely in VM structures (class statics, interned
 * strings, ...) and conservatively on Java thread stacks and the C stack,
 * so native code can hold plain Object* pointers in local variables.
 */
#include "vm.h"
#include <stdio.h>
#include "../platform/platform.h"
#include <setjmp.h>
#include <stdlib.h>

#define GRAN 8
#define FREE_TAG   ((Class *)(uintptr_t)1)
#define PINNED_TAG ((Class *)(uintptr_t)2)

typedef struct FreeChunk {
    Class            *tag;
    size_t            size;
    struct FreeChunk *next;
} FreeChunk;

typedef struct PinnedHdr {
    Class *tag;
    size_t size;
} PinnedHdr;
#define PINNED_HDR_SIZE 16

#define MIN_CHUNK (((sizeof(FreeChunk) + GRAN - 1) / GRAN) * GRAN)
#define NBINS 64          /* exact bins for sizes 8..504 */
#define BIN_MAX ((NBINS - 1) * GRAN)

static uint8_t  *heap_start, *heap_end;
static uint32_t *start_bits, *mark_bits;
static size_t    n_granules, bitmap_words;
static FreeChunk *bins[NBINS];
static FreeChunk *large_list;
static uint8_t  *bump, *bump_end;
static size_t    free_bytes;

#define MARK_STACK_SIZE 2048
static Object **mark_stack;
static int     mark_sp;
static bool    mark_overflow;

#define MAX_EXTRA_ROOTS 32
static Object **extra_roots[MAX_EXTRA_ROOTS];
static int      n_extra_roots;

#define MAX_REFS 512
static Object *discovered_refs[MAX_REFS];
static int     n_discovered;
Class *g_reference_class;
uint32_t g_referent_offset;

static inline size_t gidx(const void *p) { return (size_t)((const uint8_t *)p - heap_start) / GRAN; }
static inline void bit_set(uint32_t *bm, size_t i) { bm[i >> 5] |= 1u << (i & 31); }
static inline void bit_clr(uint32_t *bm, size_t i) { bm[i >> 5] &= ~(1u << (i & 31)); }
static inline bool bit_get(const uint32_t *bm, size_t i) { return (bm[i >> 5] >> (i & 31)) & 1; }

void heap_init(void *base, size_t size) {
    uintptr_t b = ((uintptr_t)base + 15) & ~(uintptr_t)15;
    size -= b - (uintptr_t)base;
    size -= 64;
    /* bytes per granule: 8 heap + 2 bits */
    n_granules = (size * 8) / (GRAN * 8 + 2);
    n_granules &= ~(size_t)31;
    bitmap_words = n_granules / 32;
    start_bits = (uint32_t *)b;
    mark_bits = start_bits + bitmap_words;
    heap_start = (uint8_t *)(((uintptr_t)(mark_bits + bitmap_words) + 15) & ~(uintptr_t)15);
    heap_end = heap_start + n_granules * GRAN;
    memset(start_bits, 0, bitmap_words * 4 * 2);
    memset(bins, 0, sizeof bins);
    large_list = NULL;
    bump = heap_start;
    bump_end = heap_end;
    free_bytes = (size_t)(heap_end - heap_start);
    if (!mark_stack) mark_stack = malloc(sizeof(Object *) * MARK_STACK_SIZE);
    if (!mark_stack) vm_fatal("no memory for mark stack");
    n_extra_roots = 0;
    g_reference_class = NULL;
}

size_t heap_free_bytes(void) { return free_bytes; }
size_t heap_total_bytes(void) { return (size_t)(heap_end - heap_start); }
size_t heap_largest_free(void) {
    size_t best = (size_t)(bump_end - bump);
    for (FreeChunk *f = large_list; f; f = f->next) if (f->size > best) best = f->size;
    return best;
}

void gc_add_root(Object **slot) {
    if (n_extra_roots < MAX_EXTRA_ROOTS) extra_roots[n_extra_roots++] = slot;
}

size_t object_size(Object *o) {
    Class *c = o->cls;
    size_t s;
    if (c == FREE_TAG) return ((FreeChunk *)o)->size;
    if (c == PINNED_TAG) return ((PinnedHdr *)o)->size;
    if (c->is_array) s = ARRAY_DATA_OFFSET + (size_t)((Array *)o)->length * c->elem_size;
    else s = c->instance_size;
    s = (s + GRAN - 1) & ~(size_t)(GRAN - 1);
    if (s < MIN_CHUNK) s = MIN_CHUNK;
    return s;
}

static void free_list_add(uint8_t *p, size_t size) {
    FreeChunk *f = (FreeChunk *)p;
    f->tag = FREE_TAG;
    f->size = size;
    bit_set(start_bits, gidx(p));
    if (size <= BIN_MAX) {
        f->next = bins[size / GRAN];
        bins[size / GRAN] = f;
    } else {
        f->next = large_list;
        large_list = f;
    }
}

static void *raw_alloc(size_t size) {
    /* exact bin */
    if (size <= BIN_MAX) {
        FreeChunk *f = bins[size / GRAN];
        if (f) {
            bins[size / GRAN] = f->next;
            free_bytes -= size;
            return f;
        }
    }
    /* bump region */
    size_t avail = (size_t)(bump_end - bump);
    if (avail == size || avail >= size + MIN_CHUNK) {
        uint8_t *p = bump;
        bump += size;
        bit_set(start_bits, gidx(p));
        free_bytes -= size;
        return p;
    }
    /* larger bins, split */
    if (size <= BIN_MAX) {
        for (size_t b = size / GRAN + MIN_CHUNK / GRAN; b < NBINS; b++) {
            FreeChunk *f = bins[b];
            if (f) {
                bins[b] = f->next;
                size_t total = f->size;
                free_list_add((uint8_t *)f + size, total - size);
                free_bytes -= size;
                return f;
            }
        }
    }
    /* large list first fit */
    FreeChunk **pp = &large_list;
    while (*pp) {
        FreeChunk *f = *pp;
        if (f->size == size || f->size >= size + MIN_CHUNK) {
            *pp = f->next;
            size_t total = f->size;
            if (total > size) free_list_add((uint8_t *)f + size, total - size);
            free_bytes -= size;
            return f;
        }
        pp = &f->next;
    }
    return NULL;
}

static void *alloc_with_gc(size_t size) {
    size = (size + GRAN - 1) & ~(size_t)(GRAN - 1);
    if (size < MIN_CHUNK) size = MIN_CHUNK;
    void *p = raw_alloc(size);
    if (!p) {
        gc_collect();
        p = raw_alloc(size);
        if (!p) {
            /* about to report OutOfMemoryError: say where on the debug channel */
            char b[64];
            int n = snprintf(b, sizeof b, "[OOM: %u bytes requested]\n", (unsigned)size);
            plat_debug_write(b, (size_t)n);
            vm_dump_where(plat_debug_write);
        }
    }
    if (p) memset(p, 0, size);
    return p;
}

Object *gc_alloc_object(Class *cls) {
    Object *o = alloc_with_gc(cls->instance_size);
    if (!o) return NULL;
    o->cls = cls;
    return o;
}

Object *gc_alloc_array(Class *arr_cls, jint len) {
    size_t sz = ARRAY_DATA_OFFSET + (size_t)len * arr_cls->elem_size;
    if ((uint64_t)len * arr_cls->elem_size > (uint64_t)(heap_end - heap_start)) return NULL;
    Array *a = alloc_with_gc(sz);
    if (!a) return NULL;
    a->hdr.cls = arr_cls;
    a->length = len;
    return (Object *)a;
}

void *gc_alloc_pinned(size_t size) {
    size_t total = PINNED_HDR_SIZE + size;
    PinnedHdr *h = alloc_with_gc(total);
    if (!h) return NULL;
    total = (total + GRAN - 1) & ~(size_t)(GRAN - 1);
    if (total < MIN_CHUNK) total = MIN_CHUNK;
    h->tag = PINNED_TAG;
    h->size = total;
    return (uint8_t *)h + PINNED_HDR_SIZE;
}

/* Permanently remove `size` bytes from the top of the heap (for metaspace),
 * if the top of the heap is free. Keeping metadata in one contiguous block at
 * the end avoids fragmenting the heap with pinned chunks. */
static void *take_top_raw(size_t size) {
    if (bump_end == heap_end) {
        size_t avail = (size_t)(bump_end - bump), left = avail - size;
        if (avail >= size && (left == 0 || left >= MIN_CHUNK)) {
            bump_end -= size;
            heap_end -= size;
            free_bytes -= size;
            return heap_end;
        }
        return NULL;
    }
    FreeChunk **lists[NBINS + 1];
    for (int i = 0; i < NBINS; i++) lists[i] = &bins[i];
    lists[NBINS] = &large_list;
    for (int i = 0; i <= NBINS; i++) {
        for (FreeChunk **pp = lists[i]; *pp; pp = &(*pp)->next) {
            FreeChunk *f = *pp;
            if ((uint8_t *)f + f->size != heap_end) continue;
            size_t left = f->size - size;
            if (f->size < size || (left && left < MIN_CHUNK)) return NULL;
            *pp = f->next;
            if (left) free_list_add((uint8_t *)f, left);
            else bit_clr(start_bits, gidx(f));
            heap_end -= size;
            free_bytes -= size;
            return heap_end;
        }
    }
    return NULL;
}

/* take `*size` bytes (or at least `min`) off the top; GC once if needed */
void *heap_take_top(size_t *size, size_t min) {
    size_t want = (*size + GRAN - 1) & ~(size_t)(GRAN - 1);
    min = (min + GRAN - 1) & ~(size_t)(GRAN - 1);
    for (int pass = 0; pass < 2; pass++) {
        if (pass) gc_collect();
        void *p = take_top_raw(want);
        if (p) { *size = want; return p; }
        if (min < want && (p = take_top_raw(min))) { *size = min; return p; }
    }
    return NULL;
}

/* give the tail of a pinned block back to the heap */
void gc_pinned_shrink(void *p, size_t new_size) {
    PinnedHdr *h = (PinnedHdr *)((uint8_t *)p - PINNED_HDR_SIZE);
    size_t total = (PINNED_HDR_SIZE + new_size + GRAN - 1) & ~(size_t)(GRAN - 1);
    if (total < MIN_CHUNK) total = MIN_CHUNK;
    if (h->size < total + MIN_CHUNK) return;
    free_list_add((uint8_t *)h + total, h->size - total);
    free_bytes += h->size - total;
    h->size = total;
}

bool heap_is_object(const void *p) {
    const uint8_t *b = p;
    if (b < heap_start || b >= heap_end) return false;
    if (((uintptr_t)(b - heap_start)) & (GRAN - 1)) return false;
    if (b >= bump && b < bump_end) return false;
    if (!bit_get(start_bits, gidx(b))) return false;
    Class *c = ((const Object *)b)->cls;
    return c != FREE_TAG && c != PINNED_TAG && c != NULL;
}

/* find the block containing an (interior) pointer */
static Object *find_block(const void *p) {
    const uint8_t *b = p;
    if (b < heap_start || b >= heap_end) return NULL;
    if (b >= bump && b < bump_end) return NULL;
    size_t g = gidx(b);
    /* scan back for a start bit */
    for (;;) {
        uint32_t w = start_bits[g >> 5] & (0xffffffffu >> (31 - (g & 31)));
        if (w) {
            g = (g & ~(size_t)31) + (31 - __builtin_clz(w));
            break;
        }
        if (g < 32) return NULL;
        g = (g & ~(size_t)31) - 1;
    }
    Object *o = (Object *)(heap_start + g * GRAN);
    if (o->cls == FREE_TAG || o->cls == PINNED_TAG || o->cls == NULL) return NULL;
    if ((const uint8_t *)o + object_size(o) <= b) return NULL;
    return o;
}

/* ---------------- marking ---------------- */

static inline void mark_push(Object *o) {
    size_t g = gidx(o);
    if (bit_get(mark_bits, g)) return;
    bit_set(mark_bits, g);
    if (mark_sp < MARK_STACK_SIZE) mark_stack[mark_sp++] = o;
    else mark_overflow = true;
}

static inline void mark_ref(Object *o) {
    if (o && (uint8_t *)o >= heap_start && (uint8_t *)o < heap_end) mark_push(o);
}

static inline void mark_conservative(uintptr_t v) {
    if (heap_is_object((void *)v)) mark_push((Object *)v);
}

static void scan_object(Object *o) {
    Class *c = o->cls;
    if (c->is_array) {
        if (c->elem_type == T_OBJECT) {
            Object **e = ARRAY_DATA(o);
            jint n = ((Array *)o)->length;
            for (jint i = 0; i < n; i++) mark_ref(e[i]);
        }
        return;
    }
    for (int i = 0; i < c->n_ref_offsets; i++)
        mark_ref(*(Object **)((uint8_t *)o + c->ref_offsets[i]));
    if (g_reference_class && c != g_reference_class && class_is_subclass(c, g_reference_class)) {
        if (n_discovered < MAX_REFS) discovered_refs[n_discovered++] = o;
        else mark_ref(*(Object **)((uint8_t *)o + g_referent_offset));
    }
}

static void drain(void) {
    for (;;) {
        while (mark_sp > 0) scan_object(mark_stack[--mark_sp]);
        if (!mark_overflow) break;
        mark_overflow = false;
        /* rescan heap for marked objects */
        uint8_t *p = heap_start;
        while (p < heap_end) {
            if (p == bump) { p = bump_end; continue; }
            Object *o = (Object *)p;
            size_t sz = object_size(o);
            if (o->cls != FREE_TAG && o->cls != PINNED_TAG && bit_get(mark_bits, gidx(p))) {
                scan_object(o);
                while (mark_sp > 0) scan_object(mark_stack[--mark_sp]);
            }
            p += sz;
        }
    }
}

static void scan_range_conservative(const void *lo, const void *hi, bool interior) {
    uintptr_t a = ((uintptr_t)lo + sizeof(void *) - 1) & ~(uintptr_t)(sizeof(void *) - 1);
    for (const uintptr_t *w = (const uintptr_t *)a; (const void *)w < hi; w++) {
        uintptr_t v = *w;
        if (v < (uintptr_t)heap_start || v >= (uintptr_t)heap_end) continue;
        if (interior) {
            Object *o = find_block((void *)v);
            if (o) mark_push(o);
        } else mark_conservative(v);
    }
}

static Slot *thread_stack_top(Thread *t) {
    if (!t->frame) return t->stack_base + 64 < t->stack_end ? t->stack_base + 64 : t->stack_end;
    Slot *top = t->frame->stack + t->frame->m->max_stack + 64;
    if (t->frame->sp && t->frame->sp + 64 > top) top = t->frame->sp + 64;
    if (top > t->stack_end) top = t->stack_end;
    return top;
}

static __attribute__((noinline)) void scan_c_stack(void) {
    jmp_buf regs;
    setjmp(regs);
    volatile uintptr_t marker = 0;
    void *lo = (void *)&marker;
    void *hi = vm.c_stack_top;
    if (lo > hi) { void *t = lo; lo = hi; hi = t; }
    scan_range_conservative(&regs, (uint8_t *)&regs + sizeof regs, true);
    scan_range_conservative(lo, hi, true);
}

static void mark_roots(void) {
    /* threads */
    for (Thread *t = vm.threads; t; t = t->next) {
        mark_ref(t->jthread);
        mark_ref(t->exception);
        mark_ref(t->wait_obj);
        mark_ref(t->stack_obj);
        scan_range_conservative(t->stack_base, thread_stack_top(t), false);
        for (Frame *f = t->frame; f; f = f->prev) {
            mark_ref(f->lock);
            mark_ref(f->ret_obj);
        }
        drain();
    }
    /* classes */
    for (Class *c = vm.classes; c; c = c->next) {
        mark_ref(c->mirror);
        for (int i = 0; c->statics && c->static_ref_offsets && i < c->n_static_refs; i++)
            mark_ref(*(Object **)(c->statics + c->static_ref_offsets[i]));
        drain();
    }
    /* interned strings */
    for (uint32_t i = 0; i < vm.intern_size; i++) mark_ref(vm.intern_table[i]);
    drain();
    mark_ref(vm.oom_error);
    mark_ref(vm.main_thread_obj);
    for (int i = 0; i < n_extra_roots; i++) mark_ref(*extra_roots[i]);
    drain();
    scan_c_stack();
    drain();
}

static void process_references(void) {
    for (int i = 0; i < n_discovered; i++) {
        Object *r = discovered_refs[i];
        Object **slot = (Object **)((uint8_t *)r + g_referent_offset);
        Object *ref = *slot;
        if (ref && (uint8_t *)ref >= heap_start && (uint8_t *)ref < heap_end &&
            !bit_get(mark_bits, gidx(ref)))
            *slot = NULL;
    }
    n_discovered = 0;
}

/* ---------------- sweeping ---------------- */

static void sweep(void) {
    memset(bins, 0, sizeof bins);
    large_list = NULL;
    free_bytes = 0;
    uint8_t *best = NULL;
    size_t best_size = 0;
    uint8_t *p = heap_start;
    uint8_t *run = NULL;
    while (p < heap_end) {
        Object *o = (Object *)p;
        size_t sz = object_size(o);
        size_t g = gidx(p);
        bool live;
        if (o->cls == FREE_TAG) live = false;
        else if (o->cls == PINNED_TAG) live = true;
        else {
            live = bit_get(mark_bits, g);
            if (!live && o->monitor) monitor_free_for(o);
        }
        if (live) {
            if (run) {
                size_t rs = (size_t)(p - run);
                free_list_add(run, rs);
                free_bytes += rs;
                if (rs > best_size) { best_size = rs; best = run; }
                run = NULL;
            }
        } else {
            if (!run) run = p;
            else bit_clr(start_bits, g);
        }
        p += sz;
    }
    if (run) {
        size_t rs = (size_t)(heap_end - run);
        free_list_add(run, rs);
        free_bytes += rs;
        /* the run at the top of the heap becomes the bump region: objects then
         * grow up into it while metaspace (heap_take_top) grows down from the
         * end, which keeps metadata from fragmenting the heap */
        if (rs > BIN_MAX) { best_size = rs; best = run; }
        else if (rs > best_size) { best_size = rs; best = run; }
    }
    /* turn the chosen free chunk into the bump region */
    bump = bump_end = heap_start;
    if (best && best_size > BIN_MAX) {
        FreeChunk **pp = &large_list;
        while (*pp && (uint8_t *)*pp != best) pp = &(*pp)->next;
        if (*pp) {
            *pp = ((FreeChunk *)best)->next;
            bit_clr(start_bits, gidx(best));
            bump = best;
            bump_end = best + best_size;
        }
    }
}

extern volatile const char *vm_where;
void gc_collect(void) {
    vm_where = "gc mark";
    uint64_t t0 = plat_time_us();
    /* close the bump region so the heap is fully walkable */
    if (bump < bump_end) {
        size_t rs = (size_t)(bump_end - bump);
        if (rs >= MIN_CHUNK) {
            FreeChunk *f = (FreeChunk *)bump;
            f->tag = FREE_TAG;
            f->size = rs;
            bit_set(start_bits, gidx(bump));
        }
        bump = bump_end = heap_start;
    }
    memset(mark_bits, 0, bitmap_words * 4);
    mark_sp = 0;
    mark_overflow = false;
    n_discovered = 0;
    mark_roots();
    vm_where = "gc sweep";
    process_references();
    sweep();
    vm_where = "gc done";
    vm.gc_count++;
    vm_log("[GC #%u: %u KB free, %u us]\n", (unsigned)vm.gc_count,
           (unsigned)(free_bytes / 1024), (unsigned)(plat_time_us() - t0));
}
