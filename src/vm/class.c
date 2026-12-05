/*
 * Class loading, parsing and linking.
 */
#include "vm.h"
#include "jar.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <stdlib.h>

extern Class *g_reference_class;
extern uint32_t g_referent_offset;

#define CLASS_TABLE_SIZE 256

static Symbol *S_init, *S_clinit, *S_Code, *S_LineNumberTable, *S_SourceFile,
              *S_ConstantValue, *S_BootstrapMethods;

/* ------------------------------------------------------------------ */
/* class table                                                         */
/* ------------------------------------------------------------------ */

static void table_add(Class *c) {
    uint32_t b = c->name->hash & (vm.class_table_size - 1);
    c->hash_next = vm.class_table[b];
    vm.class_table[b] = c;
    c->next = vm.classes;
    vm.classes = c;
}

Class *class_find_loaded(Symbol *name) {
    for (Class *c = vm.class_table[name->hash & (vm.class_table_size - 1)]; c; c = c->hash_next)
        if (c->name == name) return c;
    return NULL;
}

/* ------------------------------------------------------------------ */
/* class path                                                          */
/* ------------------------------------------------------------------ */

void classpath_clear(void) {
    vm.classpath = NULL;
}

void classpath_add(const char *path) {
    ClassPathEntry *e = meta_alloc(sizeof *e);
    size_t n = strlen(path);
    e->path = meta_strdup(path);
    if (n > 4 && (strcmp(path + n - 4, ".jar") == 0 || strcmp(path + n - 4, ".JAR") == 0 ||
                  strcmp(path + n - 4, ".zip") == 0)) {
        e->kind = CPE_JAR;
        e->jar = jar_open(path);
        if (!e->jar) {
            vm_printf("warning: cannot open %s\n", path);
            return;
        }
    } else {
        e->kind = CPE_DIR;
        if (n > 1 && e->path[n - 1] == '/') e->path[n - 1] = 0;
    }
    ClassPathEntry **pp = &vm.classpath;
    while (*pp) pp = &(*pp)->next;
    *pp = e;
}

static ClassPathEntry rt_entry = { CPE_RT, "<rt>", NULL, NULL };

static u1 *read_file_pinned(const char *path, uint32_t *len) {
    int h = plat_fs_open(path, PF_READ);
    if (h < 0) return NULL;
    int64_t sz = plat_fs_size(h);
    if (sz < 0 || sz > 16 * 1024 * 1024) { plat_fs_close(h); return NULL; }
    u1 *buf = gc_alloc_pinned((size_t)sz + 1);
    if (!buf) { plat_fs_close(h); return NULL; }
    uint32_t got = 0;
    while (got < (uint32_t)sz) {
        int32_t r = plat_fs_read(h, buf + got, (uint32_t)sz - got);
        if (r <= 0) break;
        got += (uint32_t)r;
    }
    plat_fs_close(h);
    if (got != (uint32_t)sz) return NULL;
    *len = got;
    return buf;
}

