/*
 * Natives for java.lang.* and java.lang.reflect.Array
 */
#include "native.h"
#include "../platform/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

/* ------------------------------------------------------------------ */
/* java.lang.Object                                                    */
/* ------------------------------------------------------------------ */

static jint identity_hash(Object *o) {
    uintptr_t a = (uintptr_t)o;
    uint32_t h = (uint32_t)(a >> 3) * 2654435761u;
    return (jint)(h & 0x7fffffff);
}

NATIVE(Object_getClass) {
    UNUSED_NATIVE_ARGS;
    Object *mir = class_mirror(((Object *)args[0].ref)->cls);
    if (!mir) { t->exception = vm.oom_error; return NAT_EXC; }
    ret->ref = mir;
    return NAT_OK;
}

NATIVE(Object_hashCode) {
    UNUSED_NATIVE_ARGS;
    ret->i = identity_hash(args[0].ref);
    return NAT_OK;
}

NATIVE(Object_clone) {
    UNUSED_NATIVE_ARGS;
    Object *o = args[0].ref;
    Object *c;
    if (o->cls->is_array) {
        c = gc_alloc_array(o->cls, ARR_LEN(o));
        if (!c) { t->exception = vm.oom_error; return NAT_EXC; }
        memcpy(ARRAY_DATA(c), ARRAY_DATA(o), (size_t)ARR_LEN(o) * o->cls->elem_size);
    } else {
        if (!class_is_subclass(o->cls, vm.c_Cloneable)) {
            char buf[120];
            throw_new(t, "java/lang/CloneNotSupportedException", java_name(o->cls->name, buf, sizeof buf));
            return NAT_EXC;
        }
        c = gc_alloc_object(o->cls);
        if (!c) { t->exception = vm.oom_error; return NAT_EXC; }
        memcpy((uint8_t *)c + sizeof(Object), (uint8_t *)o + sizeof(Object), o->cls->instance_size - sizeof(Object));
    }
    ret->ref = c;
    return NAT_OK;
}

NATIVE(Object_notify) { UNUSED_NATIVE_ARGS; return obj_notify(t, args[0].ref, false); }
NATIVE(Object_notifyAll) { UNUSED_NATIVE_ARGS; return obj_notify(t, args[0].ref, true); }
NATIVE(Object_wait) {
    UNUSED_NATIVE_ARGS;
    jlong ms = slot_get_long(&args[1]);
    if (ms < 0) { throw_new(t, "java/lang/IllegalArgumentException", "timeout value is negative"); return NAT_EXC; }
    return obj_wait(t, args[0].ref, ms);
}

/* ------------------------------------------------------------------ */
/* java.lang.Class                                                     */
/* ------------------------------------------------------------------ */

#define THIS_CLASS mirror_to_class(args[0].ref)

NATIVE(Class_getName0) {
    UNUSED_NATIVE_ARGS;
    char buf[300];
    Object *s = str_new_c(t, java_name(THIS_CLASS->name, buf, sizeof buf));
    if (!s) return NAT_EXC;
    ret->ref = s;
    return NAT_OK;
}

NATIVE(Class_forName0) {
    UNUSED_NATIVE_ARGS;
    Object *ns = args[0].ref;
    if (!ns) { throw_npe(t); return NAT_EXC; }
    char buf[300];
    str_to_cstr(ns, buf, sizeof buf);
    for (char *p = buf; *p; p++) if (*p == '.') *p = '/';
    Class *c = class_load_c(t, buf);
    if (!c) {
        t->exception = NULL;
        str_to_cstr(ns, buf, sizeof buf);
        throw_new(t, "java/lang/ClassNotFoundException", buf);
        return NAT_EXC;
    }
    if (args[1].i) {
        int r = ensure_initialized(t, c);
        if (r) return r;
    }
    ret->ref = class_mirror(c);
    return NAT_OK;
}

