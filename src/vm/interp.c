/*
 * The bytecode interpreter (direct threaded via computed goto).
 */
#include "vm.h"
#include "../platform/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>

#define RUN_SLICE_END  0
#define RUN_NESTED_DONE 1
#define RUN_NESTED_EXC  2

/* ------------------------------------------------------------------ */
/* exceptions                                                          */
/* ------------------------------------------------------------------ */

static int creating_exception;

Object *exception_new(Thread *t, const char *cname, const char *msg) {
    if (creating_exception > 2) return vm.oom_error;
    creating_exception++;
    Object *e = NULL;
    Class *c = class_load_c(NULL, cname);
    if (!c) c = vm.c_Throwable;
    if (c) {
        e = gc_alloc_object(c);
        if (e) {
            if (msg) {
                Object *s = str_new_c(NULL, msg);
                *(Object **)((uint8_t *)e + vm.off_Throwable_message) = s;
            }
            fill_backtrace(t, e, 0);
        } else e = vm.oom_error;
    }
    creating_exception--;
    return e;
}

void throw_new(Thread *t, const char *cname, const char *msg) {
    t->exception = exception_new(t, cname, msg);
}

void throw_newf(Thread *t, const char *cname, const char *fmt, ...) {
    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    throw_new(t, cname, buf);
}

void throw_npe(Thread *t) { throw_new(t, "java/lang/NullPointerException", NULL); }

void fill_backtrace(Thread *t, Object *thr, int skip) {
    if (!t) return;
    Frame *f = t->frame;
    /* skip exception construction frames */
    while (f && class_is_subclass(f->m->cls, vm.c_Throwable) && !(f->m->access & ACC_STATIC)) f = f->prev;
    while (f && skip-- > 0) f = f->prev;
    int n = 0;
    for (Frame *k = f; k; k = k->prev) n++;
    if (n > 256) n = 256;
    Object *bt = gc_alloc_array(vm.c_longArray, n * 2);
    if (!bt) return;
    jlong *d = ARRAY_DATA(bt);
    int i = 0;
    for (Frame *k = f; k && i < n; k = k->prev, i++) {
        d[i * 2] = (jlong)(uintptr_t)k->m;
        d[i * 2 + 1] = k->m->code ? (jlong)(k->pc - k->m->code) : -1;
    }
    *(Object **)((uint8_t *)thr + vm.off_Throwable_backtrace) = bt;
}

void print_exception_fallback(Thread *t, Object *e) {
    char buf[200];
    (void)t;
    vm_printf("Exception: %.*s", e->cls->name->len, e->cls->name->str);
    Object *msg = *(Object **)((uint8_t *)e + vm.off_Throwable_message);
    if (msg) vm_printf(": %s", str_to_cstr(msg, buf, sizeof buf));
    vm_printf("\n");
    Object *bt = *(Object **)((uint8_t *)e + vm.off_Throwable_backtrace);
    if (bt) {
        jlong *d = ARRAY_DATA(bt);
        int n = ARR_LEN(bt) / 2;
        for (int i = 0; i < n && i < 12; i++) {
            Method *m = (Method *)(uintptr_t)d[i * 2];
            vm_printf("  at %.*s.%.*s(line %d)\n", m->cls->name->len, m->cls->name->str,
                      m->name->len, m->name->str, method_line_number(m, (uint32_t)d[i * 2 + 1]));
        }
    }
    Object *cause = *(Object **)((uint8_t *)e + vm.off_Throwable_cause);
    if (cause && cause != e) {
        vm_printf("Caused by: ");
        print_exception_fallback(t, cause);
    }
}

/* ------------------------------------------------------------------ */
/* frames                                                              */
/* ------------------------------------------------------------------ */

Frame *push_frame(Thread *t, Method *m, Slot *args) {
    Slot *locals = args;
    Frame *nf = (Frame *)(locals + m->max_locals);
    Slot *stack = (Slot *)(nf + 1);
    if (stack + m->max_stack + 16 > t->stack_end) return NULL;
    if (m->max_locals > m->arg_slots)
        memset(locals + m->arg_slots, 0, (m->max_locals - m->arg_slots) * sizeof(Slot));
    nf->prev = t->frame;
    nf->m = m;
    nf->pc = m->code;
    nf->locals = locals;
    nf->stack = nf->sp = stack;
    nf->clinit = NULL;
    nf->lock = NULL;
    nf->ret_obj = NULL;
    nf->flags = 0;
    nf->conv = 0;
    t->frame = nf;
    return nf;
}

static Slot *frame_top(Thread *t) {
    return t->frame ? t->frame->sp : t->stack_base;
}

int ensure_initialized(Thread *t, Class *c) {
    if (LIKELY(c->state == CS_INITIALIZED)) return 0;
    if (c->state == CS_ERROR) {
        throw_newf(t, "java/lang/NoClassDefFoundError", "Could not initialize class %.*s", c->name->len, c->name->str);
        return NAT_EXC;
    }
    if (c->state == CS_INITIALIZING) {
        if (c->init_thread == t) return 0;
        t->state = TS_SLEEPING;
        t->wake_time = vm_time_us() + 1000;
        return NAT_BLOCK;
    }
    if (c->super && c->super->state != CS_INITIALIZED) {
        int r = ensure_initialized(t, c->super);
        if (r) return r;
    }
    c->state = CS_INITIALIZING;
    c->init_thread = t;
    /* ConstantValue attributes */
    for (int i = 0; i < c->n_fields; i++) {
        Field *f = &c->fields[i];
        if (!(f->access & ACC_STATIC) || !f->const_idx) continue;
        const u1 *p = c->data + c->cp_off[f->const_idx];
        uint8_t *dst = c->statics + f->offset;
        switch (p[0]) {
        case CONST_Integer: {
            jint v = (jint)rd_u4(p + 1);
            switch (f->type) {
            case 'B': case 'Z': *(int8_t *)dst = (int8_t)v; break;
            case 'C': case 'S': *(int16_t *)dst = (int16_t)v; break;
            default: *(jint *)dst = v;
            }
            break;
        }
        case CONST_Float: *(u4 *)dst = rd_u4(p + 1); break;
        case CONST_Long: case CONST_Double: {
            uint64_t v = ((uint64_t)rd_u4(p + 1) << 32) | rd_u4(p + 5);
            memcpy(dst, &v, 8);
            break;
        }
        case CONST_String: {
            Object *s = resolve_string(t, c, f->const_idx);
            if (!s) return NAT_EXC;
            *(Object **)dst = s;
            break;
        }
        }
    }
    Method *clinit = NULL;
    for (int i = 0; i < c->n_methods; i++)
        if (c->methods[i].flags & MF_CLINIT) { clinit = &c->methods[i]; break; }
    if (!clinit || !clinit->code) {
        c->state = CS_INITIALIZED;
        c->init_thread = NULL;
        return 0;
    }
    Frame *nf = push_frame(t, clinit, frame_top(t));
    if (!nf) {
        c->state = CS_ERROR;
        throw_new(t, "java/lang/StackOverflowError", NULL);
        return NAT_EXC;
    }
    nf->clinit = c;
    nf->flags = FF_REEXEC;
    return NAT_PUSHED;
}

