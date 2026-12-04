/*
 * Host launcher:  pjvm [-v] [--sd DIR] [-cp PATH] MainClass [args...]
 *                 pjvm [-v] [--sd DIR] -jar app.jar [args...]
 * Paths given to -cp / -jar are relative to the SD root (like on the device).
 */
#include "../../vm/vm.h"
#include "../../vm/jar.h"
#include "../platform.h"
#include "../../ide/ide.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

static void dump_stacks(int sig) {
    (void)sig;
    for (Thread *t = vm.threads; t; t = t->next) {
        fprintf(stderr, "--- thread %u state %d%s\n", t->id, t->state, t == vm.current ? " (current)" : "");
        for (Frame *f = t->frame; f; f = f->prev)
            fprintf(stderr, "  %.*s.%.*s%.*s pc=%d line=%d\n", f->m->cls->name->len, f->m->cls->name->str,
                    f->m->name->len, f->m->name->str, f->m->desc->len, f->m->desc->str,
                    f->m->code ? (int)(f->pc - f->m->code) : -1, f->m->code ? method_line_number(f->m, (uint32_t)(f->pc - f->m->code)) : -1);
    }
}

void host_init(void);
void host_set_sd_root(const char *p);

static void ide_run(const char *dir, const char *main_class) {
    VMOptions o = {0};
    plat_memory_regions(&o.heap_base, &o.heap_size, &o.meta_base, &o.meta_size);
    o.classpath = dir;
    o.user_dir = dir;
    printf("\033[0m\033[2J\033[H");
    fflush(stdout);
    int rc = vm_run_main(&o, main_class, 0, NULL);
    printf("\n\033[96m[program exited with code %d] press any key\033[0m", rc);
    fflush(stdout);
    while (plat_key_event() >= 0) {}
    for (;;) { int k = plat_key_event(); if (k >= 0 && !(k & KEV_RELEASE)) break; plat_idle(10000); }
}

int main(int argc, char **argv) {
    const char *cp = "/";
    const char *jar = NULL;
    int verbose = 0;
    int i = 1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-v")) verbose = 1;
        else if (!strcmp(argv[i], "--sd") && i + 1 < argc) host_set_sd_root(argv[++i]);
        else if ((!strcmp(argv[i], "-cp") || !strcmp(argv[i], "-classpath")) && i + 1 < argc) cp = argv[++i];
        else if (!strcmp(argv[i], "-jar") && i + 1 < argc) { jar = argv[++i]; i++; break; }
        else if (!strcmp(argv[i], "--ide")) {
            host_init();
            extern void host_raw_signals(void);
            host_raw_signals();
            IdeHooks h = {ide_run};
            ide_main(&h);
            printf("\033[0m\033[2J\033[H(F10: the app launcher exists only on the device)\n");
            return 0;
        }
        else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    char mainbuf[256];
    const char *main_class;
    if (jar) {
        cp = jar;
        main_class = NULL;
    } else {
        if (i >= argc) {
            fprintf(stderr, "usage: pjvm [-v] [--sd DIR] [-cp PATH] MainClass [args] | -jar file.jar\n");
            return 2;
        }
        main_class = argv[i++];
    }
    host_init();
    signal(SIGQUIT, dump_stacks);
    VMOptions o = {0};
    plat_memory_regions(&o.heap_base, &o.heap_size, &o.meta_base, &o.meta_size);
    o.classpath = cp;
    o.user_dir = "/";
    o.verbose = verbose;
    if (jar) {
        /* need the VM's meta allocator for jar_open: read the manifest via a temporary VM-less path */
        meta_init(o.meta_base, o.meta_size);
        heap_init(o.heap_base, o.heap_size);
        void *j = jar_open(jar);
        if (!j || !jar_main_class(j, mainbuf, sizeof mainbuf)) {
            fprintf(stderr, "no Main-Class in %s\n", jar);
            return 1;
        }
        main_class = mainbuf;
    }
    return vm_run_main(&o, main_class, argc - i, argv + i);
}