NATIVE(Class_isInstance) { UNUSED_NATIVE_ARGS; ret->i = instance_of(args[1].ref, THIS_CLASS); return NAT_OK; }
NATIVE(Class_isAssignableFrom) {
    UNUSED_NATIVE_ARGS;
    Class *o = mirror_to_class(args[1].ref);
    if (!o) { throw_npe(t); return NAT_EXC; }
    Class *c = THIS_CLASS;
    if (c->is_primitive || o->is_primitive) ret->i = c == o;
    else ret->i = class_is_subclass(o, c);
    return NAT_OK;
}
NATIVE(Class_isInterface) { UNUSED_NATIVE_ARGS; ret->i = (THIS_CLASS->access & ACC_INTERFACE) != 0; return NAT_OK; }
NATIVE(Class_isArray) { UNUSED_NATIVE_ARGS; ret->i = THIS_CLASS->is_array; return NAT_OK; }
NATIVE(Class_isPrimitive) { UNUSED_NATIVE_ARGS; ret->i = THIS_CLASS->is_primitive; return NAT_OK; }
NATIVE(Class_getModifiers) { UNUSED_NATIVE_ARGS; ret->i = THIS_CLASS->access & 0x7fff; return NAT_OK; }
NATIVE(Class_getSuperclass) {
    UNUSED_NATIVE_ARGS;
    Class *c = THIS_CLASS;
    ret->ref = (c->super && !(c->access & ACC_INTERFACE)) ? class_mirror(c->super) : NULL;
    return NAT_OK;
}
NATIVE(Class_getComponentType) {
    UNUSED_NATIVE_ARGS;
    Class *c = THIS_CLASS;
    ret->ref = c->is_array ? class_mirror(c->component) : NULL;
    return NAT_OK;
}
NATIVE(Class_getInterfaces0) {
    UNUSED_NATIVE_ARGS;
    Class *c = THIS_CLASS;
    Class *ca = class_array_of(t, vm.c_Class);
    Object *a = gc_alloc_array(ca, c->n_interfaces);
    if (!a) { t->exception = vm.oom_error; return NAT_EXC; }
    for (int i = 0; i < c->n_interfaces; i++) {
        Object *mir = class_mirror(c->interfaces[i]);
        ((Object **)ARRAY_DATA(a))[i] = mir;
    }
    ret->ref = a;
    return NAT_OK;
}
NATIVE(Class_getPrimitiveClass) {
    UNUSED_NATIVE_ARGS;
    char buf[16];
    str_to_cstr(args[0].ref, buf, sizeof buf);
    for (int i = 0; i < 16; i++) {
        Class *p = vm.prim[i];
        if (p && sym_eq_c(p->name, buf)) { ret->ref = class_mirror(p); return NAT_OK; }
    }
    throw_new(t, "java/lang/IllegalArgumentException", buf);
    return NAT_EXC;
}
NATIVE(Class_newInstance0) {
    UNUSED_NATIVE_ARGS;
    Class *c = THIS_CLASS;
    if (c->is_primitive || c->is_array || (c->access & (ACC_ABSTRACT | ACC_INTERFACE))) {
        char buf[120];
        throw_new(t, "java/lang/InstantiationException", java_name(c->name, buf, sizeof buf));
        return NAT_EXC;
    }
    int r = ensure_initialized(t, c);
    if (r) return r;
    Method *init = class_find_declared_method(c, sym_c("<init>"), sym_c("()V"));
    if (!init) {
        char buf[120];
        throw_new(t, "java/lang/NoSuchMethodException", java_name(c->name, buf, sizeof buf));
        return NAT_EXC;
    }
    Object *o = gc_alloc_object(c);
    if (!o) { t->exception = vm.oom_error; return NAT_EXC; }
    args[0].ref = o;
    r = invoke_method(t, init, args, ret);
    if (r == NAT_PUSHED) {
        t->frame->flags |= FF_RET_OBJ;
        t->frame->ret_obj = o;
    } else if (r == NAT_OK) ret->ref = o;
    return r;
}
NATIVE(Class_getEnumConstants0) {
    UNUSED_NATIVE_ARGS;
    Class *c = THIS_CLASS;
    Method *vals = class_find_declared_method(c, sym_c("values"), NULL);
    if (!vals || !(vals->access & ACC_STATIC) || vals->arg_slots != 0) { ret->ref = NULL; return NAT_OK; }
    return invoke_method(t, vals, args, ret);
}
NATIVE(Class_desiredAssertionStatus) { UNUSED_NATIVE_ARGS; ret->i = 0; return NAT_OK; }
NATIVE(Class_isEnum0) {
    UNUSED_NATIVE_ARGS;
    Class *c = THIS_CLASS;
    ret->i = (c->access & ACC_ENUM) && c->super == vm.c_Enum;
    return NAT_OK;
}
NATIVE(Class_getDeclaringClass0) {
    UNUSED_NATIVE_ARGS;
    Class *c = THIS_CLASS;
    /* derive from name Outer$Inner */
    const char *s = c->name->str;
    int n = c->name->len;
    int i = n - 1;
    while (i > 0 && s[i] != '$') i--;
    if (i <= 0) { ret->ref = NULL; return NAT_OK; }
    Class *o = class_find_loaded(sym_intern(s, (size_t)i));
    ret->ref = o ? class_mirror(o) : NULL;
    return NAT_OK;
}