/* Call a method from a native. Java methods are pushed as a new frame
 * whose locals start at 'args' (normally the native's own argument
 * area) and NAT_PUSHED is returned. */
int invoke_method(Thread *t, Method *m, Slot *args, Slot *ret) {
    if (m->native) return m->native(t, m, args, ret);
    if (m->access & ACC_ABSTRACT) {
        throw_newf(t, "java/lang/AbstractMethodError", "%.*s", m->name->len, m->name->str);
        return NAT_EXC;
    }
    if (m->access & ACC_STATIC) {
        int r = ensure_initialized(t, m->cls);
        if (r == NAT_PUSHED) return NAT_PUSHED;  /* caller re-executes */
        if (r) return r;
    }
    Object *lock = NULL;
    if (m->access & ACC_SYNCHRONIZED) {
        lock = (m->access & ACC_STATIC) ? class_mirror(m->cls) : args[0].ref;
        if (!monitor_enter(t, lock)) {
            t->state = TS_BLOCKED;
            t->wait_obj = lock;
            return NAT_BLOCK;
        }
    }
    Frame *nf = push_frame(t, m, args);
    if (!nf) {
        if (lock) monitor_exit(t, lock);
        throw_new(t, "java/lang/StackOverflowError", NULL);
        return NAT_EXC;
    }
    nf->lock = lock;
    return NAT_PUSHED;
}

/* ------------------------------------------------------------------ */
/* conversions                                                         */
/* ------------------------------------------------------------------ */

static jint d2i(jdouble d) {
    if (isnan(d)) return 0;
    if (d >= 2147483647.0) return INT32_MAX;
    if (d <= -2147483648.0) return INT32_MIN;
    return (jint)d;
}
static jlong d2l(jdouble d) {
    if (isnan(d)) return 0;
    if (d >= 9223372036854775807.0) return INT64_MAX;
    if (d <= -9223372036854775808.0) return INT64_MIN;
    return (jlong)d;
}

static inline jint idiv(jint a, jint b) { return (a == INT32_MIN && b == -1) ? a : a / b; }
static inline jint irem(jint a, jint b) { return (b == -1) ? 0 : a % b; }
static inline jlong ldiv_(jlong a, jlong b) { return (a == INT64_MIN && b == -1) ? a : a / b; }
static inline jlong lrem_(jlong a, jlong b) { return (b == -1) ? 0 : a % b; }


/* push a native return value of descriptor type rt */
static inline Slot *push_ret(Slot *sp, int rt, Slot *ret) {
    switch (rt) {
    case 'V': return sp;
    case 'J': case 'D': sp[0] = ret[0]; sp[1] = ret[1]; return sp + 2;
    case 'Z': sp->i = ret->i & 1; return sp + 1;
    case 'B': sp->i = (jbyte)ret->i; return sp + 1;
    case 'C': sp->i = (jchar)ret->i; return sp + 1;
    case 'S': sp->i = (jshort)ret->i; return sp + 1;
    default: *sp = *ret; return sp + 1;
    }
}

/* Convert a return value for lambda adaptation (box/unbox/widen). */
static bool convert_value(Thread *t, int from, int to, Slot *v) {
    if (from == to) return true;
    bool from_ref = (from == 'L' || from == '['), to_ref = (to == 'L' || to == '[');
    if (from_ref && to_ref) return true;
    if (to == 'V') return true;
    if (!from_ref && to_ref) {
        int tc;
        switch (from) {
        case 'Z': tc = T_BOOLEAN; break; case 'B': tc = T_BYTE; break; case 'C': tc = T_CHAR; break;
        case 'S': tc = T_SHORT; break; case 'I': tc = T_INT; break; case 'J': tc = T_LONG; break;
        case 'F': tc = T_FLOAT; break; case 'D': tc = T_DOUBLE; break; default: return true;
        }
        Object *b = box_value(t, tc, v);
        if (!b) return false;
        v[0].ref = b;
        return true;
    }
    if (from_ref && !to_ref) {
        Object *o = v[0].ref;
        if (!o) { throw_npe(t); return false; }
        /* unbox to the box's own type, then widen */
        int bt;
        Class *bc = o->cls;
        if (bc == vm.c_Integer) bt = 'I'; else if (bc == vm.c_Long) bt = 'J';
        else if (bc == vm.c_Double) bt = 'D'; else if (bc == vm.c_Float) bt = 'F';
        else if (bc == vm.c_Short) bt = 'S'; else if (bc == vm.c_Byte) bt = 'B';
        else if (bc == vm.c_Character) bt = 'C'; else if (bc == vm.c_Boolean) bt = 'Z';
        else { throw_new(t, "java/lang/ClassCastException", "cannot unbox"); return false; }
        int tc = bt == 'I' ? T_INT : bt == 'J' ? T_LONG : bt == 'D' ? T_DOUBLE : bt == 'F' ? T_FLOAT :
                 bt == 'S' ? T_SHORT : bt == 'B' ? T_BYTE : bt == 'C' ? T_CHAR : T_BOOLEAN;
        unbox_value(t, o, tc, v);
        from = bt;
    }
    /* primitive widening */
    if (from == to) return true;
    jlong l; jdouble d;
    switch (from) {
    case 'J': l = slot_get_long(v); d = (jdouble)l; break;
    case 'F': d = v->f; l = (jlong)d; break;
    case 'D': d = slot_get_double(v); l = (jlong)d; break;
    default: l = v->i; d = (jdouble)l; break;
    }
    switch (to) {
    case 'J': slot_set_long(v, l); break;
    case 'F': v->f = (from == 'J' || from == 'D') ? (jfloat)d : (jfloat)l; if (from == 'F') v->f = (jfloat)d; break;
    case 'D': slot_set_double(v, d); break;
    default: v->i = (jint)l; break;
    }
    return true;
}

bool lambda_convert(Thread *t, int from, int to, Slot *v) { return convert_value(t, from, to, v); }

/* ------------------------------------------------------------------ */
/* interface dispatch cache                                            */
/* ------------------------------------------------------------------ */

#define ICACHE_SIZE 256
static struct { Class *cls; Method *rm; Method *target; } icache[ICACHE_SIZE];

static Method *lookup_iface_cached(Class *rc, Method *rm) {
    unsigned h = (unsigned)(((uintptr_t)rc >> 3) ^ ((uintptr_t)rm >> 4)) & (ICACHE_SIZE - 1);
    if (icache[h].cls == rc && icache[h].rm == rm) return icache[h].target;
    Method *m = class_lookup_interface(rc, rm->name, rm->desc);
    icache[h].cls = rc;
    icache[h].rm = rm;
    icache[h].target = m;
    return m;
}

void interp_reset_caches(void) { memset(icache, 0, sizeof icache); }

/* ------------------------------------------------------------------ */
/* multianewarray                                                      */
/* ------------------------------------------------------------------ */

