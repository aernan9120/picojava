/*
 * Types, classes and members.
 *
 * Library classes are read from class files (the runtime image in flash or
 * .class files in the project folder). Only the class header is parsed when
 * a class is first used; fields and methods are materialised by name when
 * they are looked up, so the compiler only pays for what a program uses.
 */
#include "jc.h"
#include <string.h>
#include <stdio.h>

JType ty_void = {.tag = TY_VOID}, ty_boolean = {.tag = TY_BOOLEAN}, ty_byte = {.tag = TY_BYTE},
      ty_char = {.tag = TY_CHAR}, ty_short = {.tag = TY_SHORT}, ty_int = {.tag = TY_INT},
      ty_long = {.tag = TY_LONG}, ty_float = {.tag = TY_FLOAT}, ty_double = {.tag = TY_DOUBLE},
      ty_null = {.tag = TY_NULL}, ty_error = {.tag = TY_ERROR};
JType *ty_object, *ty_string;

/* ------------------------------------------------------------------ class table */

size_t jc_stat_libscan, jc_stat_classes;
#define CLASS_BUCKETS 256
static JClass **ctab;

void types_reset(void) {
    ctab = NULL;
    ty_object = ty_string = NULL;
}

static uint32_t hname(const char *s) {
    uint32_t h = 2166136261u;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h;
}

static JClass *ctab_get(const char *name) {
    if (!ctab) return NULL;
    for (JClass *c = ctab[hname(name) & (CLASS_BUCKETS - 1)]; c; c = c->hnext)
        if (c->name == name || !strcmp(c->name, name)) return c;
    return NULL;
}

bool ctab_has(const char *name) { return ctab_get(name) != NULL; }

void ctab_put(JClass *c) {
    if (!ctab) ctab = jm_alloc(sizeof(JClass *) * CLASS_BUCKETS);
    uint32_t b = hname(c->name) & (CLASS_BUCKETS - 1);
    c->hnext = ctab[b];
    ctab[b] = c;
}