/* ------------------------------------------------------------------ */
/* java.lang.System / Runtime                                          */
/* ------------------------------------------------------------------ */

NATIVE(System_arraycopy) {
    UNUSED_NATIVE_ARGS;
    Object *src = args[0].ref, *dst = args[2].ref;
    jint sp = args[1].i, dp = args[3].i, len = args[4].i;
    if (!src || !dst) { throw_npe(t); return NAT_EXC; }
    if (!src->cls->is_array || !dst->cls->is_array) {
        throw_new(t, "java/lang/ArrayStoreException", "arraycopy: not an array");
        return NAT_EXC;
    }
    if (len < 0 || sp < 0 || dp < 0 || (int64_t)sp + len > ARR_LEN(src) || (int64_t)dp + len > ARR_LEN(dst)) {
        throw_newf(t, "java/lang/ArrayIndexOutOfBoundsException", "arraycopy: last source index %d out of bounds for length %d",
                   sp + len, ARR_LEN(src));
        return NAT_EXC;
    }
    Class *sc = src->cls->component, *dc = dst->cls->component;
    if (sc->is_primitive || dc->is_primitive) {
        if (sc != dc) { throw_new(t, "java/lang/ArrayStoreException", "arraycopy: type mismatch"); return NAT_EXC; }
        size_t es = src->cls->elem_size;
        memmove((uint8_t *)ARRAY_DATA(dst) + (size_t)dp * es, (uint8_t *)ARRAY_DATA(src) + (size_t)sp * es, (size_t)len * es);
        return NAT_OK;
    }
    Object **s = ARRAY_DATA(src), **d = ARRAY_DATA(dst);
    if (class_is_subclass(sc, dc)) {
        memmove(d + dp, s + sp, sizeof(Object *) * (size_t)len);
        return NAT_OK;
    }
    for (jint i = 0; i < len; i++) {
        Object *v = s[sp + i];
        if (v && !class_is_subclass(v->cls, dc)) {
            throw_new(t, "java/lang/ArrayStoreException", "arraycopy: element type mismatch");
            return NAT_EXC;
        }
        d[dp + i] = v;
    }
    return NAT_OK;
}

NATIVE(System_currentTimeMillis) { UNUSED_NATIVE_ARGS; slot_set_long(ret, (jlong)plat_wallclock_ms()); return NAT_OK; }
NATIVE(System_nanoTime) { UNUSED_NATIVE_ARGS; slot_set_long(ret, (jlong)(plat_time_us() * 1000)); return NAT_OK; }
NATIVE(System_identityHashCode) { UNUSED_NATIVE_ARGS; ret->i = args[0].ref ? identity_hash(args[0].ref) : 0; return NAT_OK; }
NATIVE(System_exit0) {
    UNUSED_NATIVE_ARGS;
    vm.exit_requested = 1;
    vm.exit_code = args[0].i;
    return NAT_YIELD;
}

NATIVE(System_getProperty0) {
    UNUSED_NATIVE_ARGS;
    char key[64];
    str_to_cstr(args[0].ref, key, sizeof key);
    const char *v = NULL;
    char tmp[64];
    if (!strcmp(key, "java.version")) v = "1.8.0-pjvm";
    else if (!strcmp(key, "java.specification.version")) v = "1.8";
    else if (!strcmp(key, "java.vendor")) v = "PicoJVM";
    else if (!strcmp(key, "java.vm.name")) v = "PicoJVM";
    else if (!strcmp(key, "java.vm.version")) v = PJVM_VERSION;
    else if (!strcmp(key, "java.class.version")) v = "52.0";
    else if (!strcmp(key, "os.name")) v = plat_name();
#ifdef PJVM_PICO
    else if (!strcmp(key, "os.arch")) v = "arm";
#else
    else if (!strcmp(key, "os.arch")) v = "host";
#endif
    else if (!strcmp(key, "os.version")) v = PJVM_VERSION;
    else if (!strcmp(key, "file.separator")) v = "/";
    else if (!strcmp(key, "path.separator")) v = ":";
    else if (!strcmp(key, "line.separator")) v = "\n";
    else if (!strcmp(key, "file.encoding")) v = "UTF-8";
    else if (!strcmp(key, "user.dir")) v = vm.user_dir ? vm.user_dir : "/";
    else if (!strcmp(key, "user.home")) v = "/";
    else if (!strcmp(key, "user.name")) v = "picocalc";
    else if (!strcmp(key, "java.io.tmpdir")) v = "/tmp";
    else if (!strcmp(key, "java.home")) v = "/";
    else if (!strcmp(key, "picocalc.psram")) { snprintf(tmp, sizeof tmp, "%u", (unsigned)plat_psram_size()); v = tmp; }
    if (!v) { ret->ref = NULL; return NAT_OK; }
    Object *s = str_new_c(t, v);
    if (!s) return NAT_EXC;
    ret->ref = s;
    return NAT_OK;
}