static Object *multi_array(Thread *t, Class *c, jint *dims, int ndims) {
    if (dims[0] < 0) { throw_new(t, "java/lang/NegativeArraySizeException", NULL); return NULL; }
    Object *a = gc_alloc_array(c, dims[0]);
    if (!a) { t->exception = vm.oom_error; return NULL; }
    if (ndims > 1) {
        Object **e = ARRAY_DATA(a);
        for (jint i = 0; i < dims[0]; i++) {
            Object *sub = multi_array(t, c->component, dims + 1, ndims - 1);
            if (!sub) return NULL;
            e[i] = sub;
        }
    }
    return a;
}

/* ------------------------------------------------------------------ */
/* main interpreter loop                                               */
/* ------------------------------------------------------------------ */

HOT static int run_thread(Thread *t, int budget) {
    Frame *f;
    Method *m;
    const u1 *pc;
    Slot *sp, *lv;
    Class *cls;
    u2 ldc_idx;

#define LOAD() do { f = t->frame; m = f->m; pc = f->pc; sp = f->sp; lv = f->locals; cls = m->cls; } while (0)
#define SAVE() do { f->pc = pc; f->sp = sp; } while (0)
#define PUSHI(v) ((sp++)->i = (v))
#define PUSHF(v) ((sp++)->f = (v))
#define PUSHA(v) ((sp++)->ref = (v))
#define PUSHL(v) do { slot_set_long(sp, (v)); sp += 2; } while (0)
#define PUSHD(v) do { slot_set_double(sp, (v)); sp += 2; } while (0)
#define POPI() ((--sp)->i)
#define POPF() ((--sp)->f)
#define POPA() ((Object *)(--sp)->ref)
#define POPL() (sp -= 2, slot_get_long(sp))
#define POPD() (sp -= 2, slot_get_double(sp))
#define THROW(cn, msg) do { SAVE(); throw_new(t, cn, msg); goto exception; } while (0)
#define NPE() THROW("java/lang/NullPointerException", NULL)
#define CHECK_EXC() do { if (t->exception) goto exception; } while (0)

    static const void *const labels[256] = {
#include "opcodes.inc"
    };
#define DISPATCH() goto *labels[*pc]
#define NEXT(n) do { pc += (n); DISPATCH(); } while (0)
#define BRANCH(off) do { int _o = (off); pc += _o; if (_o <= 0 && --budget <= 0) { SAVE(); return RUN_SLICE_END; } DISPATCH(); } while (0)

    LOAD();
    if (t->exception) goto exception;
    DISPATCH();

op_nop: NEXT(1);
op_aconst_null: PUSHA(NULL); NEXT(1);
op_iconst_m1: PUSHI(-1); NEXT(1);
op_iconst_0: PUSHI(0); NEXT(1);
op_iconst_1: PUSHI(1); NEXT(1);
op_iconst_2: PUSHI(2); NEXT(1);
op_iconst_3: PUSHI(3); NEXT(1);
op_iconst_4: PUSHI(4); NEXT(1);
op_iconst_5: PUSHI(5); NEXT(1);
op_lconst_0: PUSHL(0); NEXT(1);
op_lconst_1: PUSHL(1); NEXT(1);
op_fconst_0: PUSHF(0.0f); NEXT(1);
op_fconst_1: PUSHF(1.0f); NEXT(1);
op_fconst_2: PUSHF(2.0f); NEXT(1);
op_dconst_0: PUSHD(0.0); NEXT(1);
op_dconst_1: PUSHD(1.0); NEXT(1);
op_bipush: PUSHI((jbyte)pc[1]); NEXT(2);
op_sipush: PUSHI((jshort)rd_u2(pc + 1)); NEXT(3);
op_ldc: ldc_idx = pc[1]; goto do_ldc_idx;
op_ldc_w: ldc_idx = rd_u2(pc + 1);
do_ldc_idx: {
        u2 idx = ldc_idx;
        const u1 *cp = cls->data + cls->cp_off[idx];
        switch (cp[0]) {
        case CONST_Integer: case CONST_Float: (sp++)->i = (jint)rd_u4(cp + 1); break;
        case CONST_String: {
            SAVE();
            Object *s = resolve_string(t, cls, idx);
            if (!s) goto exception;
            PUSHA(s);
            break;
        }
        case CONST_Class: {
            SAVE();
            Class *k = resolve_class(t, cls, idx);
            if (!k) goto exception;
            Object *mir = class_mirror(k);
            if (!mir) { t->exception = vm.oom_error; goto exception; }
            PUSHA(mir);
            break;
        }
        default:
            THROW("java/lang/UnsupportedOperationException", "ldc of MethodHandle/MethodType/Dynamic");
        }
        NEXT(*pc == 0x12 ? 2 : 3);
    }
op_ldc2_w: {
        const u1 *cp = cls->data + cls->cp_off[rd_u2(pc + 1)];
        uint64_t v = ((uint64_t)rd_u4(cp + 1) << 32) | rd_u4(cp + 5);
        memcpy(sp, &v, 8);
        sp += 2;
        NEXT(3);
    }
op_iload: op_fload: op_aload: *sp++ = lv[pc[1]]; NEXT(2);
op_lload: op_dload: memcpy(sp, &lv[pc[1]], 8); sp += 2; NEXT(2);
op_iload_0: op_fload_0: op_aload_0: *sp++ = lv[0]; NEXT(1);
op_iload_1: op_fload_1: op_aload_1: *sp++ = lv[1]; NEXT(1);
op_iload_2: op_fload_2: op_aload_2: *sp++ = lv[2]; NEXT(1);
op_iload_3: op_fload_3: op_aload_3: *sp++ = lv[3]; NEXT(1);
op_lload_0: op_dload_0: memcpy(sp, &lv[0], 8); sp += 2; NEXT(1);
op_lload_1: op_dload_1: memcpy(sp, &lv[1], 8); sp += 2; NEXT(1);
op_lload_2: op_dload_2: memcpy(sp, &lv[2], 8); sp += 2; NEXT(1);
op_lload_3: op_dload_3: memcpy(sp, &lv[3], 8); sp += 2; NEXT(1);

#define ARR_CHECK(arr, idx) \
    if (UNLIKELY(!(arr))) NPE(); \
    if (UNLIKELY((uint32_t)(idx) >= (uint32_t)ARR_LEN(arr))) { \
        SAVE(); throw_newf(t, "java/lang/ArrayIndexOutOfBoundsException", "Index %d out of bounds for length %d", (int)(idx), (int)ARR_LEN(arr)); goto exception; }

op_iaload: op_faload: { jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i); PUSHI(((jint *)ARRAY_DATA(a))[i]); NEXT(1); }
op_laload: op_daload: { jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i); memcpy(sp, (jlong *)ARRAY_DATA(a) + i, 8); sp += 2; NEXT(1); }
op_aaload: { jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i); PUSHA(((Object **)ARRAY_DATA(a))[i]); NEXT(1); }
op_baload: { jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i);
        if (a->cls->elem_type == T_BOOLEAN) PUSHI(((uint8_t *)ARRAY_DATA(a))[i]);
        else PUSHI(((jbyte *)ARRAY_DATA(a))[i]);
        NEXT(1); }
op_caload: { jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i); PUSHI(((jchar *)ARRAY_DATA(a))[i]); NEXT(1); }
op_saload: { jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i); PUSHI(((jshort *)ARRAY_DATA(a))[i]); NEXT(1); }

