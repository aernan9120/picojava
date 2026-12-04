/*
 * jc memory management: a first-fit allocator with coalescing over one
 * region, chunked pools, interned names, growable buffers and errors.
 */
#include "jc.h"
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

JcError jc_err;
jmp_buf jc_abort;
SrcFile *jc_cur_file;
Pool *jc_pool;
Pool *jc_method_pool;

/* ---------------------------------------------------------------- allocator */

typedef struct FreeBlk { size_t size; struct FreeBlk *next; } FreeBlk;
#define HDR 8u                       /* block header: size (incl. header) */
#define ALIGNB 8u
static uint8_t *mem_base, *mem_end;
static FreeBlk *free_list;           /* sorted by address */
static size_t used, peak;

void jm_init(void *base, size_t size) {
    uintptr_t b = ((uintptr_t)base + 7) & ~(uintptr_t)7;
    size -= b - (uintptr_t)base;
    size &= ~(size_t)7;
    mem_base = (uint8_t *)b;
    mem_end = mem_base + size;
    free_list = (FreeBlk *)mem_base;
    free_list->size = size;
    free_list->next = NULL;
    used = peak = 0;
}

void *jm_alloc(size_t n) {
    size_t need = (n + HDR + ALIGNB - 1) & ~(size_t)(ALIGNB - 1);
    if (need < sizeof(FreeBlk)) need = sizeof(FreeBlk);
    FreeBlk **pp = &free_list;
    for (FreeBlk *f = free_list; f; pp = &f->next, f = f->next) {
        if (f->size < need) continue;
        if (f->size - need >= 32) {
            FreeBlk *rest = (FreeBlk *)((uint8_t *)f + need);
            rest->size = f->size - need;
            rest->next = f->next;
            *pp = rest;
            f->size = need;
        } else {
            *pp = f->next;
        }
        used += f->size;
        if (used > peak) peak = used;
        size_t *h = (size_t *)f;
        h[0] = f->size;
        uint8_t *p = (uint8_t *)f + HDR;
        memset(p, 0, f->size - HDR);
        return p;
    }
    jc_fatal("out of memory (compiler needs %u more bytes)", (unsigned)n);
}

void jm_free(void *p) {
    if (!p) return;
    FreeBlk *b = (FreeBlk *)((uint8_t *)p - HDR);
    size_t size = *(size_t *)b;
    used -= size;
    b->size = size;
    FreeBlk *prev = NULL, *cur = free_list;
    while (cur && cur < b) { prev = cur; cur = cur->next; }
    b->next = cur;
    if (prev) prev->next = b; else free_list = b;
    if (cur && (uint8_t *)b + b->size == (uint8_t *)cur) { b->size += cur->size; b->next = cur->next; }
    if (prev && (uint8_t *)prev + prev->size == (uint8_t *)b) { prev->size += b->size; prev->next = b->next; }
}

void *jm_realloc(void *p, size_t n) {
    if (!p) return jm_alloc(n);
    size_t old = *(size_t *)((uint8_t *)p - HDR) - HDR;
    if (old >= n) return p;
    void *q = jm_alloc(n);
    memcpy(q, p, old);
    jm_free(p);
    return q;
}

size_t jm_used(void) { return used; }
size_t jm_peak(void) { return peak; }

/* ---------------------------------------------------------------- pools */

#define POOL_CHUNK 2048
typedef struct PChunk { struct PChunk *next; uint32_t used, cap; } PChunk;
struct Pool { PChunk *chunks; };

Pool *pool_new(void) { return jm_alloc(sizeof(Pool)); }

void *pool_alloc(Pool *p, size_t n) {
    n = (n + 7) & ~(size_t)7;
    PChunk *c = p->chunks;
    if (!c || c->used + n > c->cap) {
        size_t cap = n > POOL_CHUNK - 64 ? n : POOL_CHUNK - 64;
        PChunk *nc = jm_alloc(sizeof(PChunk) + cap + 8);
        nc->cap = (uint32_t)cap;
        nc->used = 0;
        if (c && n > POOL_CHUNK / 2) {         /* big block: keep the current chunk on top */
            nc->next = c->next;
            c->next = nc;
        } else {
            nc->next = c;
            p->chunks = nc;
        }
        c = nc;
    }
    uint8_t *base = (uint8_t *)(((uintptr_t)(c + 1) + 7) & ~(uintptr_t)7);
    void *r = base + c->used;
    c->used += (uint32_t)n;
    memset(r, 0, n);
    return r;
}