NATIVE(Runtime_freeMemory) { UNUSED_NATIVE_ARGS; slot_set_long(ret, (jlong)heap_free_bytes()); return NAT_OK; }
NATIVE(Runtime_totalMemory) { UNUSED_NATIVE_ARGS; slot_set_long(ret, (jlong)heap_total_bytes()); return NAT_OK; }
NATIVE(Runtime_gc) { UNUSED_NATIVE_ARGS; gc_collect(); return NAT_OK; }
NATIVE(Runtime_availableProcessors) { UNUSED_NATIVE_ARGS; ret->i = 1; return NAT_OK; }

/* ------------------------------------------------------------------ */
/* java.lang.Thread                                                    */
/* ------------------------------------------------------------------ */

static Thread *thread_of(Object *jt) {
    return (Thread *)(uintptr_t)*FIELD_PTR(jt, vm.off_Thread_vmref, jlong);
}

NATIVE(Thread_currentThread) { UNUSED_NATIVE_ARGS; ret->ref = t->jthread; return NAT_OK; }

NATIVE(Thread_start0) {
    UNUSED_NATIVE_ARGS;
    Object *jt = args[0].ref;
    Method *run0 = class_find_method_c(jt->cls, "run0", "()V");
    if (!run0) { throw_new(t, "java/lang/InternalError", "Thread.run0"); return NAT_EXC; }
    Thread *nt = thread_new(jt, PJVM_THREAD_STACK_SLOTS);
    if (!nt) { throw_new(t, "java/lang/OutOfMemoryError", "unable to create new native thread"); return NAT_EXC; }
    nt->stack_base[0].ref = jt;
    Frame *f = push_frame(nt, run0, nt->stack_base);
    if (!f) { thread_free(nt); throw_new(t, "java/lang/OutOfMemoryError", "thread stack"); return NAT_EXC; }
    nt->state = TS_RUNNABLE;
    return NAT_OK;
}

NATIVE(Thread_sleep0) {
    UNUSED_NATIVE_ARGS;
    jlong ms = slot_get_long(&args[0]);
    if (t->phase == 0) {
        if (t->interrupted) {
            t->interrupted = 0;
            throw_new(t, "java/lang/InterruptedException", "sleep interrupted");
            return NAT_EXC;
        }
        if (ms <= 0) return NAT_YIELD;
        t->state = TS_SLEEPING;
        t->wake_time = vm_time_us() + (uint64_t)ms * 1000;
        t->phase = 1;
        return NAT_BLOCK;
    }
    t->phase = 0;
    if (t->interrupted) {
        t->interrupted = 0;
        throw_new(t, "java/lang/InterruptedException", "sleep interrupted");
        return NAT_EXC;
    }
    return NAT_OK;
}

NATIVE(Thread_yield0) { UNUSED_NATIVE_ARGS; return NAT_YIELD; }

NATIVE(Thread_interrupt0) {
    UNUSED_NATIVE_ARGS;
    Thread *o = thread_of(args[0].ref);
    if (o) {
        o->interrupted = 1;
        if (o->state == TS_SLEEPING || o->state == TS_IOWAIT) o->wake_time = 0;
    }
    return NAT_OK;
}

NATIVE(Thread_isInterrupted0) {
    UNUSED_NATIVE_ARGS;
    Thread *o = thread_of(args[0].ref);
    ret->i = o ? o->interrupted : 0;
    if (o && args[1].i) o->interrupted = 0;
    return NAT_OK;
}

NATIVE(Thread_isAlive0) {
    UNUSED_NATIVE_ARGS;
    Thread *o = thread_of(args[0].ref);
    ret->i = o != NULL && o->state != TS_TERMINATED;
    return NAT_OK;
}

NATIVE(Thread_holdsLock) {
    UNUSED_NATIVE_ARGS;
    if (!args[0].ref) { throw_npe(t); return NAT_EXC; }
    ret->i = monitor_owned(t, args[0].ref);
    return NAT_OK;
}

NATIVE(Thread_setDaemon0) {
    UNUSED_NATIVE_ARGS;
    Thread *o = thread_of(args[0].ref);
    if (o) o->daemon = (uint8_t)args[1].i;
    return NAT_OK;
}

/* ------------------------------------------------------------------ */
/* java.lang.Throwable                                                 */
/* ------------------------------------------------------------------ */

