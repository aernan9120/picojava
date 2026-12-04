/*
 * Constant pool resolution with caching in Class.cp_cache.
 */
#include "vm.h"
#include <stdio.h>

Class *resolve_class(Thread *t, Class *c, u2 idx) {
    void *r = CP_CACHE(c, idx);
    if (r) return r;
    const char *n; size_t l;
    cp_class_name(c, idx, &n, &l);
    Class *k = class_load(t, sym_intern(n, l));
    if (k) CP_CACHE(c, idx) = k;
    return k;
}

Field *resolve_field(Thread *t, Class *c, u2 idx, bool is_static) {
    void *r = CP_CACHE(c, idx);
    if (r) return r;
    const u1 *p = c->data + c->cp_off[idx];
    Class *k = resolve_class(t, c, rd_u2(p + 1));
    if (!k) return NULL;
    Symbol *name, *desc;
    cp_name_and_type(c, rd_u2(p + 3), &name, &desc);
    Field *f = class_find_field(k, name, desc);
    if (!f) {
        throw_newf(t, "java/lang/NoSuchFieldError", "%.*s", name->len, name->str);
        return NULL;
    }
    if (((f->access & ACC_STATIC) != 0) != is_static) {
        throw_newf(t, "java/lang/IncompatibleClassChangeError", "field %.*s", name->len, name->str);
        return NULL;
    }
    CP_CACHE(c, idx) = f;
    return f;
}

Method *resolve_method(Thread *t, Class *c, u2 idx) {
    void *r = CP_CACHE(c, idx);
    if (r) return r;
    const u1 *p = c->data + c->cp_off[idx];
    Class *k = resolve_class(t, c, rd_u2(p + 1));
    if (!k) return NULL;
    Symbol *name, *desc;
    cp_name_and_type(c, rd_u2(p + 3), &name, &desc);
    Method *m = class_find_method(k, name, desc);
    if (!m && k->is_array) m = class_find_method(vm.c_Object, name, desc);
    if (!m) {
        throw_newf(t, "java/lang/NoSuchMethodError", "%.*s.%.*s%.*s", k->name->len, k->name->str,
                   name->len, name->str, desc->len, desc->str);
        return NULL;
    }
    CP_CACHE(c, idx) = m;
    return m;
}

Object *resolve_string(Thread *t, Class *c, u2 idx) {
    void *r = CP_CACHE(c, idx);
    if (r) return r;
    const u1 *p = c->data + c->cp_off[idx];
    Symbol *s = cp_utf8(c, rd_u2(p + 1));
    Object *str = str_intern_utf8(t, s->str, s->len);
    if (str) CP_CACHE(c, idx) = str;
    return str;
}