op_istore: op_fstore: op_astore: lv[pc[1]] = *--sp; NEXT(2);
op_lstore: op_dstore: sp -= 2; memcpy(&lv[pc[1]], sp, 8); NEXT(2);
op_istore_0: op_fstore_0: op_astore_0: lv[0] = *--sp; NEXT(1);
op_istore_1: op_fstore_1: op_astore_1: lv[1] = *--sp; NEXT(1);
op_istore_2: op_fstore_2: op_astore_2: lv[2] = *--sp; NEXT(1);
op_istore_3: op_fstore_3: op_astore_3: lv[3] = *--sp; NEXT(1);
op_lstore_0: op_dstore_0: sp -= 2; memcpy(&lv[0], sp, 8); NEXT(1);
op_lstore_1: op_dstore_1: sp -= 2; memcpy(&lv[1], sp, 8); NEXT(1);
op_lstore_2: op_dstore_2: sp -= 2; memcpy(&lv[2], sp, 8); NEXT(1);
op_lstore_3: op_dstore_3: sp -= 2; memcpy(&lv[3], sp, 8); NEXT(1);

op_iastore: op_fastore: { jint v = POPI(); jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i); ((jint *)ARRAY_DATA(a))[i] = v; NEXT(1); }
op_lastore: op_dastore: { sp -= 2; Slot *v = sp; jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i); memcpy((jlong *)ARRAY_DATA(a) + i, v, 8); NEXT(1); }
op_aastore: {
        Object *v = POPA(); jint i = POPI(); Object *a = POPA();
        ARR_CHECK(a, i);
        if (v && !class_is_subclass(v->cls, a->cls->component)) {
            sp += 3; SAVE(); sp -= 3;
            throw_newf(t, "java/lang/ArrayStoreException", "%.*s", v->cls->name->len, v->cls->name->str);
            goto exception;
        }
        ((Object **)ARRAY_DATA(a))[i] = v;
        NEXT(1);
    }
op_bastore: { jint v = POPI(); jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i);
        if (a->cls->elem_type == T_BOOLEAN) v &= 1;
        ((jbyte *)ARRAY_DATA(a))[i] = (jbyte)v; NEXT(1); }
op_castore: { jint v = POPI(); jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i); ((jchar *)ARRAY_DATA(a))[i] = (jchar)v; NEXT(1); }
op_sastore: { jint v = POPI(); jint i = POPI(); Object *a = POPA(); ARR_CHECK(a, i); ((jshort *)ARRAY_DATA(a))[i] = (jshort)v; NEXT(1); }

op_pop: sp--; NEXT(1);
op_pop2: sp -= 2; NEXT(1);
op_dup: sp[0] = sp[-1]; sp++; NEXT(1);
op_dup_x1: { Slot a = sp[-1], b = sp[-2]; sp[-2] = a; sp[-1] = b; sp[0] = a; sp++; NEXT(1); }
op_dup_x2: { Slot a = sp[-1], b = sp[-2], c = sp[-3]; sp[-3] = a; sp[-2] = c; sp[-1] = b; sp[0] = a; sp++; NEXT(1); }
op_dup2: sp[0] = sp[-2]; sp[1] = sp[-1]; sp += 2; NEXT(1);
op_dup2_x1: { Slot a = sp[-1], b = sp[-2], c = sp[-3];
        sp[-3] = b; sp[-2] = a; sp[-1] = c; sp[0] = b; sp[1] = a; sp += 2; NEXT(1); }
op_dup2_x2: { Slot a = sp[-1], b = sp[-2], c = sp[-3], d = sp[-4];
        sp[-4] = b; sp[-3] = a; sp[-2] = d; sp[-1] = c; sp[0] = b; sp[1] = a; sp += 2; NEXT(1); }
op_swap: { Slot a = sp[-1]; sp[-1] = sp[-2]; sp[-2] = a; NEXT(1); }

op_iadd: sp--; sp[-1].i = (jint)((uint32_t)sp[-1].i + (uint32_t)sp[0].i); NEXT(1);
op_ladd: { jlong b = POPL(); jlong a = POPL(); PUSHL((jlong)((uint64_t)a + (uint64_t)b)); NEXT(1); }
op_fadd: sp--; sp[-1].f += sp[0].f; NEXT(1);
op_dadd: { jdouble b = POPD(); jdouble a = POPD(); PUSHD(a + b); NEXT(1); }
op_isub: sp--; sp[-1].i = (jint)((uint32_t)sp[-1].i - (uint32_t)sp[0].i); NEXT(1);
op_lsub: { jlong b = POPL(); jlong a = POPL(); PUSHL((jlong)((uint64_t)a - (uint64_t)b)); NEXT(1); }
op_fsub: sp--; sp[-1].f -= sp[0].f; NEXT(1);
op_dsub: { jdouble b = POPD(); jdouble a = POPD(); PUSHD(a - b); NEXT(1); }
op_imul: sp--; sp[-1].i = (jint)((uint32_t)sp[-1].i * (uint32_t)sp[0].i); NEXT(1);
op_lmul: { jlong b = POPL(); jlong a = POPL(); PUSHL((jlong)((uint64_t)a * (uint64_t)b)); NEXT(1); }
op_fmul: sp--; sp[-1].f *= sp[0].f; NEXT(1);
op_dmul: { jdouble b = POPD(); jdouble a = POPD(); PUSHD(a * b); NEXT(1); }
op_idiv: { jint b = sp[-1].i; if (!b) THROW("java/lang/ArithmeticException", "/ by zero"); sp--; sp[-1].i = idiv(sp[-1].i, b); NEXT(1); }
op_ldiv: { jlong b = slot_get_long(sp - 2); if (!b) THROW("java/lang/ArithmeticException", "/ by zero"); sp -= 2; jlong a = POPL(); PUSHL(ldiv_(a, b)); NEXT(1); }
op_fdiv: sp--; sp[-1].f /= sp[0].f; NEXT(1);
op_ddiv: { jdouble b = POPD(); jdouble a = POPD(); PUSHD(a / b); NEXT(1); }
op_irem: { jint b = sp[-1].i; if (!b) THROW("java/lang/ArithmeticException", "/ by zero"); sp--; sp[-1].i = irem(sp[-1].i, b); NEXT(1); }
op_lrem: { jlong b = slot_get_long(sp - 2); if (!b) THROW("java/lang/ArithmeticException", "/ by zero"); sp -= 2; jlong a = POPL(); PUSHL(lrem_(a, b)); NEXT(1); }
op_frem: sp--; sp[-1].f = fmodf(sp[-1].f, sp[0].f); NEXT(1);
op_drem: { jdouble b = POPD(); jdouble a = POPD(); PUSHD(fmod(a, b)); NEXT(1); }
op_ineg: sp[-1].i = (jint)(0u - (uint32_t)sp[-1].i); NEXT(1);
op_lneg: { jlong a = POPL(); PUSHL((jlong)(0ull - (uint64_t)a)); NEXT(1); }
op_fneg: sp[-1].f = -sp[-1].f; NEXT(1);
op_dneg: { jdouble a = POPD(); PUSHD(-a); NEXT(1); }
op_ishl: sp--; sp[-1].i = (jint)((uint32_t)sp[-1].i << (sp[0].i & 31)); NEXT(1);
op_lshl: { jint s = POPI(); jlong a = POPL(); PUSHL((jlong)((uint64_t)a << (s & 63))); NEXT(1); }
op_ishr: sp--; sp[-1].i = sp[-1].i >> (sp[0].i & 31); NEXT(1);
op_lshr: { jint s = POPI(); jlong a = POPL(); PUSHL(a >> (s & 63)); NEXT(1); }
op_iushr: sp--; sp[-1].i = (jint)((uint32_t)sp[-1].i >> (sp[0].i & 31)); NEXT(1);
op_lushr: { jint s = POPI(); jlong a = POPL(); PUSHL((jlong)((uint64_t)a >> (s & 63))); NEXT(1); }
op_iand: sp--; sp[-1].i &= sp[0].i; NEXT(1);
op_land: { jlong b = POPL(); jlong a = POPL(); PUSHL(a & b); NEXT(1); }
op_ior: sp--; sp[-1].i |= sp[0].i; NEXT(1);
op_lor: { jlong b = POPL(); jlong a = POPL(); PUSHL(a | b); NEXT(1); }
op_ixor: sp--; sp[-1].i ^= sp[0].i; NEXT(1);
op_lxor: { jlong b = POPL(); jlong a = POPL(); PUSHL(a ^ b); NEXT(1); }
op_iinc: lv[pc[1]].i += (jbyte)pc[2]; NEXT(3);