NATIVE(Throwable_fillInStackTrace0) {
    UNUSED_NATIVE_ARGS;
    fill_backtrace(t, args[0].ref, 0);
    return NAT_OK;
}

NATIVE(Throwable_getStackTraceDepth) {
    UNUSED_NATIVE_ARGS;
    Object *bt = *FIELD_PTR(args[0].ref, vm.off_Throwable_backtrace, Object *);
    ret->i = bt ? ARR_LEN(bt) / 2 : 0;
    return NAT_OK;
}

NATIVE(Throwable_getStackTraceElement) {
    UNUSED_NATIVE_ARGS;
    Object *bt = *FIELD_PTR(args[0].ref, vm.off_Throwable_backtrace, Object *);
    jint i = args[1].i;
    if (!bt || i < 0 || i >= ARR_LEN(bt) / 2) { throw_new(t, "java/lang/IndexOutOfBoundsException", NULL); return NAT_EXC; }
    jlong *d = ARRAY_DATA(bt);
    Method *mm = (Method *)(uintptr_t)d[i * 2];
    jlong pc = d[i * 2 + 1];
    Class *sc = vm.c_StackTraceElement;
    Object *e = gc_alloc_object(sc);
    if (!e) { t->exception = vm.oom_error; return NAT_EXC; }
    char buf[200];
    Object *cn = str_new_c(t, java_name(mm->cls->name, buf, sizeof buf));
    Object *mn = str_new_utf8(t, mm->name->str, mm->name->len);
    Object *fn = mm->cls->source_file ? str_new_utf8(t, mm->cls->source_file->str, mm->cls->source_file->len) : NULL;
    if (t->exception) return NAT_EXC;
    *FIELD_PTR(e, field_offset_c(sc, "declaringClass"), Object *) = cn;
    *FIELD_PTR(e, field_offset_c(sc, "methodName"), Object *) = mn;
    *FIELD_PTR(e, field_offset_c(sc, "fileName"), Object *) = fn;
    *FIELD_PTR(e, field_offset_c(sc, "lineNumber"), jint) =
        (mm->access & ACC_NATIVE) ? -2 : (pc >= 0 ? method_line_number(mm, (uint32_t)pc) : -1);
    ret->ref = e;
    return NAT_OK;
}

/* ------------------------------------------------------------------ */
/* String, numbers                                                     */
/* ------------------------------------------------------------------ */

NATIVE(String_intern) { UNUSED_NATIVE_ARGS; ret->ref = str_intern(t, args[0].ref); return NAT_OK; }

NATIVE(Float_floatToRawIntBits) { UNUSED_NATIVE_ARGS; ret->i = args[0].i; return NAT_OK; }
NATIVE(Float_intBitsToFloat) { UNUSED_NATIVE_ARGS; ret->i = args[0].i; return NAT_OK; }
NATIVE(Double_doubleToRawLongBits) { UNUSED_NATIVE_ARGS; memcpy(ret, args, 8); return NAT_OK; }
NATIVE(Double_longBitsToDouble) { UNUSED_NATIVE_ARGS; memcpy(ret, args, 8); return NAT_OK; }

void fmt_double(double d, bool is_float, char *out) {
    if (isnan(d)) { strcpy(out, "NaN"); return; }
    if (isinf(d)) { strcpy(out, d > 0 ? "Infinity" : "-Infinity"); return; }
    if (d == 0) { strcpy(out, signbit(d) ? "-0.0" : "0.0"); return; }
    char buf[40];
    int maxp = is_float ? 9 : 17;
    for (int p = 1; p <= maxp; p++) {
        snprintf(buf, sizeof buf, "%.*e", p - 1, d);
        if (is_float ? ((float)strtod(buf, NULL) == (float)d) : (strtod(buf, NULL) == d)) break;
    }
    /* buf: [-]D[.DDD]e[+-]XX */
    char digits[24];
    int nd = 0;
    const char *s = buf;
    bool neg = false;
    if (*s == '-') { neg = true; s++; }
    while (*s && *s != 'e') { if (*s >= '0' && *s <= '9' && nd < 23) digits[nd++] = *s; s++; }
    int exp = atoi(s + 1);
    while (nd > 1 && digits[nd - 1] == '0') nd--;
    digits[nd] = 0;
    char *o = out;
    if (neg) *o++ = '-';
    double ad = fabs(d);
    if (ad >= 1e-3 && ad < 1e7) {
        if (exp >= 0) {
            for (int i = 0; i <= exp; i++) *o++ = i < nd ? digits[i] : '0';
            *o++ = '.';
            if (nd > exp + 1) for (int i = exp + 1; i < nd; i++) *o++ = digits[i];
            else *o++ = '0';
        } else {
            *o++ = '0'; *o++ = '.';
            for (int i = 0; i < -exp - 1; i++) *o++ = '0';
            for (int i = 0; i < nd; i++) *o++ = digits[i];
        }
        *o = 0;
    } else {
        *o++ = digits[0];
        *o++ = '.';
        if (nd > 1) for (int i = 1; i < nd; i++) *o++ = digits[i];
        else *o++ = '0';
        sprintf(o, "E%d", exp);
    }
}

