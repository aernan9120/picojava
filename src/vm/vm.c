/*
 * VM lifecycle: initialise, run a main class, tear down.
 * The VM can be run repeatedly (the launcher runs one program after another).
 */
#include "vm.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>

extern jmp_buf vm_abort_jmp;
extern volatile int vm_abort_armed;

void interp_reset_caches(void);
void indy_reset(void);
void io_close_all(void);
void io_console_reset(void);

/* release the C-heap tables of a finished run (keeps the malloc arena free
 * for the launcher and the next program) */
static void vm_release(void) {
    while (vm.threads) thread_free(vm.threads);
    io_close_all();
    free(vm.monitors);
    vm.monitors = NULL;
    vm.monitor_count = vm.monitor_cap = vm.monitor_free = 0;
    free(vm.intern_table);
    vm.intern_table = NULL;
    vm.intern_size = vm.intern_count = 0;
}

static void vm_reset_state(void) {
    /* free malloc'd structures from a previous run */
    while (vm.threads) thread_free(vm.threads);
    free(vm.monitors);
    free(vm.intern_table);
    memset(&vm, 0, sizeof vm);
    interp_reset_caches();
    indy_reset();
    io_close_all();
    io_console_reset();
}

int vm_run_main(const VMOptions *opt, const char *main_class, int argc, char **argv) {
    volatile int stack_marker = 0;
    vm_reset_state();
    if (setjmp(vm_abort_jmp)) {
        /* vm_fatal() unwound to here: drop all VM state, report failure */
        plat_console_flush();
        vm_release();
        return 70;
    }
    vm_abort_armed = 1;
    vm.c_stack_top = (void *)(&stack_marker + 1);
    vm.verbose = opt->verbose;
    vm.start_time_us = plat_time_us();

    meta_init(opt->meta_base, opt->meta_size);
    heap_init(opt->heap_base, opt->heap_size);
    sym_init();
    natives_init();
    class_init_system();

    vm.user_dir = meta_strdup(opt->user_dir ? opt->user_dir : "/");
    if (opt->classpath) {
        char *cp = meta_strdup(opt->classpath);
        char *save = NULL;
        for (char *e = strtok_r(cp, ":;", &save); e; e = strtok_r(NULL, ":;", &save)) classpath_add(e);
    }

    /* preallocated OutOfMemoryError */
    Class *oomc = class_load_c(NULL, "java/lang/OutOfMemoryError");
    if (!oomc) vm_fatal("no OutOfMemoryError");
    vm.oom_error = gc_alloc_object(oomc);

    /* main thread */
    Object *jt = gc_alloc_object(vm.c_Thread);
    vm.main_thread_obj = jt;
    *(Object **)((uint8_t *)jt + vm.off_Thread_name) = str_new_c(NULL, "main");
    *(jint *)((uint8_t *)jt + vm.off_Thread_priority) = 5;
    Thread *t = thread_new(jt, opt->main_stack_slots ? opt->main_stack_slots : PJVM_MAIN_STACK_SLOTS);
    if (!t) vm_fatal("cannot create main thread");
    vm.current = t;

    /* String[] args */
    Object *jargs = gc_alloc_array(vm.c_StringArray, argc);
    for (int i = 0; i < argc; i++) {
        Object *s = str_new_c(t, argv[i]);
        ((Object **)ARRAY_DATA(jargs))[i] = s;
    }
    char cname[256];
    snprintf(cname, sizeof cname, "%s", main_class);
    for (char *p = cname; *p; p++) if (*p == '/') *p = '.';
    Object *jname = str_new_c(t, cname);

    Class *boot = class_load_c(t, "picocalc/internal/Boot");
    if (!boot) vm_fatal("no Boot class");
    Method *bm = class_find_method_c(boot, "main", "(Ljava/lang/String;[Ljava/lang/String;)V");
    if (!bm) vm_fatal("no Boot.main");
    t->stack_base[0].ref = jname;
    t->stack_base[1].ref = jargs;
    if (!push_frame(t, bm, t->stack_base)) vm_fatal("stack");
    t->state = TS_RUNNABLE;

    int code = interp_run();
    if (vm.exit_code == 0 && code) vm.exit_code = code;
    plat_console_flush();
    vm_log("[vm exit %d, %u GCs, heap free %u KB, meta %u KB]\n", vm.exit_code, (unsigned)vm.gc_count,
           (unsigned)(heap_free_bytes() / 1024), (unsigned)(meta_used() / 1024));
    if (vm.verbose) {
        size_t cp = 0, me = 0, fi = 0, vt = 0, cl = 0, st = 0, nm = 0, nf = 0, nv = 0, ns = 0; int nc = 0;
        for (Class *c = vm.classes; c; c = c->next) {
            nc++; cl += sizeof(Class);
            nm += c->n_methods; nf += c->n_fields; nv += c->vtable_len; ns += c->n_cp_slots;
            cp += c->n_cp_slots * sizeof(void *);
            me += c->n_methods * sizeof(Method);
            fi += c->n_fields * sizeof(Field);
            vt += c->vtable_len * sizeof(void *);
            st += c->statics_size;
        }
        vm_log("[classes %d: Class %u, cp_cache %u, methods %u, fields %u, vtables %u, statics %u]\n", nc,
               (unsigned)cl, (unsigned)cp, (unsigned)me, (unsigned)fi, (unsigned)vt, (unsigned)st);
        vm_log("[counts: methods %u, fields %u, vtable slots %u, cp slots %u, symbols %u]\n", (unsigned)nm,
               (unsigned)nf, (unsigned)nv, (unsigned)ns, (unsigned)sym_count());
    }
    vm_abort_armed = 0;
    int rc = vm.exit_code;
    vm_release();
    return rc;
}