op_i2l: { jint a = POPI(); PUSHL(a); NEXT(1); }
op_i2f: sp[-1].f = (jfloat)sp[-1].i; NEXT(1);
op_i2d: { jint a = POPI(); PUSHD(a); NEXT(1); }
op_l2i: { jlong a = POPL(); PUSHI((jint)a); NEXT(1); }
op_l2f: { jlong a = POPL(); PUSHF((jfloat)a); NEXT(1); }
op_l2d: { jlong a = POPL(); PUSHD((jdouble)a); NEXT(1); }
op_f2i: sp[-1].i = d2i(sp[-1].f); NEXT(1);
op_f2l: { jfloat a = POPF(); PUSHL(d2l(a)); NEXT(1); }
op_f2d: { jfloat a = POPF(); PUSHD(a); NEXT(1); }
op_d2i: { jdouble a = POPD(); PUSHI(d2i(a)); NEXT(1); }
op_d2l: { jdouble a = POPD(); PUSHL(d2l(a)); NEXT(1); }
op_d2f: { jdouble a = POPD(); PUSHF((jfloat)a); NEXT(1); }
op_i2b: sp[-1].i = (jbyte)sp[-1].i; NEXT(1);
op_i2c: sp[-1].i = (jchar)sp[-1].i; NEXT(1);
op_i2s: sp[-1].i = (jshort)sp[-1].i; NEXT(1);

op_lcmp: { jlong b = POPL(); jlong a = POPL(); PUSHI(a < b ? -1 : a > b ? 1 : 0); NEXT(1); }
op_fcmpl: { jfloat b = POPF(); jfloat a = POPF(); PUSHI(a > b ? 1 : a == b ? 0 : -1); NEXT(1); }
op_fcmpg: { jfloat b = POPF(); jfloat a = POPF(); PUSHI(a < b ? -1 : a == b ? 0 : 1); NEXT(1); }
op_dcmpl: { jdouble b = POPD(); jdouble a = POPD(); PUSHI(a > b ? 1 : a == b ? 0 : -1); NEXT(1); }
op_dcmpg: { jdouble b = POPD(); jdouble a = POPD(); PUSHI(a < b ? -1 : a == b ? 0 : 1); NEXT(1); }

#define IF1(cond) { jint v = POPI(); if (cond) BRANCH((jshort)rd_u2(pc + 1)); NEXT(3); }
#define IF2(cond) { jint b = POPI(); jint a = POPI(); if (cond) BRANCH((jshort)rd_u2(pc + 1)); NEXT(3); }
op_ifeq: IF1(v == 0)
op_ifne: IF1(v != 0)
op_iflt: IF1(v < 0)
op_ifge: IF1(v >= 0)
op_ifgt: IF1(v > 0)
op_ifle: IF1(v <= 0)
op_if_icmpeq: IF2(a == b)
op_if_icmpne: IF2(a != b)
op_if_icmplt: IF2(a < b)
op_if_icmpge: IF2(a >= b)
op_if_icmpgt: IF2(a > b)
op_if_icmple: IF2(a <= b)
op_if_acmpeq: { void *b = (--sp)->ref; void *a = (--sp)->ref; if (a == b) BRANCH((jshort)rd_u2(pc + 1)); NEXT(3); }
op_if_acmpne: { void *b = (--sp)->ref; void *a = (--sp)->ref; if (a != b) BRANCH((jshort)rd_u2(pc + 1)); NEXT(3); }
op_ifnull: { void *a = (--sp)->ref; if (!a) BRANCH((jshort)rd_u2(pc + 1)); NEXT(3); }
op_ifnonnull: { void *a = (--sp)->ref; if (a) BRANCH((jshort)rd_u2(pc + 1)); NEXT(3); }
op_goto: BRANCH((jshort)rd_u2(pc + 1));
op_goto_w: BRANCH((jint)rd_u4(pc + 1));
op_jsr: PUSHI((jint)(pc + 3 - m->code)); BRANCH((jshort)rd_u2(pc + 1));
op_jsr_w: PUSHI((jint)(pc + 5 - m->code)); BRANCH((jint)rd_u4(pc + 1));
op_ret: pc = m->code + lv[pc[1]].i; DISPATCH();

op_tableswitch: {
        const u1 *base = pc;
        const u1 *p = m->code + (((pc - m->code) + 4) & ~3);
        jint def = (jint)rd_u4(p), lo = (jint)rd_u4(p + 4), hi = (jint)rd_u4(p + 8);
        jint v = POPI();
        jint off = (v < lo || v > hi) ? def : (jint)rd_u4(p + 12 + 4 * (v - lo));
        pc = base;
        BRANCH(off);
    }