NATIVE(Double_toString0) {
    UNUSED_NATIVE_ARGS;
    char buf[48];
    fmt_double(slot_get_double(args), false, buf);
    ret->ref = str_new_c(t, buf);
    return ret->ref ? NAT_OK : NAT_EXC;
}

NATIVE(Float_toString0) {
    UNUSED_NATIVE_ARGS;
    char buf[48];
    fmt_double(args[0].f, true, buf);
    ret->ref = str_new_c(t, buf);
    return ret->ref ? NAT_OK : NAT_EXC;
}

static bool parse_fp(Thread *t, Object *s, double *out) {
    if (!s) { throw_npe(t); return false; }
    char buf[128];
    str_to_cstr(s, buf, sizeof buf);
    char *p = buf;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    size_t n = strlen(p);
    while (n && (p[n - 1] == ' ' || p[n - 1] == '\t' || p[n - 1] == '\n' || p[n - 1] == '\r')) p[--n] = 0;
    if (n && (p[n - 1] == 'd' || p[n - 1] == 'D' || p[n - 1] == 'f' || p[n - 1] == 'F')) p[--n] = 0;
    const char *q = p;
    if (*q == '+' || *q == '-') q++;
    if (!strcmp(q, "Infinity")) { *out = (*p == '-') ? -INFINITY : INFINITY; return true; }
    if (!strcmp(q, "NaN")) { *out = NAN; return true; }
    if (!n || strpbrk(p, "iInN")) goto bad;  /* reject C-only forms like "inf", "nan" */
    char *end;
    errno = 0;
    *out = strtod(p, &end);
    if (*end) goto bad;
    return true;
bad:
    str_to_cstr(s, buf, sizeof buf);
    {
        char msg[160];
        snprintf(msg, sizeof msg, "For input string: \"%s\"", buf);
        throw_new(t, "java/lang/NumberFormatException", msg);
    }
    return false;
}

NATIVE(Double_parseDouble0) {
    UNUSED_NATIVE_ARGS;
    double d;
    if (!parse_fp(t, args[0].ref, &d)) return NAT_EXC;
    slot_set_double(ret, d);
    return NAT_OK;
}

NATIVE(Float_parseFloat0) {
    UNUSED_NATIVE_ARGS;
    double d;
    if (!parse_fp(t, args[0].ref, &d)) return NAT_EXC;
    ret->f = (float)d;
    return NAT_OK;
}

NATIVE(Formatter_fmtDouble) {
    UNUSED_NATIVE_ARGS;
    double v = slot_get_double(args);
    int conv = args[2].i, prec = args[3].i, alt = args[4].i;
    char fmt[16], buf[400];
    if (conv == 'a') snprintf(fmt, sizeof fmt, "%%%sa", alt ? "#" : "");
    else snprintf(fmt, sizeof fmt, "%%%s.%d%c", alt ? "#" : "", prec > 300 ? 300 : prec, conv);
    if (conv == 'a') snprintf(buf, sizeof buf, fmt, v);
    else snprintf(buf, sizeof buf, fmt, v);
    if (conv == 'e') {
        /* Java prints at least two exponent digits like C, fine */
    }
    ret->ref = str_new_c(t, buf);
    return ret->ref ? NAT_OK : NAT_EXC;
}

/* ------------------------------------------------------------------ */
/* java.lang.Math                                                      */
/* ------------------------------------------------------------------ */

#define MATH1(name, fn) NATIVE(Math_##name) { UNUSED_NATIVE_ARGS; slot_set_double(ret, fn(slot_get_double(args))); return NAT_OK; }
#define MATH2(name, fn) NATIVE(Math_##name) { UNUSED_NATIVE_ARGS; slot_set_double(ret, fn(slot_get_double(args), slot_get_double(args + 2))); return NAT_OK; }
MATH1(sin, sin) MATH1(cos, cos) MATH1(tan, tan) MATH1(asin, asin) MATH1(acos, acos) MATH1(atan, atan)
MATH1(exp, exp) MATH1(log, log) MATH1(log10, log10) MATH1(sqrt, sqrt) MATH1(cbrt, cbrt)
MATH1(floor, floor) MATH1(ceil, ceil) MATH1(rint, rint) MATH1(sinh, sinh) MATH1(cosh, cosh)
MATH1(tanh, tanh) MATH1(expm1, expm1) MATH1(log1p, log1p)
MATH2(atan2, atan2) MATH2(pow, pow) MATH2(hypot, hypot) MATH2(IEEEremainder, remainder)