static inline uint16_t rd2(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static inline uint32_t rd4(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static uint32_t *compute_cpoff(const uint8_t *d, uint32_t len) {
    uint16_t count = rd2(d + 8);
    uint32_t *off = jm_alloc(sizeof(uint32_t) * count);
    uint32_t p = 10;
    for (int i = 1; i < count; i++) {
        if (p >= len) jc_fatal("bad class file");
        off[i] = p;
        switch (d[p]) {
        case 1: p += 3 + rd2(d + p + 1); break;
        case 3: case 4: case 9: case 10: case 11: case 12: case 17: case 18: p += 5; break;
        case 5: case 6: p += 9; i++; break;
        case 7: case 8: case 16: case 19: case 20: p += 3; break;
        case 15: p += 4; break;
        default: jc_fatal("bad constant pool tag %d", d[p]);
        }
    }
    off[0] = p;   /* end of constant pool */
    return off;
}

const char *cf_utf8(JClass *c, int idx, uint32_t *len) {
    const uint8_t *e = c->data + c->cpoff[idx];
    if (len) *len = rd2(e + 1);
    return (const char *)e + 3;
}
static const char *cf_name(JClass *c, int idx) {
    uint32_t l;
    const char *s = cf_utf8(c, idx, &l);
    return nm(s, l);
}
const char *cf_class_name(JClass *c, int idx) {
    const uint8_t *e = c->data + c->cpoff[idx];
    return cf_name(c, rd2(e + 1));
}

static uint32_t skip_attrs(const uint8_t *d, uint32_t p) {
    uint16_t n = rd2(d + p);
    p += 2;
    for (int i = 0; i < n; i++) p += 6 + rd4(d + p + 2);
    return p;
}
static uint32_t skip_members(const uint8_t *d, uint32_t p) {
    uint16_t n = rd2(d + p);
    p += 2;
    for (int i = 0; i < n; i++) p = skip_attrs(d, p + 6);
    return p;
}

/* find an attribute by name in an attribute table at p; returns data offset or 0 */
static uint32_t find_attr(JClass *c, uint32_t p, const char *name) {
    const uint8_t *d = c->data;
    uint16_t n = rd2(d + p);
    p += 2;
    size_t nl = strlen(name);
    for (int i = 0; i < n; i++) {
        uint32_t l;
        const char *an = cf_utf8(c, rd2(d + p), &l);
        if (l == nl && memcmp(an, name, nl) == 0) return p + 6;
        p += 6 + rd4(d + p + 2);
    }
    return 0;
}

JClass *class_find(const char *name) {
    JClass *c = ctab_get(name);
    if (c) return c;
    uint32_t len;
    const uint32_t *cpoff = NULL;
    const uint8_t *data = jc_find_library_class(name, &len, &cpoff);
    if (!data) return NULL;
    name = nmc(name);    /* intern only names of classes that exist */
    c = jm_alloc(sizeof(JClass));
    jc_stat_classes++;
    c->name = name;
    const char *s = strrchr(name, '/');
    s = s ? s + 1 : name;
    const char *d = strrchr(s, '$');
    c->simple = d ? nmc(d + 1) : nmc(s);
    c->data = data;
    c->len = len;
    c->cpoff = cpoff ? cpoff : compute_cpoff(data, len);
    /* access flags right after the constant pool */
    uint32_t cpend;
    if (cpoff) {
        /* rt image tables do not store the end: walk from the last entry */
        uint16_t count = rd2(data + 8);
        uint32_t p = cpoff[count - 1];
        const uint8_t *e = data + p;
        switch (e[0]) {
        case 1: p += 3 + rd2(e + 1); break;
        case 5: case 6: p += 9; break;
        case 7: case 8: case 16: case 19: case 20: p += 3; break;
        case 15: p += 4; break;
        default: p += 5; break;
        }
        /* the last index may be the 2nd half of a long/double */
        if (count >= 3 && cpoff[count - 1] == 0) {
            p = cpoff[count - 2] + 9;
        }
        cpend = p;
    } else cpend = c->cpoff[0];
    c->access = rd2(data + cpend);
    c->attr_off = cpend;   /* access_flags offset; header parsed in class_resolve */
    ctab_put(c);
    return c;
}

JClass *class_need(const char *name, uint32_t pos) {
    JClass *c = class_find(name);
    if (!c) jc_error(pos, "cannot find class %s", name);
    return c;
}

bool class_is_interface(JClass *c) { return (c->access & ACC_INTERFACE) != 0; }

/* ------------------------------------------------------------------ types */

extern size_t jc_stat_types;
static JType *new_type(int tag) {
    jc_stat_types++;
    JType *t = palloc(sizeof(JType));
    t->tag = (uint8_t)tag;
    return t;
}

JType *type_class(JClass *c) {
    if (!c->raw) {
        JType *t = jm_alloc(sizeof(JType));
        t->tag = TY_CLASS;
        t->cls = c;
        c->raw = t;
    }
    return c->raw;
}

JType *type_array(JType *elem) {
    JType *t = new_type(TY_ARRAY);
    t->elem = elem;
    return t;
}

JType *type_param_class(JClass *c, JType **args, int n) {
    JType *t = new_type(TY_CLASS);
    t->cls = c;
    t->args = args;
    t->nargs = (uint8_t)n;
    return t;
}

bool type_is_prim(const JType *t) { return t->tag >= TY_BOOLEAN && t->tag <= TY_DOUBLE; }
bool type_is_numeric(const JType *t) { return t->tag >= TY_BYTE && t->tag <= TY_DOUBLE; }
bool type_is_integral(const JType *t) { return t->tag >= TY_BYTE && t->tag <= TY_LONG; }
bool type_is_ref(const JType *t) { return t->tag == TY_CLASS || t->tag == TY_ARRAY || t->tag == TY_TVAR || t->tag == TY_NULL; }
int type_slots(const JType *t) { return t->tag == TY_VOID ? 0 : (t->tag == TY_LONG || t->tag == TY_DOUBLE) ? 2 : 1; }

JType *type_erasure(JType *t) {
    if (t->tag == TY_TVAR) return t->elem ? type_erasure(t->elem) : ty_object;
    if (t->tag == TY_CLASS && t->args) return type_param_class(t->cls, NULL, 0);
    if (t->tag == TY_ARRAY) {
        JType *e = type_erasure(t->elem);
        return e == t->elem ? t : type_array(e);
    }
    return t;
}

bool type_same(const JType *a, const JType *b) {
    if (a == b) return true;
    if (a->tag != b->tag) return false;
    switch (a->tag) {
    case TY_CLASS: return a->cls == b->cls;
    case TY_ARRAY: return type_same(a->elem, b->elem);
    case TY_TVAR: return a->name == b->name;
    default: return true;
    }
}

static void put_desc(char *buf, size_t *n, size_t cap, JType *t) {
#define PUT(ch) do { if (*n + 1 < cap) buf[(*n)++] = (ch); } while (0)
    switch (t->tag) {
    case TY_VOID: PUT('V'); break;
    case TY_BOOLEAN: PUT('Z'); break;
    case TY_BYTE: PUT('B'); break;
    case TY_CHAR: PUT('C'); break;
    case TY_SHORT: PUT('S'); break;
    case TY_INT: PUT('I'); break;
    case TY_LONG: PUT('J'); break;
    case TY_FLOAT: PUT('F'); break;
    case TY_DOUBLE: PUT('D'); break;
    case TY_ARRAY: PUT('['); put_desc(buf, n, cap, t->elem); break;
    case TY_TVAR: put_desc(buf, n, cap, t->elem ? t->elem : ty_object); break;
    case TY_CLASS: {
        PUT('L');
        for (const char *s = t->cls->name; *s; s++) PUT(*s);
        PUT(';');
        break;
    }
    default: PUT('V'); break;
    }
#undef PUT
}

const char *type_desc(JType *t) {
    char buf[300];
    size_t n = 0;
    put_desc(buf, &n, sizeof buf, t);
    return nm(buf, n);
}

const char *method_desc(JType *ret, JType **params, int np) {
    char buf[600];
    size_t n = 0;
    buf[n++] = '(';
    for (int i = 0; i < np; i++) put_desc(buf, &n, sizeof buf - 2, params[i]);
    buf[n++] = ')';
    put_desc(buf, &n, sizeof buf, ret);
    return nm(buf, n);
}

static void put_str(char *buf, size_t *n, size_t cap, JType *t) {
    const char *s = NULL;
    switch (t->tag) {
    case TY_VOID: s = "void"; break;
    case TY_BOOLEAN: s = "boolean"; break;
    case TY_BYTE: s = "byte"; break;
    case TY_CHAR: s = "char"; break;
    case TY_SHORT: s = "short"; break;
    case TY_INT: s = "int"; break;
    case TY_LONG: s = "long"; break;
    case TY_FLOAT: s = "float"; break;
    case TY_DOUBLE: s = "double"; break;
    case TY_NULL: s = "null"; break;
    case TY_ERROR: s = "<error>"; break;
    case TY_TVAR: s = t->name; break;
    case TY_CLASS: s = t->cls->simple; break;
    case TY_ARRAY: put_str(buf, n, cap, t->elem); s = "[]"; break;
    }
    size_t l = strlen(s);
    if (*n + l < cap) { memcpy(buf + *n, s, l); *n += l; }
    if (t->tag == TY_CLASS && t->args && *n + 2 < cap) {
        buf[(*n)++] = '<';
        for (int i = 0; i < t->nargs; i++) {
            if (i && *n + 1 < cap) buf[(*n)++] = ',';
            put_str(buf, n, cap, t->args[i]);
        }
        if (*n + 1 < cap) buf[(*n)++] = '>';
    }
}

const char *type_str(JType *t) {
    char buf[200];
    size_t n = 0;
    put_str(buf, &n, sizeof buf - 1, t);
    return nm(buf, n);
}

/* ------------------------------------------------------------------ descriptors & signatures */

JType *type_from_desc(const char **pp) {
    const char *p = *pp;
    JType *t;
    switch (*p++) {
    case 'V': t = &ty_void; break;
    case 'Z': t = &ty_boolean; break;
    case 'B': t = &ty_byte; break;
    case 'C': t = &ty_char; break;
    case 'S': t = &ty_short; break;
    case 'I': t = &ty_int; break;
    case 'J': t = &ty_long; break;
    case 'F': t = &ty_float; break;
    case 'D': t = &ty_double; break;
    case '[': *pp = p; t = type_array(type_from_desc(pp)); return t;
    case 'L': {
        const char *e = strchr(p, ';');
        char nb[256];
        size_t nl = (size_t)(e - p) < sizeof nb - 1 ? (size_t)(e - p) : sizeof nb - 1;
        memcpy(nb, p, nl);
        nb[nl] = 0;
        JClass *c = class_find(nb);
        t = c ? type_class(c) : ty_object;
        p = e + 1;
        break;
    }
    default: t = &ty_error; break;
    }
    *pp = p;
    return t;
}

static JType *find_tvar(const char *name, JClass *ctx, TParam *mtp, int nmtp) {
    for (int i = 0; i < nmtp; i++)
        if (mtp[i].name == name) {
            JType *t = new_type(TY_TVAR);
            t->name = name;
            t->elem = mtp[i].bound;
            return t;
        }
    for (JClass *c = ctx; c; c = c->outer) {
        class_resolve(c);
        for (int i = 0; i < c->ntparams; i++)
            if (c->tparams[i].name == name) {
                JType *t = new_type(TY_TVAR);
                t->name = name;
                t->elem = c->tparams[i].bound;
                return t;
            }
    }
    JType *t = new_type(TY_TVAR);
    t->name = name;
    t->elem = ty_object;
    return t;
}

JType *type_from_sig(const char **pp, JClass *ctx, TParam *mtp, int nmtp) {
    const char *p = *pp;
    switch (*p) {
    case '[': *pp = p + 1; return type_array(type_from_sig(pp, ctx, mtp, nmtp));
    case 'T': {
        const char *e = strchr(p, ';');
        *pp = e + 1;
        return find_tvar(nm(p + 1, (size_t)(e - p - 1)), ctx, mtp, nmtp);
    }
    case 'L': {
        p++;
        char name[256];
        size_t n = 0;
        JType *args[16];
        int na = 0;
        for (;;) {
            while (*p && *p != '<' && *p != ';' && *p != '.') { if (n < sizeof name - 1) name[n++] = *p; p++; }
            if (*p == '<') {
                p++;
                na = 0;
                while (*p != '>') {
                    JType *a;
                    if (*p == '*') { p++; a = ty_object; }
                    else {
                        if (*p == '+' || *p == '-') p++;   /* wildcard bounds: use the bound */
                        a = type_from_sig(&p, ctx, mtp, nmtp);
                    }
                    if (na < 16) args[na++] = a;
                }
                p++;
            }
            if (*p == '.') { if (n < sizeof name - 1) name[n++] = '$'; p++; na = 0; continue; }
            break;
        }
        p++;   /* ';' */
        *pp = p;
        name[n] = 0;
        JClass *c = class_find(name);
        if (!c) return ty_object;
        JType **a = NULL;
        if (na) {
            a = palloc(sizeof(JType *) * (size_t)na);
            memcpy(a, args, sizeof(JType *) * (size_t)na);
        }
        return type_param_class(c, a, na);
    }
    default:
        return type_from_desc(pp);
    }
}

/* parse "<T:bound;U::Iface;>" ; returns pointer after '>' */
static const char *parse_tparams(const char *p, TParam **out, uint8_t *nout, JClass *ctx, bool is_method) {
    TParam tmp[16];
    int n = 0;
    if (*p != '<') { *out = NULL; *nout = 0; return p; }
    p++;
    /* first pass: names (bounds may refer to later params) */
    const char *s = p;
    while (*p != '>') {
        const char *c = strchr(p, ':');
        if (n < 16) { tmp[n].name = nm(p, (size_t)(c - p)); tmp[n].bound = ty_object; n++; }
        p = c;
        while (*p == ':') {
            p++;
            if (*p == ':' ) continue;
            if (*p == 'L' || *p == 'T' || *p == '[') {
                /* skip one reference type signature */
                int depth = 0;
                while (*p) {
                    if (*p == '<') depth++;
                    else if (*p == '>') depth--;
                    else if (*p == ';' && depth == 0) { p++; break; }
                    p++;
                }
            }
        }
    }
    TParam *tp = jm_alloc(sizeof(TParam) * (size_t)(n ? n : 1));
    memcpy(tp, tmp, sizeof(TParam) * (size_t)n);
    /* second pass: bounds */
    p = s;
    int i = 0;
    while (*p != '>') {
        p = strchr(p, ':');
        bool first = true;
        while (*p == ':') {
            p++;
            if (*p == ':') continue;
            if (*p == 'L' || *p == 'T' || *p == '[') {
                JType *b = is_method ? type_from_sig(&p, ctx, tp, n) : type_from_sig(&p, ctx, NULL, 0);
                if (first && i < n) tp[i].bound = type_erasure(b);
                first = false;
            }
        }
        i++;
    }
    *out = tp;
    *nout = (uint8_t)n;
    return p + 1;
}

/* ------------------------------------------------------------------ class headers */

void class_resolve(JClass *c) {
    if (c->resolved || c->is_source) return;
    c->resolved = 1;
    Pool *saved = jc_pool;
    jc_pool = NULL;               /* header types are permanent */
    const uint8_t *d = c->data;
    uint32_t p = c->attr_off;
    c->access = rd2(d + p);
    uint16_t sup = rd2(d + p + 4);
    uint16_t nif = rd2(d + p + 6);
    uint32_t ifp = p + 8;
    uint32_t fp = ifp + 2u * nif;
    uint32_t ap = skip_members(d, skip_members(d, fp));
    uint32_t sig = find_attr(c, ap, "Signature");
    if (sig) {
        uint32_t l;
        const char *s = cf_utf8(c, rd2(d + sig), &l);
        const char *q = parse_tparams(s, &c->tparams, &c->ntparams, c, false);
        c->super = type_from_sig(&q, c, NULL, 0);
        JType *ifs[32];
        int k = 0;
        while (*q == 'L' && k < 32) ifs[k++] = type_from_sig(&q, c, NULL, 0);
        if (k) {
            c->ifaces = jm_alloc(sizeof(JType *) * (size_t)k);
            for (int i = 0; i < k; i++) c->ifaces[i] = ifs[i];
            c->nifaces = (uint8_t)k;
        }
        if (!sup) c->super = NULL;
    } else {
        if (sup) c->super = type_param_class(class_need(cf_class_name(c, sup), 0), NULL, 0);
        if (nif) {
            c->ifaces = jm_alloc(sizeof(JType *) * nif);
            for (int i = 0; i < nif; i++) {
                JClass *ic = class_find(cf_class_name(c, rd2(d + ifp + 2 * i)));
                c->ifaces[i] = ic ? type_param_class(ic, NULL, 0) : ty_object;
            }
            c->nifaces = (uint8_t)nif;
        }
    }
    jc_pool = saved;
}

bool type_is_subclass(JClass *a, JClass *b) {
    if (a == b) return true;
    if (!a || !b) return false;
    if (b == ty_object->cls) return true;
    class_resolve(a);
    if (a->super && a->super->tag == TY_CLASS && type_is_subclass(a->super->cls, b)) return true;
    for (int i = 0; i < a->nifaces; i++)
        if (a->ifaces[i]->tag == TY_CLASS && type_is_subclass(a->ifaces[i]->cls, b)) return true;
    return false;
}

/* widening primitive conversion allowed? */
static bool prim_widens(int from, int to) {
    if (from == to) return true;
    switch (from) {
    case TY_BYTE: return to == TY_SHORT || to == TY_INT || to == TY_LONG || to == TY_FLOAT || to == TY_DOUBLE;
    case TY_SHORT: case TY_CHAR: return to == TY_INT || to == TY_LONG || to == TY_FLOAT || to == TY_DOUBLE;
    case TY_INT: return to == TY_LONG || to == TY_FLOAT || to == TY_DOUBLE;
    case TY_LONG: return to == TY_FLOAT || to == TY_DOUBLE;
    case TY_FLOAT: return to == TY_DOUBLE;
    }
    return false;
}

bool type_assignable(JType *to, JType *from) {
    if (to->tag == TY_ERROR || from->tag == TY_ERROR) return true;
    if (type_is_prim(to) || type_is_prim(from)) {
        if (!type_is_prim(to) || !type_is_prim(from)) return false;
        if (to->tag == TY_BOOLEAN || from->tag == TY_BOOLEAN) return to->tag == from->tag;
        return prim_widens(from->tag, to->tag);
    }
    if (from->tag == TY_NULL) return type_is_ref(to);
    if (to->tag == TY_TVAR) to = to->elem ? to->elem : ty_object;
    if (from->tag == TY_TVAR) from = from->elem ? from->elem : ty_object;
    if (to->tag == TY_CLASS && to->cls == ty_object->cls) return true;
    if (from->tag == TY_ARRAY) {
        if (to->tag == TY_ARRAY) {
            if (type_is_prim(from->elem) || type_is_prim(to->elem)) return from->elem->tag == to->elem->tag;
            return type_assignable(to->elem, from->elem);
        }
        return to->tag == TY_CLASS && (!strcmp(to->cls->name, "java/lang/Cloneable") || !strcmp(to->cls->name, "java/io/Serializable"));
    }
    if (to->tag == TY_ARRAY || from->tag != TY_CLASS) return false;
    return type_is_subclass(from->cls, to->cls);
}

JType *type_subst(JType *t, TParam *tp, JType **args, int n) {
    switch (t->tag) {
    case TY_TVAR:
        for (int i = 0; i < n; i++)
            if (tp[i].name == t->name) return args ? args[i] : (tp[i].bound ? tp[i].bound : ty_object);
        return t;
    case TY_ARRAY: {
        JType *e = type_subst(t->elem, tp, args, n);
        return e == t->elem ? t : type_array(e);
    }
    case TY_CLASS: {
        if (!t->args) return t;
        JType **na = palloc(sizeof(JType *) * t->nargs);
        bool changed = false;
        for (int i = 0; i < t->nargs; i++) {
            na[i] = type_subst(t->args[i], tp, args, n);
            if (na[i] != t->args[i]) changed = true;
        }
        return changed ? type_param_class(t->cls, na, t->nargs) : t;
    }
    }
    return t;
}

JType *type_as_super(JType *t, JClass *target) {
    if (t->tag == TY_TVAR) return type_as_super(t->elem ? t->elem : ty_object, target);
    if (t->tag != TY_CLASS) return NULL;
    JClass *c = t->cls;
    if (c == target) return t;
    class_resolve(c);
    JType *sups[34];
    int ns = 0;
    if (c->super) sups[ns++] = c->super;
    for (int i = 0; i < c->nifaces && ns < 34; i++) sups[ns++] = c->ifaces[i];
    if (!c->super && class_is_interface(c) && ty_object) sups[ns++] = ty_object;
    for (int i = 0; i < ns; i++) {
        JType *s = sups[i];
        if (s->tag != TY_CLASS || !type_is_subclass(s->cls, target)) continue;
        if (t->args && c->ntparams) s = type_subst(s, c->tparams, t->args, t->nargs < c->ntparams ? t->nargs : c->ntparams);
        else if (c->ntparams) s = type_erasure(type_subst(s, c->tparams, NULL, c->ntparams));
        JType *r = type_as_super(s, target);
        if (r) return r;
    }
    return NULL;
}

JType *type_member(JType *recv, JClass *owner, JType *mtype) {
    if (!recv || !owner->ntparams) return mtype;
    JType *v = type_as_super(recv, owner);
    if (v && v->args && v->nargs == owner->ntparams) return type_subst(mtype, owner->tparams, v->args, v->nargs);
    /* raw: erase the owner's type variables */
    return type_subst(mtype, owner->tparams, NULL, owner->ntparams);
}

static const char *const box_names[] = {
    [TY_BOOLEAN] = "java/lang/Boolean", [TY_BYTE] = "java/lang/Byte", [TY_CHAR] = "java/lang/Character",
    [TY_SHORT] = "java/lang/Short", [TY_INT] = "java/lang/Integer", [TY_LONG] = "java/lang/Long",
    [TY_FLOAT] = "java/lang/Float", [TY_DOUBLE] = "java/lang/Double",
};

JType *type_copy_to(JType *t, Pool *p) {
    if (!t || !p || t->tag < TY_CLASS || t->tag == TY_NULL || t->tag == TY_ERROR) return t;
    if (t->tag == TY_CLASS && !t->args) return type_class(t->cls);
    JType *c = pool_alloc(p, sizeof(JType));
    *c = *t;
    if (t->tag == TY_ARRAY) c->elem = type_copy_to(t->elem, p);
    else if (t->tag == TY_TVAR) c->elem = type_copy_to(t->elem, p);
    else if (t->args) {
        c->args = pool_alloc(p, sizeof(JType *) * t->nargs);
        for (int i = 0; i < t->nargs; i++) c->args[i] = type_copy_to(t->args[i], p);
    }
    return c;
}

JType *type_box(JType *prim) {
    return type_param_class(class_need(box_names[prim->tag], 0), NULL, 0);
}

JType *type_unbox(JType *t) {
    if (t->tag == TY_TVAR) t = t->elem ? t->elem : ty_object;
    if (t->tag != TY_CLASS) return NULL;
    const char *n = t->cls->name;
    if (strncmp(n, "java/lang/", 10)) return NULL;
    static JType *const prims[] = {&ty_boolean, &ty_byte, &ty_char, &ty_short, &ty_int, &ty_long, &ty_float, &ty_double};
    for (int i = TY_BOOLEAN; i <= TY_DOUBLE; i++)
        if (!strcmp(n, box_names[i])) return prims[i - TY_BOOLEAN];
    return NULL;
}

/* ------------------------------------------------------------------ library members */

typedef struct Scanned { const char *name; struct Scanned *next; } Scanned;

static bool scanned(JClass *c, const char *name) {
    for (Scanned *s = c->scanned; s; s = s->next) if (s->name == name) return true;
    Scanned *s = jm_alloc(sizeof(Scanned));
    s->name = name;
    s->next = c->scanned;
    c->scanned = s;
    return false;
}

static void lib_scan(JClass *c, const char *name, bool want_fields, bool want_methods) {
    size_t u0 = jm_used();
    Pool *saved = jc_pool;
    jc_pool = NULL;               /* members are permanent */
    class_resolve(c);
    const uint8_t *d = c->data;
    uint32_t p = c->attr_off;
    uint16_t nif = rd2(d + p + 6);
    p += 8 + 2u * nif;
    size_t nl = name ? strlen(name) : 0;
    for (int pass = 0; pass < 2; pass++) {
        uint16_t n = rd2(d + p);
        p += 2;
        for (int i = 0; i < n; i++) {
            uint16_t acc = rd2(d + p);
            uint32_t l;
            const char *mn = cf_utf8(c, rd2(d + p + 2), &l);
            uint32_t attrs = p + 6;
            uint32_t next = skip_attrs(d, attrs);
            bool want = (pass == 0 ? want_fields : want_methods) && !(acc & ACC_SYNTHETIC) &&
                        (!name || (l == nl && memcmp(mn, name, nl) == 0));
            if (pass == 1 && (acc & ACC_BRIDGE)) want = false;
            if (want) {
                const char *desc = cf_name(c, rd2(d + p + 4));
                uint32_t sig = find_attr(c, attrs, "Signature");
                if (pass == 0) {
                    JField *f = jm_alloc(sizeof(JField));
                    f->owner = c;
                    f->name = nm(mn, l);
                    f->desc = desc;
                    f->access = acc;
                    const char *s = desc;
                    if (sig) { uint32_t sl; s = cf_utf8(c, rd2(d + sig), &sl); f->type = type_from_sig(&s, c, NULL, 0); }
                    else f->type = type_from_desc(&s);
                    uint32_t cv = (acc & ACC_STATIC) ? find_attr(c, attrs, "ConstantValue") : 0;
                    if (cv) {
                        const uint8_t *e = d + c->cpoff[rd2(d + cv)];
                        f->has_const = 1;
                        f->const_done = 1;
                        switch (e[0]) {
                        case 3: f->cival = (int32_t)rd4(e + 1); break;
                        case 4: { uint32_t b = rd4(e + 1); float fv; memcpy(&fv, &b, 4); f->cdval = fv; break; }
                        case 5: f->cival = (int64_t)(((uint64_t)rd4(e + 1) << 32) | rd4(e + 5)); break;
                        case 6: { uint64_t b = ((uint64_t)rd4(e + 1) << 32) | rd4(e + 5); double dv; memcpy(&dv, &b, 8); f->cdval = dv; break; }
                        case 8: { uint32_t sl; f->csval = cf_utf8(c, rd2(e + 1), &sl); f->cslen = sl; break; }
                        default: f->has_const = 0;
                        }
                    }
                    f->next = c->fields;
                    c->fields = f;
                } else {
                    JMethod *m = jm_alloc(sizeof(JMethod));
                    m->owner = c;
                    m->name = nm(mn, l);
                    m->desc = desc;
                    m->access = acc;
                    m->varargs = (acc & ACC_VARARGS) != 0;
                    /* descriptor params (erased) */
                    JType *ps[64];
                    int np = 0;
                    const char *s = desc + 1;
                    while (*s != ')' && np < 64) ps[np++] = type_from_desc(&s);
                    s++;
                    JType *ret = type_from_desc(&s);
                    if (sig) {
                        uint32_t sl;
                        const char *g = cf_utf8(c, rd2(d + sig), &sl);
                        const char *q = parse_tparams(g, &m->tparams, &m->ntparams, c, true);
                        JType *gps[64];
                        int ng = 0;
                        if (*q == '(') {
                            q++;
                            while (*q != ')' && ng < 64) gps[ng++] = type_from_sig(&q, c, m->tparams, m->ntparams);
                            q++;
                            JType *gret = type_from_sig(&q, c, m->tparams, m->ntparams);
                            if (ng == np) { memcpy(ps, gps, sizeof(JType *) * (size_t)np); ret = gret; }
                            else if (ret->tag == gret->tag || gret->tag == TY_TVAR) ret = gret;
                        }
                    }
                    m->nparams = (uint8_t)np;
                    m->params = jm_alloc(sizeof(JType *) * (size_t)(np ? np : 1));
                    memcpy(m->params, ps, sizeof(JType *) * (size_t)np);
                    m->ret = ret;
                    m->next = c->methods;
                    c->methods = m;
                }
            }
            p = next;
        }
    }
    jc_pool = saved;
    jc_stat_libscan += jm_used() - u0;
}

void class_members(JClass *c) {
    if (c->is_source || c->members_done) return;
    c->members_done = 1;
    /* materialise everything (used for functional interface detection) */
    Scanned *s = c->scanned;
    (void)s;
    c->fields = NULL;
    c->methods = NULL;
    c->scanned = NULL;
    lib_scan(c, NULL, true, true);
}

static void ensure_named(JClass *c, const char *name);

/* materialise the abstract instance methods of a library class (by name) */
void class_abstract_members(JClass *c) {
    if (c->is_source || c->members_done) return;
    class_resolve(c);
    const uint8_t *d = c->data;
    uint32_t p = c->attr_off;
    uint16_t nif = rd2(d + p + 6);
    p = skip_members(d, p + 8 + 2u * nif);     /* skip fields */
    uint16_t n = rd2(d + p);
    p += 2;
    for (int i = 0; i < n; i++) {
        uint16_t acc = rd2(d + p);
        if ((acc & ACC_ABSTRACT) && !(acc & (ACC_STATIC | ACC_SYNTHETIC | ACC_BRIDGE))) {
            uint32_t l;
            const char *mn = cf_utf8(c, rd2(d + p + 2), &l);
            ensure_named(c, nm(mn, l));
        }
        p = skip_attrs(d, p + 6);
    }
}

static void ensure_named(JClass *c, const char *name) {
    if (c->is_source || c->members_done) return;
    if (scanned(c, name)) return;
    lib_scan(c, name, true, true);
}

JField *field_find_own(JClass *c, const char *name) {
    ensure_named(c, name);
    for (JField *f = c->fields; f; f = f->next) if (f->name == name) return f;
    return NULL;
}

JField *field_find(JClass *c, const char *name) {
    if (!c) return NULL;
    JField *f = field_find_own(c, name);
    if (f) return f;
    class_resolve(c);
    for (int i = 0; i < c->nifaces; i++) {
        if (c->ifaces[i]->tag != TY_CLASS) continue;
        f = field_find(c->ifaces[i]->cls, name);
        if (f) return f;
    }
    if (c->super && c->super->tag == TY_CLASS) return field_find(c->super->cls, name);
    return NULL;
}

static int collect(JClass *c, const char *name, JMethod **out, int n, int max, JClass **seen, int *nseen) {
    for (int i = 0; i < *nseen; i++) if (seen[i] == c) return n;
    if (*nseen < 64) seen[(*nseen)++] = c;
    ensure_named(c, name);
    for (JMethod *m = c->methods; m; m = m->next) {
        if (m->name != name) continue;
        bool dup = false;
        for (int i = 0; i < n; i++)
            if (out[i]->desc == m->desc) { dup = true; break; }
        if (!dup && n < max) out[n++] = m;
    }
    if (name[0] == '<') return n;   /* constructors are not inherited */
    class_resolve(c);
    if (c->super && c->super->tag == TY_CLASS) n = collect(c->super->cls, name, out, n, max, seen, nseen);
    for (int i = 0; i < c->nifaces; i++)
        if (c->ifaces[i]->tag == TY_CLASS) n = collect(c->ifaces[i]->cls, name, out, n, max, seen, nseen);
    if (class_is_interface(c) && ty_object) n = collect(ty_object->cls, name, out, n, max, seen, nseen);
    return n;
}

int methods_named(JClass *c, const char *name, JMethod **out, int max) {
    JClass *seen[64];
    int nseen = 0;
    return collect(c, name, out, 0, max, seen, &nseen);
}

JMethod *method_find_exact(JClass *c, const char *name, const char *desc) {
    JMethod *ms[64];
    int n = methods_named(c, name, ms, 64);
    for (int i = 0; i < n; i++) if (ms[i]->desc == desc) return ms[i];
    return NULL;
}

/* single abstract method of a functional interface */
static int abstracts(JClass *c, JMethod **out, int n, JClass **seen, int *nseen) {
    for (int i = 0; i < *nseen; i++) if (seen[i] == c) return n;
    if (*nseen < 32) seen[(*nseen)++] = c;
    class_abstract_members(c);
    for (JMethod *m = c->methods; m; m = m->next) {
        if (!(m->access & ACC_ABSTRACT) || (m->access & ACC_STATIC)) continue;
        /* public Object methods do not count */
        if ((!strcmp(m->name, "equals") && !strcmp(m->desc, "(Ljava/lang/Object;)Z")) ||
            (!strcmp(m->name, "hashCode") && !strcmp(m->desc, "()I")) ||
            (!strcmp(m->name, "toString") && !strcmp(m->desc, "()Ljava/lang/String;")))
            continue;
        bool dup = false;
        for (int i = 0; i < n; i++) if (out[i]->name == m->name && out[i]->desc == m->desc) dup = true;
        if (!dup && n < 8) out[n++] = m;
    }
    class_resolve(c);
    for (int i = 0; i < c->nifaces; i++)
        if (c->ifaces[i]->tag == TY_CLASS) n = abstracts(c->ifaces[i]->cls, out, n, seen, nseen);
    return n;
}

static JMethod *functional_method_(JClass *c);
JMethod *functional_method(JClass *c) {
    if (!c->sam_done) { c->sam_done = 1; c->sam = functional_method_(c); }
    return c->sam;
}
static JMethod *functional_method_(JClass *c) {
    if (!class_is_interface(c)) return NULL;
    JMethod *ms[8];
    JClass *seen[32];
    int nseen = 0;
    int n = abstracts(c, ms, 0, seen, &nseen);
    if (n != 1) {
        /* default methods in sub-interfaces may implement inherited abstract ones */
        if (n > 1) {
            int keep = 0;
            for (int i = 0; i < n; i++) {
                JMethod *impl = method_find_exact(c, ms[i]->name, ms[i]->desc);
                if (impl && !(impl->access & ACC_ABSTRACT)) continue;
                ms[keep++] = ms[i];
            }
            if (keep == 1) return ms[0];
        }
        return NULL;
    }
    return ms[0];
}