op_lookupswitch: {
        const u1 *base = pc;
        const u1 *p = m->code + (((pc - m->code) + 4) & ~3);
        jint def = (jint)rd_u4(p), n = (jint)rd_u4(p + 4);
        jint v = POPI();
        jint off = def;
        /* binary search (pairs are sorted) */
        jint lo = 0, hi = n - 1;
        while (lo <= hi) {
            jint mid = (lo + hi) >> 1;
            jint k = (jint)rd_u4(p + 8 + 8 * mid);
            if (k == v) { off = (jint)rd_u4(p + 12 + 8 * mid); break; }
            if (k < v) lo = mid + 1; else hi = mid - 1;
        }
        pc = base;
        BRANCH(off);
    }

    /* ---------------- returns ---------------- */
    {
        Slot rv[2];
        int rslots;
op_ireturn: op_freturn: op_areturn:
        rv[0] = sp[-1]; rslots = 1; goto do_return;
op_lreturn: op_dreturn:
        rv[0] = sp[-2]; rv[1] = sp[-1]; rslots = 2; goto do_return;
op_return:
        rslots = 0; goto do_return;
do_return: {
            Frame *done = f;
            if (done->lock) monitor_exit(t, done->lock);
            if (done->clinit) { done->clinit->state = CS_INITIALIZED; done->clinit->init_thread = NULL; }
            t->frame = done->prev;
            if (done->flags & FF_STOP) {
                t->nested_ret[0] = rv[0];
                t->nested_ret[1] = rv[1];
                if (rslots == 0) t->nested_ret[0].raw = 0;
                return RUN_NESTED_DONE;
            }
            if (!t->frame) {
                t->state = TS_TERMINATED;
                return RUN_SLICE_END;
            }
            LOAD();
            sp = done->locals;
            if (done->flags & FF_REEXEC) DISPATCH();
            if (done->flags & FF_RET_OBJ) {
                PUSHA(done->ret_obj);
            } else if (done->flags & FF_CONV) {
                int from = done->m->ret_type;
                SAVE();
                if (rslots == 0) rv[0].raw = 0;
                if (!convert_value(t, from, done->conv, rv)) goto exception;
                sp = push_ret(sp, done->conv, rv);
            } else if (!(done->flags & FF_DISCARD)) {
                if (rslots == 1) *sp++ = rv[0];
                else if (rslots == 2) { sp[0] = rv[0]; sp[1] = rv[1]; sp += 2; }
            }
            pc += (*pc == 0xb9 || *pc == 0xba) ? 5 : 3;
            if (--budget <= 0) { SAVE(); return RUN_SLICE_END; }
            DISPATCH();
        }
    }

    /* ---------------- fields ---------------- */
op_getstatic: {
        SAVE();
        Field *fd = resolve_field(t, cls, rd_u2(pc + 1), true);
        if (!fd) goto exception;
        if (UNLIKELY(fd->cls->state != CS_INITIALIZED)) {
            int r = ensure_initialized(t, fd->cls);
            if (r == NAT_PUSHED) { LOAD(); DISPATCH(); }
            if (r == NAT_BLOCK) return RUN_SLICE_END;
            if (r) goto exception;
        }
        uint8_t *a = fd->cls->statics + fd->offset;
        switch (fd->type) {
        case 'B': PUSHI(*(jbyte *)a); break;
        case 'Z': PUSHI(*(uint8_t *)a); break;
        case 'C': PUSHI(*(jchar *)a); break;
        case 'S': PUSHI(*(jshort *)a); break;
        case 'I': case 'F': PUSHI(*(jint *)a); break;
        case 'J': case 'D': memcpy(sp, a, 8); sp += 2; break;
        default: PUSHA(*(Object **)a);
        }
        NEXT(3);
    }
op_putstatic: {
        SAVE();
        Field *fd = resolve_field(t, cls, rd_u2(pc + 1), true);
        if (!fd) goto exception;
        if (UNLIKELY(fd->cls->state != CS_INITIALIZED)) {
            int r = ensure_initialized(t, fd->cls);
            if (r == NAT_PUSHED) { LOAD(); DISPATCH(); }
            if (r == NAT_BLOCK) return RUN_SLICE_END;
            if (r) goto exception;
        }
        uint8_t *a = fd->cls->statics + fd->offset;
        switch (fd->type) {
        case 'B': case 'Z': *(int8_t *)a = (int8_t)POPI(); break;
        case 'C': case 'S': *(int16_t *)a = (int16_t)POPI(); break;
        case 'I': case 'F': *(jint *)a = POPI(); break;
        case 'J': case 'D': sp -= 2; memcpy(a, sp, 8); break;
        default: *(Object **)a = POPA();
        }
        NEXT(3);
    }
op_getfield: {
        Field *fd = CP_CACHE(cls, rd_u2(pc + 1));
        if (UNLIKELY(!fd)) {
            SAVE();
            fd = resolve_field(t, cls, rd_u2(pc + 1), false);
            if (!fd) goto exception;
        }
        Object *o = POPA();
        if (UNLIKELY(!o)) { sp++; NPE(); }
        uint8_t *a = (uint8_t *)o + fd->offset;
        switch (fd->type) {
        case 'B': PUSHI(*(jbyte *)a); break;
        case 'Z': PUSHI(*(uint8_t *)a); break;
        case 'C': PUSHI(*(jchar *)a); break;
        case 'S': PUSHI(*(jshort *)a); break;
        case 'I': case 'F': PUSHI(*(jint *)a); break;
        case 'J': case 'D': memcpy(sp, a, 8); sp += 2; break;
        default: PUSHA(*(Object **)a);
        }
        NEXT(3);
    }