/* ------------------------------------------------------------------ */
/* java.lang.reflect.Array                                             */
/* ------------------------------------------------------------------ */

NATIVE(Array_newInstance0) {
    UNUSED_NATIVE_ARGS;
    Class *c = mirror_to_class(args[0].ref);
    if (!c) { throw_npe(t); return NAT_EXC; }
    if (args[1].i < 0) { throw_new(t, "java/lang/NegativeArraySizeException", NULL); return NAT_EXC; }
    if (c == vm.prim[T_VOID]) { throw_new(t, "java/lang/IllegalArgumentException", NULL); return NAT_EXC; }
    Class *ac = class_array_of(t, c);
    Object *a = gc_alloc_array(ac, args[1].i);
    if (!a) { t->exception = vm.oom_error; return NAT_EXC; }
    ret->ref = a;
    return NAT_OK;
}

NATIVE(Array_getLength) {
    UNUSED_NATIVE_ARGS;
    Object *a = args[0].ref;
    if (!a) { throw_npe(t); return NAT_EXC; }
    if (!a->cls->is_array) { throw_new(t, "java/lang/IllegalArgumentException", "not an array"); return NAT_EXC; }
    ret->i = ARR_LEN(a);
    return NAT_OK;
}

/* ------------------------------------------------------------------ */
/* boot support: invoke static main(String[])                          */
/* ------------------------------------------------------------------ */

NATIVE(Boot_invokeMain) {
    UNUSED_NATIVE_ARGS;
    Class *c = mirror_to_class(args[0].ref);
    Method *mm = class_find_declared_method(c, sym_c("main"), sym_c("([Ljava/lang/String;)V"));
    if (!mm || !(mm->access & ACC_STATIC)) {
        /* Java 21+ style instance/no-arg main */
        mm = class_find_declared_method(c, sym_c("main"), sym_c("()V"));
        if (!mm || !(mm->access & ACC_STATIC)) {
            throw_new(t, "java/lang/NoSuchMethodError", "public static void main(String[] args)");
            return NAT_EXC;
        }
    }
    int r = ensure_initialized(t, c);
    if (r) return r;
    /* args[0] = class mirror, args[1] = String[] -> main(args) at args[0] */
    args[0] = args[1];
    return invoke_method(t, mm, args, ret);
}