void pool_free(Pool *p) {
    if (!p) return;
    PChunk *c = p->chunks;
    while (c) { PChunk *n = c->next; jm_free(c); c = n; }
    jm_free(p);
}

size_t jc_stat_palloc, jc_stat_nodes, jc_stat_types, jc_stat_names;
void *palloc(size_t n) { jc_stat_palloc += n; return jc_pool ? pool_alloc(jc_pool, n) : jm_alloc(n); }

/* ---------------------------------------------------------------- names */

#define NAME_BUCKETS 512
typedef struct NameEnt { struct NameEnt *next; uint32_t len; char s[]; } NameEnt;
static NameEnt **names;

void jc_names_reset(void) { names = NULL; }

const char *nm(const char *s, size_t len) {
    if (!names) names = jm_alloc(sizeof(NameEnt *) * NAME_BUCKETS);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) { h ^= (uint8_t)s[i]; h *= 16777619u; }
    NameEnt **b = &names[h & (NAME_BUCKETS - 1)];
    for (NameEnt *e = *b; e; e = e->next)
        if (e->len == len && memcmp(e->s, s, len) == 0) return e->s;
    NameEnt *e = jm_alloc(sizeof(NameEnt) + len + 1);
    { extern size_t jc_stat_names; jc_stat_names += sizeof(NameEnt) + len + 1 + 8; }
    e->len = (uint32_t)len;
    memcpy(e->s, s, len);
    e->s[len] = 0;
    e->next = *b;
    *b = e;
    return e->s;
}

const char *nmc(const char *s) { return nm(s, strlen(s)); }

const char *nmf(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;
    if (n >= (int)sizeof buf) n = sizeof buf - 1;
    return nm(buf, (size_t)n);
}

/* ---------------------------------------------------------------- buffers */

void buf_put(Buf *b, const void *p, uint32_t n) {
    if (b->n + n > b->cap) {
        uint32_t nc = b->cap ? b->cap * 2 : 256;
        while (nc < b->n + n) nc *= 2;
        b->d = jm_realloc(b->d, nc);
        b->cap = nc;
    }
    memcpy(b->d + b->n, p, n);
    b->n += n;
}
void buf_u1(Buf *b, int v) { uint8_t x = (uint8_t)v; buf_put(b, &x, 1); }
void buf_u2(Buf *b, int v) { uint8_t x[2] = {(uint8_t)(v >> 8), (uint8_t)v}; buf_put(b, x, 2); }
void buf_u4(Buf *b, uint32_t v) {
    uint8_t x[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    buf_put(b, x, 4);
}
void buf_free(Buf *b) { jm_free(b->d); b->d = NULL; b->n = b->cap = 0; }

/* ---------------------------------------------------------------- errors */

void jc_error(uint32_t pos, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(jc_err.msg, sizeof jc_err.msg, fmt, ap);
    va_end(ap);
    snprintf(jc_err.file, sizeof jc_err.file, "%s", jc_cur_file ? jc_cur_file->path : "");
    jc_err.line = POS_LINE(pos);
    jc_err.col = POS_COL(pos);
    longjmp(jc_abort, 1);
}

void jc_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(jc_err.msg, sizeof jc_err.msg, fmt, ap);
    va_end(ap);
    snprintf(jc_err.file, sizeof jc_err.file, "%s", jc_cur_file ? jc_cur_file->path : "");
    jc_err.line = jc_err.col = 0;
    longjmp(jc_abort, 1);
}

Node *node_new(int kind, uint32_t pos) {
    jc_stat_nodes++;
    Node *n = palloc(sizeof(Node));
    n->kind = (uint8_t)kind;
    n->pos = pos;
    return n;
}

int node_count(Node *l) { int n = 0; for (; l; l = l->next) n++; return n; }