op_putfield: {
        Field *fd = CP_CACHE(cls, rd_u2(pc + 1));
        if (UNLIKELY(!fd)) {
            SAVE();
            fd = resolve_field(t, cls, rd_u2(pc + 1), false);
            if (!fd) goto exception;
        }
        int ns = (fd->type == 'J' || fd->type == 'D') ? 2 : 1;
        Object *o = sp[-ns - 1].ref;
        if (UNLIKELY(!o)) NPE();
        uint8_t *a = (uint8_t *)o + fd->offset;
        switch (fd->type) {
        case 'B': case 'Z': *(int8_t *)a = (int8_t)sp[-1].i; break;
        case 'C': case 'S': *(int16_t *)a = (int16_t)sp[-1].i; break;
        case 'I': case 'F': *(jint *)a = sp[-1].i; break;
        case 'J': case 'D': memcpy(a, sp - 2, 8); break;
        default: *(Object **)a = sp[-1].ref;
        }
        sp -= ns + 1;
        NEXT(3);
    }

    /* ---------------- invocation ---------------- */
    {
        Method *target;
        Slot *args;
op_invokevirtual: {
            Method *rm = CP_CACHE(cls, rd_u2(pc + 1));
            if (UNLIKELY(!rm)) {
                SAVE();
                rm = resolve_method(t, cls, rd_u2(pc + 1));
                if (!rm) goto exception;
            }
            args = sp - rm->arg_slots;
            Object *recv = args[0].ref;
            if (UNLIKELY(!recv)) NPE();
            if (rm->access & ACC_PRIVATE) target = rm;
            else if (rm->cls->access & ACC_INTERFACE) target = lookup_iface_cached(recv->cls, rm);
            else if (rm->vtable_index >= 0 && rm->vtable_index < recv->cls->vtable_len) target = recv->cls->vtable[rm->vtable_index];
            else target = rm;
            goto do_invoke;
        }
op_invokeinterface: {
            Method *rm = CP_CACHE(cls, rd_u2(pc + 1));
            if (UNLIKELY(!rm)) {
                SAVE();
                rm = resolve_method(t, cls, rd_u2(pc + 1));
                if (!rm) goto exception;
            }
            args = sp - rm->arg_slots;
            Object *recv = args[0].ref;
            if (UNLIKELY(!recv)) NPE();
            if (rm->access & ACC_PRIVATE) target = rm;
            else target = lookup_iface_cached(recv->cls, rm);
            if (UNLIKELY(!target)) THROW("java/lang/IncompatibleClassChangeError", "interface method not found");
            goto do_invoke;
        }
op_invokespecial: {
            Method *rm = CP_CACHE(cls, rd_u2(pc + 1));
            if (UNLIKELY(!rm)) {
                SAVE();
                rm = resolve_method(t, cls, rd_u2(pc + 1));
                if (!rm) goto exception;
            }
            args = sp - rm->arg_slots;
            if (UNLIKELY(!args[0].ref)) NPE();
            target = rm;
            if (!(rm->flags & MF_CONSTRUCTOR) && !(rm->access & ACC_PRIVATE) &&
                !(rm->cls->access & ACC_INTERFACE) && rm->cls != cls && cls->super &&
                class_is_subclass(cls, rm->cls)) {
                Method *k = class_lookup_virtual(cls->super, rm->name, rm->desc);
                if (k) target = k;
            }
            goto do_invoke;
        }
op_invokestatic: {
            Method *rm = CP_CACHE(cls, rd_u2(pc + 1));
            if (UNLIKELY(!rm)) {
                SAVE();
                rm = resolve_method(t, cls, rd_u2(pc + 1));
                if (!rm) goto exception;
            }
            if (UNLIKELY(rm->cls->state != CS_INITIALIZED)) {
                SAVE();
                int r = ensure_initialized(t, rm->cls);
                if (r == NAT_PUSHED) { LOAD(); DISPATCH(); }
                if (r == NAT_BLOCK) return RUN_SLICE_END;
                if (r) goto exception;
            }
            target = rm;
            args = sp - rm->arg_slots;
            goto do_invoke;
        }
op_invokedynamic: {
            SAVE();
            int r = indy_execute(t, cls, rd_u2(pc + 1), &sp, f);
            if (r == NAT_EXC) goto exception;
            if (r == NAT_PUSHED) { LOAD(); DISPATCH(); }
            NEXT(5);
        }
do_invoke:
        if (target->native) {
            Slot ret[2];
            ret[0].raw = 0; ret[1].raw = 0;
            SAVE();
            int r = target->native(t, target, args, ret);
            switch (r) {
            case NAT_OK:
                sp = push_ret(args, target->ret_type, ret);
                pc += (*pc == 0xb9) ? 5 : 3;
                if (UNLIKELY(--budget <= 0)) { SAVE(); return RUN_SLICE_END; }
                DISPATCH();
            case NAT_YIELD:
                sp = push_ret(args, target->ret_type, ret);
                pc += (*pc == 0xb9) ? 5 : 3;
                SAVE();
                return RUN_SLICE_END;
            case NAT_EXC:
                goto exception;
            case NAT_PUSHED:
                LOAD();
                DISPATCH();
            case NAT_BLOCK:
            default:
                if (t->exception) goto exception;
                return RUN_SLICE_END;
            }
        }
        if (UNLIKELY(target->access & ACC_ABSTRACT)) {
            SAVE();
            throw_newf(t, "java/lang/AbstractMethodError", "%.*s.%.*s", target->cls->name->len,
                       target->cls->name->str, target->name->len, target->name->str);
            goto exception;
        }
        {
            Object *lock = NULL;
            if (UNLIKELY(target->access & ACC_SYNCHRONIZED)) {
                lock = (target->access & ACC_STATIC) ? class_mirror(target->cls) : args[0].ref;
                if (!monitor_enter(t, lock)) {
                    SAVE();
                    t->state = TS_BLOCKED;
                    t->wait_obj = lock;
                    return RUN_SLICE_END;
                }
            }
            SAVE();
            Frame *nf = push_frame(t, target, args);
            if (UNLIKELY(!nf)) {
                if (lock) monitor_exit(t, lock);
                throw_new(t, "java/lang/StackOverflowError", NULL);
                goto exception;
            }
            nf->lock = lock;
            LOAD();
            if (UNLIKELY(--budget <= 0)) { SAVE(); return RUN_SLICE_END; }
            DISPATCH();
        }
    }

    /* ---------------- objects ---------------- */
op_new: {
        SAVE();
        Class *k = resolve_class(t, cls, rd_u2(pc + 1));
        if (!k) goto exception;
        if (UNLIKELY(k->state != CS_INITIALIZED)) {
            int r = ensure_initialized(t, k);
            if (r == NAT_PUSHED) { LOAD(); DISPATCH(); }
            if (r == NAT_BLOCK) return RUN_SLICE_END;
            if (r) goto exception;
        }
        if (UNLIKELY(k->access & (ACC_INTERFACE | ACC_ABSTRACT))) THROW("java/lang/InstantiationError", NULL);
        Object *o = gc_alloc_object(k);
        if (UNLIKELY(!o)) { t->exception = vm.oom_error; goto exception; }
        PUSHA(o);
        NEXT(3);
    }
op_newarray: {
        jint n = sp[-1].i;
        if (n < 0) THROW("java/lang/NegativeArraySizeException", NULL);
        SAVE();
        Class *ac = class_array_of(t, vm.prim[pc[1]]);
        Object *a = gc_alloc_array(ac, n);
        if (UNLIKELY(!a)) { t->exception = vm.oom_error; goto exception; }
        sp[-1].ref = a;
        NEXT(2);
    }
op_anewarray: {
        jint n = sp[-1].i;
        if (n < 0) THROW("java/lang/NegativeArraySizeException", NULL);
        SAVE();
        Class *k = resolve_class(t, cls, rd_u2(pc + 1));
        if (!k) goto exception;
        Class *ac = class_array_of(t, k);
        Object *a = gc_alloc_array(ac, n);
        if (UNLIKELY(!a)) { t->exception = vm.oom_error; goto exception; }
        sp[-1].ref = a;
        NEXT(3);
    }
op_multianewarray: {
        SAVE();
        Class *k = resolve_class(t, cls, rd_u2(pc + 1));
        if (!k) goto exception;
        int nd = pc[3];
        jint dims[256];
        for (int i = 0; i < nd; i++) dims[i] = sp[-nd + i].i;
        Object *a = multi_array(t, k, dims, nd);
        if (!a) goto exception;
        sp -= nd;
        PUSHA(a);
        NEXT(4);
    }
op_arraylength: {
        Object *a = sp[-1].ref;
        if (UNLIKELY(!a)) NPE();
        sp[-1].i = ARR_LEN(a);
        NEXT(1);
    }
op_athrow: {
        Object *e = sp[-1].ref;
        if (!e) NPE();
        SAVE();
        t->exception = e;
        goto exception;
    }
op_checkcast: {
        Object *o = sp[-1].ref;
        if (o) {
            Class *k = CP_CACHE(cls, rd_u2(pc + 1));
            if (UNLIKELY(!k)) {
                SAVE();
                k = resolve_class(t, cls, rd_u2(pc + 1));
                if (!k) goto exception;
            }
            if (UNLIKELY(o->cls != k && !class_is_subclass(o->cls, k))) {
                SAVE();
                char a[100], b[100];
                sym_to_cstr(o->cls->name, a, sizeof a);
                sym_to_cstr(k->name, b, sizeof b);
                for (char *q = a; *q; q++) if (*q == '/') *q = '.';
                for (char *q = b; *q; q++) if (*q == '/') *q = '.';
                throw_newf(t, "java/lang/ClassCastException", "class %s cannot be cast to class %s", a, b);
                goto exception;
            }
        }
        NEXT(3);
    }
