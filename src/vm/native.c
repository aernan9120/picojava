/*
 * Native method registry and boxing helpers.
 */
#include "native.h"
#include <stdio.h>

static const NativeEntry *const tables[] = { natives_lang, natives_io, natives_picocalc };

static int unsatisfied(Thread *t, Method *m, Slot *args, Slot *ret) {
    (void)args; (void)ret;
    throw_newf(t, "java/lang/UnsatisfiedLinkError", "%.*s.%.*s%.*s", m->cls->name->len, m->cls->name->str,
               m->name->len, m->name->str, m->desc->len, m->desc->str);
    return NAT_EXC;
}

NativeFn native_lookup(Class *c, Method *m) {
    for (unsigned ti = 0; ti < sizeof tables / sizeof tables[0]; ti++) {
        for (const NativeEntry *e = tables[ti]; e->cls; e++) {
            if (!sym_eq_c(c->name, e->cls) || !sym_eq_c(m->name, e->name)) continue;
            if (e->desc && !sym_eq_c(m->desc, e->desc)) continue;
            return e->fn;
        }
    }
    return (m->access & ACC_NATIVE) ? unsatisfied : NULL;
}

void natives_init(void) {}

char *java_name(const Symbol *s, char *buf, size_t n) {
    sym_to_cstr(s, buf, n);
    for (char *p = buf; *p; p++) if (*p == '/') *p = '.';
    return buf;
}

Object *make_string_array(Thread *t, int n) {
    Object *a = gc_alloc_array(vm.c_StringArray, n);
    if (!a) t->exception = vm.oom_error;
    return a;
}

static Class *box_class(int type) {
    switch (type) {
    case T_BOOLEAN: return vm.c_Boolean; case T_CHAR: return vm.c_Character;
    case T_FLOAT: return vm.c_Float; case T_DOUBLE: return vm.c_Double;
    case T_BYTE: return vm.c_Byte; case T_SHORT: return vm.c_Short;
    case T_INT: return vm.c_Integer; case T_LONG: return vm.c_Long;
    default: return NULL;
    }
}

Object *box_value(Thread *t, int type, const Slot *v) {
    Class *c = box_class(type);
    if (!c) return NULL;
    Object *o = gc_alloc_object(c);
    if (!o) { t->exception = vm.oom_error; return NULL; }
    uint8_t *p = (uint8_t *)o + vm.off_box_value[type];
    switch (type) {
    case T_BOOLEAN: case T_BYTE: *(int8_t *)p = (int8_t)v->i; break;
    case T_CHAR: case T_SHORT: *(int16_t *)p = (int16_t)v->i; break;
    case T_INT: case T_FLOAT: *(jint *)p = v->i; break;
    case T_LONG: case T_DOUBLE: memcpy(p, v, 8); break;
    }
    return o;
}

bool unbox_value(Thread *t, Object *o, int type, Slot *out) {
    if (!o) { throw_npe(t); return false; }
    uint8_t *p = (uint8_t *)o + vm.off_box_value[type];
    switch (type) {
    case T_BOOLEAN: out->i = *(uint8_t *)p; break;
    case T_BYTE: out->i = *(int8_t *)p; break;
    case T_CHAR: out->i = *(uint16_t *)p; break;
    case T_SHORT: out->i = *(int16_t *)p; break;
    case T_INT: case T_FLOAT: out->i = *(jint *)p; break;
    case T_LONG: case T_DOUBLE: memcpy(out, p, 8); break;
    }
    return true;
}
