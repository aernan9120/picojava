#include "vm.h"
#include "../platform/platform.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>

VM vm;
volatile const char *vm_where;

void vm_printf(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n >= (int)sizeof buf) n = sizeof buf - 1;
    plat_console_write(buf, (size_t)n);
}

void vm_log(const char *fmt, ...) {
    if (!vm.verbose) return;
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n >= (int)sizeof buf) n = sizeof buf - 1;
    plat_debug_write(buf, (size_t)n);
}

/* A fatal VM error aborts the running program and unwinds back to
 * vm_run_main (which returns to the launcher) instead of halting the device. */
jmp_buf vm_abort_jmp;
volatile int vm_abort_armed;

/* print the current thread's Java frames and the heap state */
void vm_dump_where(void (*out)(const char *, size_t)) {
    char buf[200];
    int n;
    Thread *t = vm.current;
    int nf = 0;
    for (Frame *f = t ? t->frame : NULL; f && nf < 8; f = f->prev, nf++) {
        Method *m = f->m;
        int pc = (m->code && !(m->flags & MF_LAMBDA) && f->pc) ? (int)(f->pc - m->code) : -1;
        n = snprintf(buf, sizeof buf, "  at %.*s.%.*s line %d\n", m->cls->name->len, m->cls->name->str,
                     m->name->len, m->name->str, pc >= 0 ? method_line_number(m, (uint32_t)pc) : -1);
        if (n > 0) out(buf, (size_t)n < sizeof buf ? (size_t)n : sizeof buf - 1);
    }
    int k = 0;
    for (Thread *x = vm.threads; x; x = x->next) k++;
    n = snprintf(buf, sizeof buf, "  [heap free %u, largest %u, meta %u, GCs %u, threads %d]\n",
                 (unsigned)heap_free_bytes(), (unsigned)heap_largest_free(), (unsigned)meta_used(),
                 (unsigned)vm.gc_count, k);
    if (n > 0) out(buf, (size_t)n);
}

void vm_fatal(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof buf) n = sizeof buf - 1;
    plat_console_write("\n*** JVM error: ", 16);
    if (n > 0) plat_console_write(buf, (size_t)n);
    plat_console_write("\n", 1);
    if (vm_abort_armed) {
        vm_dump_where(plat_console_write);
    }
    plat_console_flush();
    if (vm_abort_armed) {
        vm_abort_armed = 0;
        longjmp(vm_abort_jmp, 1);
    }
#ifdef PJVM_PICO
    plat_console_write("Press any key to reboot.\n", 25);
    while (plat_key_event() >= 0) {}
    for (;;) {
        int ev = plat_key_event();
        if (ev >= 0 && !(ev & 0x100)) plat_reset();
        plat_idle(10000);
    }
#else
    exit(70);
#endif
}

uint32_t hash_bytes(const void *p, size_t n) {
    const uint8_t *b = p;
    uint32_t h = 2166136261u;
    while (n--) { h ^= *b++; h *= 16777619u; }
    return h;
}

/* ---------------- symbols ---------------- */

#define SYM_BUCKETS 256
static Symbol **sym_table;
static unsigned n_symbols;
unsigned sym_count(void) { return n_symbols; }

void sym_init(void) {
    sym_table = meta_alloc(sizeof(Symbol *) * SYM_BUCKETS);
    n_symbols = 0;
}

/* prebuilt flash table of the runtime classes' UTF-8 constants (rt_image.c) */
extern const Symbol rt_syms[];
extern const Symbol *const rt_sym_buckets[];
extern const uint32_t rt_sym_mask;

static inline Symbol *rom_sym(const char *s, size_t len, uint32_t h) {
    for (const Symbol *e = rt_sym_buckets[h & rt_sym_mask]; e; e = e->next)
        if (e->hash == h && e->len == len && memcmp(e->str, s, len) == 0) return (Symbol *)e;
    return NULL;
}

Symbol *sym_intern(const char *s, size_t len) {
    uint32_t h = hash_bytes(s, len);
    Symbol *r = rom_sym(s, len, h);
    if (r) return r;
    Symbol **b = &sym_table[h & (SYM_BUCKETS - 1)];
    for (Symbol *e = *b; e; e = e->next)
        if (e->hash == h && e->len == len && memcmp(e->str, s, len) == 0) return e;
    Symbol *e = meta_alloc(sizeof(Symbol));
    n_symbols++;
    e->str = s;      /* caller guarantees lifetime (class data / literal / meta) */
    e->len = (uint16_t)len;
    e->hash = h;
    e->next = *b;
    *b = e;
    return e;
}

/* intern a string whose storage may be transient: copy it into meta space */
Symbol *sym_c(const char *cstr) {
    size_t len = strlen(cstr);
    uint32_t h = hash_bytes(cstr, len);
    Symbol *r = rom_sym(cstr, len, h);
    if (r) return r;
    Symbol **b = &sym_table[h & (SYM_BUCKETS - 1)];
    for (Symbol *e = *b; e; e = e->next)
        if (e->hash == h && e->len == len && memcmp(e->str, cstr, len) == 0) return e;
    char *copy = meta_alloc(len + 1);
    memcpy(copy, cstr, len);
    return sym_intern(copy, len);
}

bool sym_eq_c(const Symbol *s, const char *cstr) {
    size_t n = strlen(cstr);
    return s->len == n && memcmp(s->str, cstr, n) == 0;
}

char *sym_to_cstr(const Symbol *s, char *buf, size_t n) {
    size_t l = s->len < n - 1 ? s->len : n - 1;
    memcpy(buf, s->str, l);
    buf[l] = 0;
    return buf;
}

/* ---------------- meta space ----------------
 * Permanent allocations (class structures, symbols...). A bump allocator
 * over a fast SRAM block; once exhausted it overflows into pinned chunks
 * of the Java heap. Everything is released when the VM is reset. */

static uint8_t *meta_base, *meta_ptr, *meta_end;
static uint8_t *ovf_ptr, *ovf_end;
static size_t   meta_total;

void meta_init(void *block, size_t size) {
    meta_base = meta_ptr = block;
    meta_end = meta_base + size;
    ovf_ptr = ovf_end = NULL;
    meta_total = 0;
}

void *meta_alloc(size_t size) {
    size = (size + 7) & ~(size_t)7;
    meta_total += size;
    if (meta_ptr + size <= meta_end) {
        void *p = meta_ptr;
        meta_ptr += size;
        memset(p, 0, size);
        return p;
    }
    if (!ovf_ptr || ovf_ptr + size > ovf_end) {
        size_t chunk = size > 4096 ? size : 4096;
        uint8_t *np = heap_take_top(&chunk, size);
        if (!np) np = gc_alloc_pinned(chunk = size);
        if (!np) vm_fatal("out of metaspace (%u bytes)", (unsigned)size);
        ovf_ptr = np;
        ovf_end = ovf_ptr + chunk;
    }
    void *p = ovf_ptr;
    ovf_ptr += size;
    memset(p, 0, size);
    return p;
}

char *meta_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = meta_alloc(n);
    memcpy(p, s, n);
    return p;
}

size_t meta_used(void) { return meta_total; }