op_instanceof: {
        Object *o = sp[-1].ref;
        if (o) {
            Class *k = CP_CACHE(cls, rd_u2(pc + 1));
            if (UNLIKELY(!k)) {
                SAVE();
                k = resolve_class(t, cls, rd_u2(pc + 1));
                if (!k) goto exception;
            }
            sp[-1].i = (o->cls == k || class_is_subclass(o->cls, k)) ? 1 : 0;
        } else sp[-1].i = 0;
        NEXT(3);
    }
op_monitorenter: {
        Object *o = sp[-1].ref;
        if (!o) NPE();
        if (!monitor_enter(t, o)) {
            SAVE();
            t->state = TS_BLOCKED;
            t->wait_obj = o;
            return RUN_SLICE_END;
        }
        sp--;
        NEXT(1);
    }
op_monitorexit: {
        Object *o = sp[-1].ref;
        if (!o) NPE();
        if (monitor_exit(t, o) < 0) THROW("java/lang/IllegalMonitorStateException", NULL);
        sp--;
        NEXT(1);
    }
op_wide: {
        int op = pc[1];
        u2 idx = rd_u2(pc + 2);
        switch (op) {
        case 0x15: case 0x17: case 0x19: *sp++ = lv[idx]; break;
        case 0x16: case 0x18: memcpy(sp, &lv[idx], 8); sp += 2; break;
        case 0x36: case 0x38: case 0x3a: lv[idx] = *--sp; break;
        case 0x37: case 0x39: sp -= 2; memcpy(&lv[idx], sp, 8); break;
        case 0x84: lv[idx].i += (jshort)rd_u2(pc + 4); NEXT(6);
        case 0xa9: pc = m->code + lv[idx].i; DISPATCH();
        default: THROW("java/lang/VerifyError", "bad wide");
        }
        NEXT(4);
    }
op_breakpoint:
op_unused:
    SAVE();
    throw_newf(t, "java/lang/VerifyError", "illegal opcode 0x%02x", *pc);
    goto exception;

    /* ---------------- exception dispatch ---------------- */
exception: {
        Object *ex = t->exception;
        for (;;) {
            f = t->frame;
            m = f->m;
            uint32_t off = (uint32_t)(f->pc - m->code);
            int exc_count = 0;
            const u1 *et = m->code ? method_exc_table(m, &exc_count) : NULL;
            for (int i = 0; i < exc_count; i++, et += 8) {
                u2 start = rd_u2(et), end = rd_u2(et + 2), handler = rd_u2(et + 4), ct = rd_u2(et + 6);
                if (off < start || off >= end) continue;
                if (ct) {
                    Class *k = CP_CACHE(m->cls, ct);
                    if (!k) {
                        t->exception = NULL;
                        k = resolve_class(t, m->cls, ct);
                        t->exception = ex;
                        if (!k) continue;
                    }
                    if (!class_is_subclass(ex->cls, k)) continue;
                }
                /* found handler */
                f->sp = f->stack;
                f->sp->ref = ex;
                f->sp++;
                f->pc = m->code + handler;
                t->exception = NULL;
                LOAD();
                DISPATCH();
            }
            /* unwind */
            Frame *done = f;
            if (done->lock) monitor_exit(t, done->lock);
            if (done->clinit) {
                done->clinit->state = CS_ERROR;
                done->clinit->init_thread = NULL;
                Class *errc = class_load_c(NULL, "java/lang/Error");
                if (errc && !class_is_subclass(ex->cls, errc)) {
                    Object *w = exception_new(t, "java/lang/ExceptionInInitializerError", NULL);
                    if (w && w != vm.oom_error) *(Object **)((uint8_t *)w + vm.off_Throwable_cause) = ex;
                    ex = w;
                    t->exception = ex;
                }
            }
            t->frame = done->prev;
            if (done->flags & FF_STOP) return RUN_NESTED_EXC;
            if (!t->frame) {
                print_exception_fallback(t, ex);
                t->exception = NULL;
                t->state = TS_TERMINATED;
                return RUN_SLICE_END;
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* nested (synchronous) calls from C                                   */
/* ------------------------------------------------------------------ */

int call_java(Thread *t, Method *m, Slot *args, Slot *ret) {
    if (m->native) return m->native(t, m, args, ret);
    Slot argcopy[32];
    int na = m->arg_slots < 32 ? m->arg_slots : 32;
    memcpy(argcopy, args, na * sizeof(Slot));
    if (m->access & ACC_STATIC) {
        /* run static initialiser synchronously */
        while (m->cls->state != CS_INITIALIZED) {
            int r = ensure_initialized(t, m->cls);
            if (r == 0) break;
            if (r == NAT_EXC) return NAT_EXC;
            if (r == NAT_BLOCK) { t->state = TS_RUNNABLE; plat_idle(1000); continue; }
            /* pushed clinit: mark as stop frame and run it */
            t->frame->flags = FF_STOP;
            for (;;) {
                int rr = run_thread(t, 1 << 30);
                if (rr == RUN_NESTED_DONE) break;
                if (rr == RUN_NESTED_EXC) return NAT_EXC;
                t->state = TS_RUNNABLE;
                plat_idle(1000);
            }
        }
    }
    Slot *top = t->frame ? t->frame->sp : t->stack_base;
    if (t->frame) {
        Slot *lim = t->frame->stack + t->frame->m->max_stack;
        if (top < lim) top = lim;
    }
    memcpy(top, argcopy, na * sizeof(Slot));
    Frame *saved = t->frame;
    Frame *nf = push_frame(t, m, top);
    if (!nf) { throw_new(t, "java/lang/StackOverflowError", NULL); return NAT_EXC; }
    nf->flags = FF_STOP;
    t->native_depth++;
    int result;
    for (;;) {
        int rr = run_thread(t, 1 << 30);
        if (rr == RUN_NESTED_DONE) { ret[0] = t->nested_ret[0]; ret[1] = t->nested_ret[1]; result = NAT_OK; break; }
        if (rr == RUN_NESTED_EXC) { result = NAT_EXC; break; }
        /* blocked inside nested call: cannot switch threads, just wait */
        if (t->state == TS_TERMINATED) { result = NAT_EXC; break; }
        t->state = TS_RUNNABLE;
        plat_idle(1000);
    }
    t->native_depth--;
    t->frame = saved;
    return result;
}

/* ------------------------------------------------------------------ */
/* scheduler loop                                                      */
/* ------------------------------------------------------------------ */

int interp_run(void) {
    for (;;) {
        Thread *t = sched_next();
        if (!t) break;
        vm.current = t;
        { extern volatile const char *vm_where; vm_where = "interp"; }
        run_thread(t, PJVM_TIME_SLICE);
        { extern volatile const char *vm_where; vm_where = "sched"; }
        if (plat_break_pressed()) {
            vm_printf("\n^C (program interrupted)\n");
            vm.exit_requested = 1;
            vm.exit_code = 130;
        }
        if (t->state == TS_TERMINATED) {
            thread_free(t);
        }
        if (vm.exit_requested) break;
    }
    return vm.exit_code;
}