const NativeEntry natives_lang[] = {
    {"java/lang/Object", "getClass", NULL, Object_getClass},
    {"java/lang/Object", "hashCode", NULL, Object_hashCode},
    {"java/lang/Object", "clone", NULL, Object_clone},
    {"java/lang/Object", "notify", NULL, Object_notify},
    {"java/lang/Object", "notifyAll", NULL, Object_notifyAll},
    {"java/lang/Object", "wait", "(J)V", Object_wait},
    {"java/lang/Class", "getName0", NULL, Class_getName0},
    {"java/lang/Class", "forName0", NULL, Class_forName0},
    {"java/lang/Class", "isInstance", NULL, Class_isInstance},
    {"java/lang/Class", "isAssignableFrom", NULL, Class_isAssignableFrom},
    {"java/lang/Class", "isInterface", NULL, Class_isInterface},
    {"java/lang/Class", "isArray", NULL, Class_isArray},
    {"java/lang/Class", "isPrimitive", NULL, Class_isPrimitive},
    {"java/lang/Class", "getModifiers", NULL, Class_getModifiers},
    {"java/lang/Class", "getSuperclass", NULL, Class_getSuperclass},
    {"java/lang/Class", "getComponentType", NULL, Class_getComponentType},
    {"java/lang/Class", "getInterfaces0", NULL, Class_getInterfaces0},
    {"java/lang/Class", "getPrimitiveClass", NULL, Class_getPrimitiveClass},
    {"java/lang/Class", "newInstance0", NULL, Class_newInstance0},
    {"java/lang/Class", "getEnumConstants0", NULL, Class_getEnumConstants0},
    {"java/lang/Class", "desiredAssertionStatus", NULL, Class_desiredAssertionStatus},
    {"java/lang/Class", "isEnum0", NULL, Class_isEnum0},
    {"java/lang/Class", "getDeclaringClass0", NULL, Class_getDeclaringClass0},
    {"java/lang/System", "arraycopy", NULL, System_arraycopy},
    {"java/lang/System", "currentTimeMillis", NULL, System_currentTimeMillis},
    {"java/lang/System", "nanoTime", NULL, System_nanoTime},
    {"java/lang/System", "identityHashCode", NULL, System_identityHashCode},
    {"java/lang/System", "exit0", NULL, System_exit0},
    {"java/lang/System", "getProperty0", NULL, System_getProperty0},
    {"java/lang/Runtime", "freeMemory", NULL, Runtime_freeMemory},
    {"java/lang/Runtime", "totalMemory", NULL, Runtime_totalMemory},
    {"java/lang/Runtime", "maxMemory", NULL, Runtime_totalMemory},
    {"java/lang/Runtime", "gc", NULL, Runtime_gc},
    {"java/lang/Runtime", "availableProcessors", NULL, Runtime_availableProcessors},
    {"java/lang/Thread", "currentThread", NULL, Thread_currentThread},
    {"java/lang/Thread", "start0", NULL, Thread_start0},
    {"java/lang/Thread", "sleep0", NULL, Thread_sleep0},
    {"java/lang/Thread", "yield0", NULL, Thread_yield0},
    {"java/lang/Thread", "interrupt0", NULL, Thread_interrupt0},
    {"java/lang/Thread", "isInterrupted0", NULL, Thread_isInterrupted0},
    {"java/lang/Thread", "isAlive0", NULL, Thread_isAlive0},
    {"java/lang/Thread", "holdsLock", NULL, Thread_holdsLock},
    {"java/lang/Thread", "setDaemon0", NULL, Thread_setDaemon0},
    {"java/lang/Throwable", "fillInStackTrace0", NULL, Throwable_fillInStackTrace0},
    {"java/lang/Throwable", "getStackTraceDepth", NULL, Throwable_getStackTraceDepth},
    {"java/lang/Throwable", "getStackTraceElement", NULL, Throwable_getStackTraceElement},
    {"java/lang/String", "intern", NULL, String_intern},
    {"java/lang/Float", "floatToRawIntBits", NULL, Float_floatToRawIntBits},
    {"java/lang/Float", "intBitsToFloat", NULL, Float_intBitsToFloat},
    {"java/lang/Float", "toString0", NULL, Float_toString0},
    {"java/lang/Float", "parseFloat0", NULL, Float_parseFloat0},
    {"java/lang/Double", "doubleToRawLongBits", NULL, Double_doubleToRawLongBits},
    {"java/lang/Double", "longBitsToDouble", NULL, Double_longBitsToDouble},
    {"java/lang/Double", "toString0", NULL, Double_toString0},
    {"java/lang/Double", "parseDouble0", NULL, Double_parseDouble0},
    {"java/util/Formatter", "fmtDouble", NULL, Formatter_fmtDouble},
    {"java/lang/Math", "sin", NULL, Math_sin},
    {"java/lang/Math", "cos", NULL, Math_cos},
    {"java/lang/Math", "tan", NULL, Math_tan},
    {"java/lang/Math", "asin", NULL, Math_asin},
    {"java/lang/Math", "acos", NULL, Math_acos},
    {"java/lang/Math", "atan", NULL, Math_atan},
    {"java/lang/Math", "exp", NULL, Math_exp},
    {"java/lang/Math", "log", NULL, Math_log},
    {"java/lang/Math", "log10", NULL, Math_log10},
    {"java/lang/Math", "sqrt", NULL, Math_sqrt},
    {"java/lang/Math", "cbrt", NULL, Math_cbrt},
    {"java/lang/Math", "floor", NULL, Math_floor},
    {"java/lang/Math", "ceil", NULL, Math_ceil},
    {"java/lang/Math", "rint", NULL, Math_rint},
    {"java/lang/Math", "sinh", NULL, Math_sinh},
    {"java/lang/Math", "cosh", NULL, Math_cosh},
    {"java/lang/Math", "tanh", NULL, Math_tanh},
    {"java/lang/Math", "expm1", NULL, Math_expm1},
    {"java/lang/Math", "log1p", NULL, Math_log1p},
    {"java/lang/Math", "atan2", NULL, Math_atan2},
    {"java/lang/Math", "pow", NULL, Math_pow},
    {"java/lang/Math", "hypot", NULL, Math_hypot},
    {"java/lang/Math", "IEEEremainder", NULL, Math_IEEEremainder},
    {"java/lang/reflect/Array", "newInstance0", NULL, Array_newInstance0},
    {"java/lang/reflect/Array", "getLength", NULL, Array_getLength},
    {"picocalc/internal/Boot", "invokeMain", NULL, Boot_invokeMain},
    {NULL, NULL, NULL, NULL}
};