const u1 *classpath_load_bytes(const char *name, uint32_t *len, ClassPathEntry **src, const uint32_t **cpoffs,
                               const uint16_t **cpslots) {
    size_t nl = strlen(name);
    *cpoffs = NULL;
    *cpslots = NULL;
    const u1 *d = rt_find_class(name, nl, len, cpoffs, cpslots);
    if (d) { *src = &rt_entry; return d; }
    char path[512];
    for (ClassPathEntry *e = vm.classpath; e; e = e->next) {
        if (e->kind == CPE_DIR) {
            snprintf(path, sizeof path, "%s/%s.class", e->path, name);
            u1 *b = read_file_pinned(path, len);
            if (b) { *src = e; return b; }
        } else if (e->kind == CPE_JAR && e->jar) {
            snprintf(path, sizeof path, "%s.class", name);
            u1 *b = jar_read(e->jar, path, len, true);
            if (b) { *src = e; return b; }
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* descriptors                                                         */
/* ------------------------------------------------------------------ */

int desc_arg_slots(const char *d, size_t len) {
    int n = 0;
    size_t i = 1;  /* skip '(' */
    while (i < len && d[i] != ')') {
        char c = d[i];
        if (c == 'J' || c == 'D') { n += 2; i++; }
        else if (c == 'L') { n++; while (i < len && d[i] != ';') i++; i++; }
        else if (c == '[') {
            while (d[i] == '[') i++;
            if (d[i] == 'L') { while (i < len && d[i] != ';') i++; }
            i++;
            n++;
        } else { n++; i++; }
    }
    return n;
}

static int type_size(char t) {
    switch (t) {
    case 'B': case 'Z': return 1;
    case 'C': case 'S': return 2;
    case 'I': case 'F': return 4;
    case 'J': case 'D': return 8;
    default: return sizeof(void *);
    }
}

static int type_code(char t) {
    switch (t) {
    case 'Z': return T_BOOLEAN; case 'C': return T_CHAR; case 'F': return T_FLOAT;
    case 'D': return T_DOUBLE; case 'B': return T_BYTE; case 'S': return T_SHORT;
    case 'I': return T_INT; case 'J': return T_LONG; case 'V': return T_VOID;
    default: return T_OBJECT;
    }
}

/* ------------------------------------------------------------------ */
/* primitive & array classes                                           */
/* ------------------------------------------------------------------ */

static const struct { const char *name; char d; int t; int sz; } prims[] = {
    {"boolean", 'Z', T_BOOLEAN, 1}, {"char", 'C', T_CHAR, 2}, {"float", 'F', T_FLOAT, 4},
    {"double", 'D', T_DOUBLE, 8}, {"byte", 'B', T_BYTE, 1}, {"short", 'S', T_SHORT, 2},
    {"int", 'I', T_INT, 4}, {"long", 'J', T_LONG, 8}, {"void", 'V', T_VOID, 0},
};

static char prim_desc_char(Class *c) {
    for (unsigned i = 0; i < sizeof prims / sizeof prims[0]; i++)
        if (prims[i].t == c->elem_type) return prims[i].d;
    return '?';
}

static void make_primitives(void) {
    for (unsigned i = 0; i < sizeof prims / sizeof prims[0]; i++) {
        Class *c = meta_alloc(sizeof(Class));
        c->name = sym_c(prims[i].name);
        c->is_primitive = 1;
        c->elem_type = (uint8_t)prims[i].t;
        c->elem_size = (uint8_t)prims[i].sz;
        c->access = ACC_PUBLIC | ACC_FINAL | ACC_ABSTRACT;
        c->state = CS_INITIALIZED;
        vm.prim[prims[i].t] = c;
        /* primitives are not in the name table (so "int" can't clash) */
        c->next = vm.classes;
        vm.classes = c;
    }
}

Class *class_array_of(Thread *t, Class *comp) {
    if (comp->array_class) return comp->array_class;
    char buf[300];
    if (comp->is_primitive) snprintf(buf, sizeof buf, "[%c", prim_desc_char(comp));
    else if (comp->is_array) snprintf(buf, sizeof buf, "[%.*s", comp->name->len, comp->name->str);
    else snprintf(buf, sizeof buf, "[L%.*s;", comp->name->len, comp->name->str);
    Symbol *name = sym_c(buf);
    Class *c = class_find_loaded(name);
    if (c) { comp->array_class = c; return c; }
    c = meta_alloc(sizeof(Class));
    c->name = name;
    c->is_array = 1;
    c->component = comp;
    c->dims = (uint8_t)(comp->is_array ? comp->dims + 1 : 1);
    c->super = vm.c_Object;
    c->access = ACC_PUBLIC | ACC_FINAL | ACC_ABSTRACT;
    if (comp->is_primitive) {
        c->elem_type = comp->elem_type;
        c->elem_size = comp->elem_size;
    } else {
        c->elem_type = T_OBJECT;
        c->elem_size = sizeof(void *);
    }
    c->interfaces = meta_alloc(sizeof(Class *) * 2);
    c->n_interfaces = 0;
    if (vm.c_Cloneable) c->interfaces[c->n_interfaces++] = vm.c_Cloneable;
    if (vm.c_Serializable) c->interfaces[c->n_interfaces++] = vm.c_Serializable;
    if (vm.c_Object) {
        c->vtable = vm.c_Object->vtable;
        c->vtable_len = vm.c_Object->vtable_len;
    }
    c->instance_size = ARRAY_DATA_OFFSET;
    c->state = CS_INITIALIZED;
    c->source = comp->source;
    table_add(c);
    comp->array_class = c;
    (void)t;
    return c;
}

Class *class_from_descriptor(Thread *t, const char *d, size_t len) {
    switch (d[0]) {
    case 'L': {
        char buf[300];
        size_t n = len - 2;
        if (n >= sizeof buf) n = sizeof buf - 1;
        memcpy(buf, d + 1, n);
        buf[n] = 0;
        return class_load_c(t, buf);
    }
    case '[': {
        char buf[300];
        size_t n = len < sizeof buf - 1 ? len : sizeof buf - 1;
        memcpy(buf, d, n);
        buf[n] = 0;
        return class_load_c(t, buf);
    }
    default:
        return vm.prim[type_code(d[0])];
    }
}

/* ------------------------------------------------------------------ */
/* parsing                                                             */
/* ------------------------------------------------------------------ */

Symbol *cp_utf8(Class *c, u2 idx) {
    if (!idx || idx >= c->cp_count) return NULL;
    const u1 *p = c->data + c->cp_off[idx];
    if (p[0] != CONST_Utf8) return NULL;
    return sym_intern((const char *)p + 3, rd_u2(p + 1));
}

const u1 *method_exc_table(Method *m, int *count) {
    const u1 *q = m->code + METHOD_CODE_LEN(m);
    *count = rd_u2(q);
    return q + 2;
}

int method_line_number(Method *m, uint32_t pc) {
    if (!m->code || (m->flags & MF_LAMBDA)) return -1;
    int nexc;
    const u1 *q = method_exc_table(m, &nexc) + 8 * nexc;
    u2 nattr = rd_u2(q);
    q += 2;
    for (int k = 0; k < nattr; k++) {
        Symbol *an = cp_utf8(m->cls, rd_u2(q));
        u4 al = rd_u4(q + 2);
        if (an == S_LineNumberTable) {
            int line = -1;
            u2 n = rd_u2(q + 6);
            for (int i = 0; i < n; i++) {
                const u1 *e = q + 8 + i * 4;
                if (rd_u2(e) <= pc) line = rd_u2(e + 2);
                else break;
            }
            return line;
        }
        q += 6 + al;
    }
    return -1;
}

void cp_class_name(Class *c, u2 idx, const char **s, size_t *len) {
    const u1 *p = c->data + c->cp_off[idx];
    Symbol *sym = cp_utf8(c, rd_u2(p + 1));
    *s = sym->str;
    *len = sym->len;
}

void cp_name_and_type(Class *c, u2 nat_idx, Symbol **name, Symbol **desc) {
    const u1 *p = c->data + c->cp_off[nat_idx];
    *name = cp_utf8(c, rd_u2(p + 1));
    *desc = cp_utf8(c, rd_u2(p + 3));
}

static bool parse_error(Thread *t, const char *msg) {
    throw_new(t, "java/lang/ClassFormatError", msg);
    return false;
}

Class *class_define(Thread *t, const u1 *d, uint32_t len, ClassPathEntry *src, const uint32_t *cpoffs,
                    const uint16_t *cpslots) {
    if (len < 10 || rd_u4(d) != 0xCAFEBABE) { parse_error(t, "bad magic"); return NULL; }
    Class *c = meta_alloc(sizeof(Class));
    c->data = d;
    c->data_len = len;
    c->source = src;
    c->major_version = rd_u2(d + 6);
    if (c->major_version > 69) { parse_error(t, "unsupported class file version"); return NULL; }
    c->cp_count = rd_u2(d + 8);
    const u1 *p = d + 10;
    uint32_t *cpo = NULL;
    uint16_t *cps = NULL;
    uint16_t nslots = 0;
    if (cpoffs && cpslots) {
        c->cp_off = cpoffs;   /* precomputed in flash; the loop below just finds the end */
        c->cp_slot = cpslots;
        nslots = cpslots[0];
    } else {
        cpo = meta_alloc(sizeof(uint32_t) * c->cp_count);
        cps = meta_alloc(sizeof(uint16_t) * c->cp_count);
        c->cp_off = cpo;
        c->cp_slot = cps;
    }
    for (u2 i = 1; i < c->cp_count; i++) {
        if (cpo) {
            cpo[i] = (uint32_t)(p - d);
            switch (*p) {
            case CONST_Class: case CONST_String: case CONST_Fieldref: case CONST_Methodref:
            case CONST_InterfaceMethodref: case CONST_InvokeDynamic: cps[i] = ++nslots; break;
            }
        }
        switch (*p) {
        case CONST_Utf8: p += 3 + rd_u2(p + 1); break;
        case CONST_Integer: case CONST_Float: case CONST_Fieldref: case CONST_Methodref:
        case CONST_InterfaceMethodref: case CONST_NameAndType: case CONST_Dynamic:
        case CONST_InvokeDynamic: p += 5; break;
        case CONST_Long: case CONST_Double: p += 9; i++; break;
        case CONST_Class: case CONST_String: case CONST_MethodType: case CONST_Module:
        case CONST_Package: p += 3; break;
        case CONST_MethodHandle: p += 4; break;
        default: parse_error(t, "bad constant pool tag"); return NULL;
        }
        if (p > d + len) { parse_error(t, "truncated constant pool"); return NULL; }
    }
    if (cps) cps[0] = nslots;
    c->n_cp_slots = nslots;
    c->cp_cache = meta_alloc(sizeof(void *) * ((size_t)nslots + 1));
    c->access = rd_u2(p);
    u2 this_idx = rd_u2(p + 2), super_idx = rd_u2(p + 4);
    p += 6;
    const char *nm; size_t nlen;
    cp_class_name(c, this_idx, &nm, &nlen);
    c->name = sym_intern(nm, nlen);

    Class *existing = class_find_loaded(c->name);
    if (existing) return existing;

    /* super class */
    if (super_idx) {
        const char *sn; size_t sl;
        cp_class_name(c, super_idx, &sn, &sl);
        Class *sup = class_load(t, sym_intern(sn, sl));
        if (!sup) return NULL;
        if (sup->access & ACC_INTERFACE) { throw_new(t, "java/lang/IncompatibleClassChangeError", "super is interface"); return NULL; }
        c->super = sup;
    }
    /* interfaces */
    c->n_interfaces = rd_u2(p);
    p += 2;
    if (c->n_interfaces) c->interfaces = meta_alloc(sizeof(Class *) * c->n_interfaces);
    for (int i = 0; i < c->n_interfaces; i++) {
        const char *in; size_t il;
        cp_class_name(c, rd_u2(p), &in, &il);
        p += 2;
        Class *ic = class_load(t, sym_intern(in, il));
        if (!ic) return NULL;
        c->interfaces[i] = ic;
    }
    /* fields */
    c->n_fields = rd_u2(p);
    p += 2;
    if (c->n_fields) c->fields = meta_alloc(sizeof(Field) * c->n_fields);
    for (int i = 0; i < c->n_fields; i++) {
        Field *f = &c->fields[i];
        f->cls = c;
        f->access = rd_u2(p);
        f->name = cp_utf8(c, rd_u2(p + 2));
        f->desc = cp_utf8(c, rd_u2(p + 4));
        f->type = (uint8_t)f->desc->str[0];
        f->size = (uint8_t)type_size((char)f->type);
        u2 ac = rd_u2(p + 6);
        p += 8;
        for (int a = 0; a < ac; a++) {
            Symbol *an = cp_utf8(c, rd_u2(p));
            u4 al = rd_u4(p + 2);
            if (an == S_ConstantValue) f->const_idx = rd_u2(p + 6);
            p += 6 + al;
        }
    }
    /* methods */
    c->n_methods = rd_u2(p);
    p += 2;
    if (c->n_methods) c->methods = meta_alloc(sizeof(Method) * c->n_methods);
    for (int i = 0; i < c->n_methods; i++) {
        Method *m = &c->methods[i];
        m->cls = c;
        m->access = rd_u2(p);
        m->name = cp_utf8(c, rd_u2(p + 2));
        m->desc = cp_utf8(c, rd_u2(p + 4));
        m->vtable_index = -1;
        m->arg_slots = (uint16_t)(desc_arg_slots(m->desc->str, m->desc->len) + ((m->access & ACC_STATIC) ? 0 : 1));
        const char *rp = memchr(m->desc->str, ')', m->desc->len);
        m->ret_type = rp ? (uint8_t)rp[1] : 'V';
        if (m->name == S_init) m->flags |= MF_CONSTRUCTOR;
        if (m->name == S_clinit) m->flags |= MF_CLINIT;
        u2 ac = rd_u2(p + 6);
        p += 8;
        for (int a = 0; a < ac; a++) {
            Symbol *an = cp_utf8(c, rd_u2(p));
            u4 al = rd_u4(p + 2);
            const u1 *ad = p + 6;
            if (an == S_Code) {
                m->max_stack = rd_u2(ad);
                m->max_locals = rd_u2(ad + 2);
                m->code = ad + 8;
            }
            p += 6 + al;
        }
        if (m->max_locals < m->arg_slots) m->max_locals = m->arg_slots;
    }
    /* class attributes */
    u2 ac = rd_u2(p);
    p += 2;
    for (int a = 0; a < ac; a++) {
        Symbol *an = cp_utf8(c, rd_u2(p));
        u4 al = rd_u4(p + 2);
        if (an == S_SourceFile) c->source_file = cp_utf8(c, rd_u2(p + 6));
        else if (an == S_BootstrapMethods) c->bootstrap_methods = p + 6;
        p += 6 + al;
    }
    c->state = CS_LOADED;
    table_add(c);
    if (!class_link(t, c)) return NULL;
    return c;
}

/* ------------------------------------------------------------------ */
/* linking                                                             */
/* ------------------------------------------------------------------ */

static void layout_fields(Class *c) {
    uint32_t off = c->super ? c->super->instance_size : sizeof(Object);
    uint32_t soff = 0;
    int nrefs = 0, nsrefs = 0;
    for (int i = 0; i < c->n_fields; i++) {
        Field *f = &c->fields[i];
        bool ref = f->type == 'L' || f->type == '[';
        if (f->access & ACC_STATIC) { if (ref) nsrefs++; }
        else if (ref) {
            /* WeakReference.referent is not traced */
            if (!(c == g_reference_class && sym_eq_c(f->name, "referent"))) nrefs++;
        }
    }
    int super_refs = c->super ? c->super->n_ref_offsets : 0;
    c->n_ref_offsets = (uint16_t)(super_refs + nrefs);
    if (c->n_ref_offsets) {
        c->ref_offsets = meta_alloc(sizeof(uint16_t) * c->n_ref_offsets);
        if (super_refs) memcpy(c->ref_offsets, c->super->ref_offsets, sizeof(uint16_t) * super_refs);
    }
    if (nsrefs) c->static_ref_offsets = meta_alloc(sizeof(uint16_t) * nsrefs);
    int ri = super_refs, sri = 0;
    /* assign largest first for tight packing */
    static const int sizes[] = {8, 4, 2, 1};
    for (int si = 0; si < 4; si++) {
        for (int i = 0; i < c->n_fields; i++) {
            Field *f = &c->fields[i];
            if (f->size != sizes[si]) continue;
            bool ref = f->type == 'L' || f->type == '[';
            if (f->access & ACC_STATIC) {
                soff = (soff + f->size - 1) & ~(uint32_t)(f->size - 1);
                f->offset = soff;
                soff += f->size;
                if (ref) c->static_ref_offsets[sri++] = (uint16_t)f->offset;
            } else {
                off = (off + f->size - 1) & ~(uint32_t)(f->size - 1);
                f->offset = off;
                off += f->size;
                if (ref && !(c == g_reference_class && sym_eq_c(f->name, "referent")))
                    c->ref_offsets[ri++] = (uint16_t)f->offset;
                if (c == g_reference_class && sym_eq_c(f->name, "referent")) g_referent_offset = f->offset;
            }
        }
    }
    c->n_static_refs = (uint16_t)sri;
    c->instance_size = (off + 7) & ~7u;
    c->statics_size = soff;
    if (soff) c->statics = meta_alloc(soff);
}

static int vt_find(Method **vt, int n, Symbol *name, Symbol *desc) {
    for (int i = 0; i < n; i++)
        if (vt[i]->name == name && vt[i]->desc == desc) return i;
    return -1;
}

static void add_defaults(Class *iface, Method ***vt, int *n, int *cap) {
    for (int i = 0; i < iface->n_methods; i++) {
        Method *m = &iface->methods[i];
        if (m->access & (ACC_STATIC | ACC_PRIVATE)) continue;
        if (m->flags & (MF_CLINIT | MF_CONSTRUCTOR)) continue;
        if (m->access & ACC_ABSTRACT) continue;
        int k = vt_find(*vt, *n, m->name, m->desc);
        if (k >= 0) {
            Method *ex = (*vt)[k];
            /* a more specific default replaces a less specific one */
            if ((ex->cls->access & ACC_INTERFACE) && ex->cls != iface && class_is_subclass(iface, ex->cls))
                (*vt)[k] = m;
            else if ((ex->cls->access & ACC_INTERFACE) && (ex->access & ACC_ABSTRACT))
                (*vt)[k] = m;
            continue;
        }
        if (*n == *cap) {
            int nc = *cap * 2 + 8;
            Method **nv = meta_alloc(sizeof(Method *) * nc);
            memcpy(nv, *vt, sizeof(Method *) * *n);
            *vt = nv;
            *cap = nc;
        }
        (*vt)[(*n)++] = m;
    }
    for (int i = 0; i < iface->n_interfaces; i++) add_defaults(iface->interfaces[i], vt, n, cap);
}

static void build_vtable(Class *c, Method *extra, int nextra) {
    int cap = (c->super ? c->super->vtable_len : 0) + c->n_methods + nextra + 8;
    Method **vt = meta_alloc(sizeof(Method *) * cap);
    int n = 0;
    if (c->super && !(c->access & ACC_INTERFACE)) {
        memcpy(vt, c->super->vtable, sizeof(Method *) * c->super->vtable_len);
        n = c->super->vtable_len;
    }
    for (int pass = 0; pass < 2; pass++) {
        Method *ms = pass == 0 ? c->methods : extra;
        int cnt = pass == 0 ? c->n_methods : nextra;
        for (int i = 0; i < cnt; i++) {
            Method *m = &ms[i];
            if (m->access & (ACC_STATIC | ACC_PRIVATE)) continue;
            if (m->flags & (MF_CLINIT | MF_CONSTRUCTOR)) continue;
            int k = vt_find(vt, n, m->name, m->desc);
            if (k >= 0) { vt[k] = m; m->vtable_index = (int16_t)k; }
            else { m->vtable_index = (int16_t)n; vt[n++] = m; }
        }
    }
    if (!(c->access & ACC_INTERFACE)) {
        for (Class *k = c; k; k = k->super)
            for (int i = 0; i < k->n_interfaces; i++) add_defaults(k->interfaces[i], &vt, &n, &cap);
    }
    c->vtable = vt;
    c->vtable_len = (uint16_t)n;
}

bool class_link(Thread *t, Class *c) {
    if (c->state >= CS_LINKED) return true;
    if (c->name == sym_c("java/lang/ref/Reference")) g_reference_class = c;
    layout_fields(c);
    build_vtable(c, NULL, 0);
    for (int i = 0; i < c->n_methods; i++) {
        Method *m = &c->methods[i];
        if (m->access & ACC_NATIVE) {
            m->native = native_lookup(c, m);
        } else if (!m->code && !(m->access & ACC_ABSTRACT)) {
            m->access |= ACC_ABSTRACT;
        }
    }
    /* intrinsics may also replace Java methods, but never a Java overload
     * of a native method (the native entry is meant for the native one) */
    for (int i = 0; i < c->n_methods; i++) {
        Method *m = &c->methods[i];
        if (!(m->access & ACC_NATIVE) && !m->native) {
            NativeFn fn = native_lookup(c, m);
            for (int j = 0; fn && j < c->n_methods; j++)
                if ((c->methods[j].access & ACC_NATIVE) && c->methods[j].name == m->name && c->methods[j].native == fn)
                    fn = NULL;
            if (fn) m->native = fn;
        }
    }
    c->state = CS_LINKED;
    (void)t;
    return true;
}

/* ------------------------------------------------------------------ */
/* loading                                                             */
/* ------------------------------------------------------------------ */

Class *class_load(Thread *t, Symbol *name) {
    Class *c = class_find_loaded(name);
    if (c) return c;
    if (name->str[0] == '[') {
        Class *comp = class_from_descriptor(t, name->str + 1, name->len - 1);
        if (!comp) return NULL;
        return class_array_of(t, comp);
    }
    char buf[300];
    sym_to_cstr(name, buf, sizeof buf);
    uint32_t len;
    ClassPathEntry *src;
    const uint32_t *cpoffs;
    const uint16_t *cpslots;
    const u1 *data = classpath_load_bytes(buf, &len, &src, &cpoffs, &cpslots);
    if (!data) {
        if (t) {
            for (char *q = buf; *q; q++) if (*q == '/') *q = '.';
            throw_new(t, "java/lang/NoClassDefFoundError", buf);
        }
        return NULL;
    }
    { extern volatile const char *vm_where; vm_where = "class load"; }
    vm_log("[load %s]\n", buf);
    return class_define(t, data, len, src, cpoffs, cpslots);
}

Class *class_load_c(Thread *t, const char *name) {
    return class_load(t, sym_c(name));
}

/* ------------------------------------------------------------------ */
/* lookups                                                             */
/* ------------------------------------------------------------------ */

Method *class_find_declared_method(Class *c, Symbol *name, Symbol *desc) {
    for (int i = 0; i < c->n_methods; i++)
        if (c->methods[i].name == name && (!desc || c->methods[i].desc == desc)) return &c->methods[i];
    return NULL;
}

static Method *find_in_ifaces(Class *c, Symbol *name, Symbol *desc) {
    for (int i = 0; i < c->n_interfaces; i++) {
        Method *m = class_find_declared_method(c->interfaces[i], name, desc);
        if (m && !(m->access & ACC_STATIC)) return m;
        m = find_in_ifaces(c->interfaces[i], name, desc);
        if (m) return m;
    }
    return NULL;
}

Method *class_find_method(Class *c, Symbol *name, Symbol *desc) {
    for (Class *k = c; k; k = k->super) {
        Method *m = class_find_declared_method(k, name, desc);
        if (m) return m;
    }
    for (Class *k = c; k; k = k->super) {
        Method *m = find_in_ifaces(k, name, desc);
        if (m) return m;
    }
    return NULL;
}

Method *class_find_method_c(Class *c, const char *name, const char *desc) {
    return class_find_method(c, sym_c(name), desc ? sym_c(desc) : NULL);
}

Method *class_lookup_virtual(Class *c, Symbol *name, Symbol *desc) {
    int k = vt_find(c->vtable, c->vtable_len, name, desc);
    if (k >= 0) return c->vtable[k];
    return class_find_method(c, name, desc);
}

Method *class_lookup_interface(Class *c, Symbol *name, Symbol *desc) {
    int k = vt_find(c->vtable, c->vtable_len, name, desc);
    if (k >= 0) return c->vtable[k];
    return class_find_method(c, name, desc);
}

Field *class_find_field(Class *c, Symbol *name, Symbol *desc) {
    for (Class *k = c; k; k = k->super) {
        for (int i = 0; i < k->n_fields; i++)
            if (k->fields[i].name == name && (!desc || k->fields[i].desc == desc)) return &k->fields[i];
        for (int i = 0; i < k->n_interfaces; i++) {
            Field *f = class_find_field(k->interfaces[i], name, desc);
            if (f) return f;
        }
    }
    return NULL;
}

Field *class_find_field_c(Class *c, const char *name) {
    return class_find_field(c, sym_c(name), NULL);
}

uint32_t field_offset_c(Class *c, const char *name) {
    Field *f = class_find_field_c(c, name);
    if (!f) vm_fatal("missing field %.*s.%s", c->name->len, c->name->str, name);
    return f->offset;
}

static bool implements(Class *c, Class *iface) {
    for (Class *k = c; k; k = k->super)
        for (int i = 0; i < k->n_interfaces; i++) {
            if (k->interfaces[i] == iface) return true;
            if (implements(k->interfaces[i], iface)) return true;
        }
    return false;
}

bool class_is_subclass(Class *c, Class *of) {
    if (c == of) return true;
    if (of == vm.c_Object) return !c->is_primitive;
    if (c->is_array) {
        if (of->is_array) {
            Class *a = c->component, *b = of->component;
            if (a->is_primitive || b->is_primitive) return a == b;
            return class_is_subclass(a, b);
        }
        return of == vm.c_Cloneable || of == vm.c_Serializable;
    }
    if (of->access & ACC_INTERFACE) return implements(c, of);
    for (Class *k = c->super; k; k = k->super)
        if (k == of) return true;
    return false;
}

bool instance_of(Object *o, Class *c) {
    return o && class_is_subclass(o->cls, c);
}

Object *class_mirror(Class *c) {
    if (c->mirror) return c->mirror;
    Object *m = gc_alloc_object(vm.c_Class);
    if (!m) return NULL;
    *(jlong *)((uint8_t *)m + vm.off_Class_vmref) = (jlong)(uintptr_t)c;
    c->mirror = m;
    return m;
}

Class *mirror_to_class(Object *mirror) {
    if (!mirror) return NULL;
    return (Class *)(uintptr_t)*(jlong *)((uint8_t *)mirror + vm.off_Class_vmref);
}

/* ------------------------------------------------------------------ */
/* synthetic classes (lambda proxies)                                  */
/* ------------------------------------------------------------------ */

Class *class_make_synthetic(Thread *t, const char *name, Class *super, Class **ifaces, int nif,
                            int extra_field_bytes, uint16_t *ref_offs, int nref) {
    Class *c = meta_alloc(sizeof(Class));
    c->name = sym_c(name);
    c->super = super;
    c->access = ACC_PUBLIC | ACC_FINAL | ACC_SYNTHETIC;
    c->n_interfaces = (uint16_t)nif;
    c->interfaces = meta_alloc(sizeof(Class *) * (nif ? nif : 1));
    memcpy(c->interfaces, ifaces, sizeof(Class *) * nif);
    c->instance_size = (uint32_t)((super->instance_size + extra_field_bytes + 7) & ~7);
    c->n_ref_offsets = (uint16_t)(super->n_ref_offsets + nref);
    c->ref_offsets = meta_alloc(sizeof(uint16_t) * (c->n_ref_offsets + 1));
    memcpy(c->ref_offsets, super->ref_offsets, sizeof(uint16_t) * super->n_ref_offsets);
    memcpy(c->ref_offsets + super->n_ref_offsets, ref_offs, sizeof(uint16_t) * nref);
    c->state = CS_INITIALIZED;
    c->source = super->source;
    build_vtable(c, NULL, 0);
    table_add(c);
    (void)t;
    return c;
}

/* Add (or override) a virtual method of a synthetic class. */
void class_add_method(Class *c, Method *m) {
    m->cls = c;
    int k = vt_find(c->vtable, c->vtable_len, m->name, m->desc);
    if (k >= 0) { c->vtable[k] = m; m->vtable_index = (int16_t)k; return; }
    Method **nv = meta_alloc(sizeof(Method *) * (c->vtable_len + 1));
    memcpy(nv, c->vtable, sizeof(Method *) * c->vtable_len);
    m->vtable_index = (int16_t)c->vtable_len;
    nv[c->vtable_len++] = m;
    c->vtable = nv;
}

/* ------------------------------------------------------------------ */
/* system bootstrap                                                    */
/* ------------------------------------------------------------------ */

static Class *must(Thread *t, const char *n) {
    Class *c = class_load_c(t, n);
    if (!c) vm_fatal("cannot load system class %s", n);
    return c;
}

void class_init_system(void) {
    vm.class_table_size = CLASS_TABLE_SIZE;
    vm.class_table = meta_alloc(sizeof(Class *) * CLASS_TABLE_SIZE);
    S_init = sym_c("<init>");
    S_clinit = sym_c("<clinit>");
    S_Code = sym_c("Code");
    S_LineNumberTable = sym_c("LineNumberTable");
    S_SourceFile = sym_c("SourceFile");
    S_ConstantValue = sym_c("ConstantValue");
    S_BootstrapMethods = sym_c("BootstrapMethods");
    make_primitives();

    vm.c_Object = must(NULL, "java/lang/Object");
    vm.c_Cloneable = must(NULL, "java/lang/Cloneable");
    vm.c_Serializable = must(NULL, "java/io/Serializable");
    vm.c_Class = must(NULL, "java/lang/Class");
    vm.off_Class_vmref = field_offset_c(vm.c_Class, "vmref");
    vm.c_String = must(NULL, "java/lang/String");
    vm.off_String_value = field_offset_c(vm.c_String, "value");
    vm.off_String_hash = field_offset_c(vm.c_String, "hash");
    vm.c_charArray = class_array_of(NULL, vm.prim[T_CHAR]);
    vm.c_byteArray = class_array_of(NULL, vm.prim[T_BYTE]);
    vm.c_intArray = class_array_of(NULL, vm.prim[T_INT]);
    vm.c_longArray = class_array_of(NULL, vm.prim[T_LONG]);
    vm.c_ObjectArray = class_array_of(NULL, vm.c_Object);
    vm.c_StringArray = class_array_of(NULL, vm.c_String);
    must(NULL, "java/lang/ref/Reference");
    vm.c_Throwable = must(NULL, "java/lang/Throwable");
    vm.off_Throwable_message = field_offset_c(vm.c_Throwable, "detailMessage");
    vm.off_Throwable_backtrace = field_offset_c(vm.c_Throwable, "backtrace");
    vm.off_Throwable_cause = field_offset_c(vm.c_Throwable, "cause");
    vm.c_Thread = must(NULL, "java/lang/Thread");
    vm.off_Thread_vmref = field_offset_c(vm.c_Thread, "vmref");
    vm.off_Thread_name = field_offset_c(vm.c_Thread, "name");
    vm.off_Thread_daemon = field_offset_c(vm.c_Thread, "daemon");
    vm.off_Thread_priority = field_offset_c(vm.c_Thread, "priority");
    vm.c_StackTraceElement = must(NULL, "java/lang/StackTraceElement");
    vm.c_Enum = must(NULL, "java/lang/Enum");
    vm.off_Enum_name = field_offset_c(vm.c_Enum, "name");
    vm.off_Enum_ordinal = field_offset_c(vm.c_Enum, "ordinal");
    static const struct { const char *n; int t; Class **slot; } boxes[] = {
        {"java/lang/Integer", T_INT, &vm.c_Integer}, {"java/lang/Long", T_LONG, &vm.c_Long},
        {"java/lang/Short", T_SHORT, &vm.c_Short}, {"java/lang/Byte", T_BYTE, &vm.c_Byte},
        {"java/lang/Character", T_CHAR, &vm.c_Character}, {"java/lang/Boolean", T_BOOLEAN, &vm.c_Boolean},
        {"java/lang/Float", T_FLOAT, &vm.c_Float}, {"java/lang/Double", T_DOUBLE, &vm.c_Double},
    };
    for (unsigned i = 0; i < sizeof boxes / sizeof boxes[0]; i++) {
        *boxes[i].slot = must(NULL, boxes[i].n);
        vm.off_box_value[boxes[i].t] = field_offset_c(*boxes[i].slot, "value");
    }
    vm.c_Void = must(NULL, "java/lang/Void");
}
