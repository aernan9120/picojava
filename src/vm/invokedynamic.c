/*
 * invokedynamic support without java.lang.invoke:
 *   - LambdaMetafactory.metafactory / altMetafactory  (lambdas, method refs)
 *   - StringConcatFactory.makeConcatWithConstants / makeConcat
 *   - ObjectMethods.bootstrap                          (records)
 * Each call site is linked once; the result is cached in cp_cache.
 */
#include "vm.h"
#include <stdio.h>
#include <stdlib.h>

bool lambda_convert(Thread *t, int from, int to, Slot *v);

enum { REF_getField = 1, REF_getStatic, REF_putField, REF_putStatic, REF_invokeVirtual,
       REF_invokeStatic, REF_invokeSpecial, REF_newInvokeSpecial, REF_invokeInterface };

enum { CS_LAMBDA = 1, CS_CONCAT, CS_RECORD };

typedef struct LambdaInfo {
    Method  *impl;
    int      kind;
    int      ncap;
    char     cap_types[32];
    uint16_t cap_off[32];
} LambdaInfo;

typedef struct CallSite {
    int     kind;
    int     nslots;          /* argument slots consumed */
    /* lambda */
    Class  *proxy;
    LambdaInfo *li;
    /* concat */
    Object *recipe;          /* interned String (rooted via intern table) */
    Object *consts_holder;   /* Object[] of constants, kept in a static root list */
    char    arg_types[64];
    int     nargs;
    /* record */
    int     rec_op;          /* 0 toString, 1 hashCode, 2 equals */
    Field **rec_fields;
    int     rec_nfields;
    Object *rec_names;
} CallSite;

/* Objects referenced by call sites must stay alive: keep them in a Java
 * Object[] registered as a GC root. */
static Object *site_roots;
static int     site_roots_n;

static void keep_alive(Thread *t, Object *o) {
    if (!o) return;
    if (!site_roots) {
        site_roots = gc_alloc_array(vm.c_ObjectArray, 64);
        gc_add_root(&site_roots);
    }
    if (site_roots_n == ARR_LEN(site_roots)) {
        Object *n = gc_alloc_array(vm.c_ObjectArray, site_roots_n * 2);
        if (!n) return;
        memcpy(ARRAY_DATA(n), ARRAY_DATA(site_roots), sizeof(Object *) * site_roots_n);
        site_roots = n;
    }
    ((Object **)ARRAY_DATA(site_roots))[site_roots_n++] = o;
    (void)t;
}

void indy_reset(void) { site_roots = NULL; site_roots_n = 0; }

/* parse parameter types of a descriptor into chars; returns count */
static int param_types(const char *d, size_t len, char *out, int max) {
    int n = 0;
    size_t i = 1;
    while (i < len && d[i] != ')') {
        char c = d[i];
        if (n < max) out[n] = c == '[' ? 'L' : c;
        n++;
        if (c == 'L') { while (d[i] != ';') i++; i++; }
        else if (c == '[') {
            while (d[i] == '[') i++;
            if (d[i] == 'L') while (d[i] != ';') i++;
            i++;
        } else i++;
    }
    return n;
}

static char ret_type_of(const Symbol *d) {
    const char *p = memchr(d->str, ')', d->len);
    char c = p ? p[1] : 'V';
    return c == '[' ? 'L' : c;
}

static int slots_of(char c) { return (c == 'J' || c == 'D') ? 2 : 1; }

/* ------------------------------------------------------------------ */
/* lambda proxy invocation                                             */
/* ------------------------------------------------------------------ */

static int lambda_invoke(Thread *t, Method *m, Slot *args, Slot *ret) {
    LambdaInfo *li = METHOD_LAMBDA(m);
    Method *impl = li->impl;
    Object *self = args[0].ref;

    /* class initialisation first (re-executes the call, args intact) */
    if ((li->kind == REF_invokeStatic || li->kind == REF_newInvokeSpecial) && impl->cls->state != CS_INITIALIZED) {
        int r = ensure_initialized(t, impl->cls);
        if (r) return r;
    }

    char sam_p[64], tgt_p[64];
    int ns = param_types(m->desc->str, m->desc->len, sam_p, 64);
    int nt_raw = param_types(impl->desc->str, impl->desc->len, tgt_p + 1, 63);
    bool has_recv = li->kind == REF_invokeVirtual || li->kind == REF_invokeInterface || li->kind == REF_invokeSpecial;
    char *tp = has_recv ? tgt_p : tgt_p + 1;
    if (has_recv) tgt_p[0] = 'L';
    int nt = nt_raw + (has_recv ? 1 : 0);

    Slot buf[80];
    int n = 0;
    Object *newobj = NULL;
    if (li->kind == REF_newInvokeSpecial) {
        newobj = gc_alloc_object(impl->cls);
        if (!newobj) { t->exception = vm.oom_error; return NAT_EXC; }
        buf[n++].ref = newobj;
    }
    if (li->ncap + ns != nt) {
        throw_new(t, "java/lang/invoke/LambdaConversionException", "arity mismatch");
        return NAT_EXC;
    }
    /* captured values */
    int ti = 0;
    for (int i = 0; i < li->ncap; i++, ti++) {
        char ct = li->cap_types[i];
        Slot v[2];
        memcpy(v, (uint8_t *)self + li->cap_off[i], 8);
        if (ct != 'J' && ct != 'D') {
            if (ct == 'L') { v[0].raw = 0; v[0].ref = *(Object **)((uint8_t *)self + li->cap_off[i]); }
            else { v[0].raw = 0; v[0].i = *(jint *)((uint8_t *)self + li->cap_off[i]); }
        }
        if (!lambda_convert(t, ct, tp[ti], v)) return NAT_EXC;
        int k = slots_of(tp[ti]);
        memcpy(&buf[n], v, k * sizeof(Slot));
        n += k;
    }
    /* call arguments */
    Slot *src = args + 1;
    for (int i = 0; i < ns; i++, ti++) {
        Slot v[2];
        int sk = slots_of(sam_p[i]);
        memcpy(v, src, sk * sizeof(Slot));
        src += sk;
        if (!lambda_convert(t, sam_p[i], tp[ti], v)) return NAT_EXC;
        int k = slots_of(tp[ti]);
        memcpy(&buf[n], v, k * sizeof(Slot));
        n += k;
    }
    /* pick target */
    Method *target = impl;
    if (li->kind == REF_invokeVirtual || li->kind == REF_invokeInterface) {
        Object *recv = buf[0].ref;
        if (!recv) { throw_npe(t); return NAT_EXC; }
        if (!(impl->access & ACC_PRIVATE)) {
            Method *k = class_lookup_virtual(recv->cls, impl->name, impl->desc);
            if (k) target = k;
        }
    } else if (li->kind == REF_invokeSpecial || li->kind == REF_newInvokeSpecial) {
        if (!buf[0].ref) { throw_npe(t); return NAT_EXC; }
    }
    char sam_ret = ret_type_of(m->desc);
    char impl_ret = ret_type_of(impl->desc);

    memcpy(args, buf, n * sizeof(Slot));
    if (target->native) {
        Slot r2[2] = {{0}, {0}};
        Frame *before = t->frame;
        int rc = target->native(t, target, args, r2);
        if (rc == NAT_PUSHED && t->frame != before && !(t->frame->flags & FF_REEXEC)) {
            /* nested call pushed a Java frame: apply our conversion to its result instead */
            if (newobj) { t->frame->flags = (uint8_t)((t->frame->flags & ~FF_CONV) | FF_RET_OBJ); t->frame->ret_obj = newobj; }
            else if (!(t->frame->flags & FF_RET_OBJ)) { t->frame->flags |= FF_CONV; t->frame->conv = (uint8_t)sam_ret; }
            return rc;
        }
        if (rc != NAT_OK) return rc;
        if (newobj) { ret[0].ref = newobj; return NAT_OK; }
        if (!lambda_convert(t, impl_ret, sam_ret, r2)) return NAT_EXC;
        ret[0] = r2[0]; ret[1] = r2[1];
        return NAT_OK;
    }
    int rc = invoke_method(t, target, args, ret);
    if (rc == NAT_PUSHED && !(t->frame->flags & FF_REEXEC)) {
        if (newobj) { t->frame->flags |= FF_RET_OBJ; t->frame->ret_obj = newobj; }
        else { t->frame->flags |= FF_CONV; t->frame->conv = (uint8_t)sam_ret; }
    }
    return rc;
}

/* ------------------------------------------------------------------ */
/* linking                                                             */
/* ------------------------------------------------------------------ */

static Symbol *mt_desc(Class *c, u2 idx) {
    const u1 *p = c->data + c->cp_off[idx];
    if (p[0] != CONST_MethodType) return NULL;
    return cp_utf8(c, rd_u2(p + 1));
}

static jint cp_int(Class *c, u2 idx) {
    const u1 *p = c->data + c->cp_off[idx];
    return (jint)rd_u4(p + 1);
}

static CallSite *link_lambda(Thread *t, Class *c, const u1 *bsm, int nargs, bool alt,
                             Symbol *name, Symbol *desc) {
    u2 a_sam = rd_u2(bsm + 4), a_impl = rd_u2(bsm + 6);
    Symbol *sam_desc = mt_desc(c, a_sam);
    const u1 *mh = c->data + c->cp_off[a_impl];
    if (!sam_desc || mh[0] != CONST_MethodHandle) {
        throw_new(t, "java/lang/BootstrapMethodError", "bad lambda bootstrap args");
        return NULL;
    }
    int kind = mh[1];
    Method *impl = resolve_method(t, c, rd_u2(mh + 2));
    if (!impl) return NULL;

    /* functional interface = return type of indy descriptor */
    const char *rp = memchr(desc->str, ')', desc->len);
    Class *iface = class_from_descriptor(t, rp + 1, (size_t)(desc->str + desc->len - (rp + 1)));
    if (!iface) return NULL;

    Class *ifaces[8];
    int nif = 0;
    ifaces[nif++] = iface;
    Symbol *bridges[8];
    int nbridges = 0;
    if (alt && nargs >= 4) {
        jint flags = cp_int(c, rd_u2(bsm + 10));
        int ai = 4;
        if ((flags & 1) && vm.c_Serializable && nif < 8) ifaces[nif++] = vm.c_Serializable;
        if (flags & 2) {
            jint cnt = cp_int(c, rd_u2(bsm + 4 + 2 * ai));
            ai++;
            for (int i = 0; i < cnt; i++, ai++) {
                Class *mk = resolve_class(t, c, rd_u2(bsm + 4 + 2 * ai));
                if (mk && nif < 8) ifaces[nif++] = mk;
            }
        }
        if (flags & 4) {
            jint cnt = cp_int(c, rd_u2(bsm + 4 + 2 * ai));
            ai++;
            for (int i = 0; i < cnt; i++, ai++) {
                Symbol *bd = mt_desc(c, rd_u2(bsm + 4 + 2 * ai));
                if (bd && nbridges < 8) bridges[nbridges++] = bd;
            }
        }
    }

    LambdaInfo *li = meta_alloc(sizeof(LambdaInfo));
    li->impl = impl;
    li->kind = kind;
    char ct[64];
    li->ncap = param_types(desc->str, desc->len, ct, 64);
    if (li->ncap > 32) { throw_new(t, "java/lang/InternalError", "too many captured args"); return NULL; }
    uint16_t refs[32];
    int nref = 0;
    uint32_t base = vm.c_Object->instance_size;
    for (int i = 0; i < li->ncap; i++) {
        li->cap_types[i] = ct[i];
        li->cap_off[i] = (uint16_t)(base + 8 * i);
        if (ct[i] == 'L') refs[nref++] = li->cap_off[i];
    }
    char pname[48];
    snprintf(pname, sizeof pname, "$Lambda$%u", (unsigned)++vm.lambda_counter);
    Class *proxy = class_make_synthetic(t, pname, vm.c_Object, ifaces, nif, 8 * li->ncap, refs, nref);

    int nm = 1 + nbridges;
    Method *ms = meta_alloc(sizeof(Method) * nm);
    for (int i = 0; i < nm; i++) {
        Method *sm = &ms[i];
        sm->name = name;
        sm->desc = i == 0 ? sam_desc : bridges[i - 1];
        sm->access = ACC_PUBLIC | ACC_SYNTHETIC;
        sm->arg_slots = (uint16_t)(desc_arg_slots(sm->desc->str, sm->desc->len) + 1);
        sm->max_locals = sm->arg_slots;
        sm->ret_type = (uint8_t)ret_type_of(sm->desc);
        sm->native = lambda_invoke;
        sm->code = (const u1 *)(void *)li;
        sm->flags |= MF_LAMBDA;
        sm->vtable_index = -1;
        class_add_method(proxy, sm);
    }
    CallSite *cs = meta_alloc(sizeof(CallSite));
    cs->kind = CS_LAMBDA;
    cs->proxy = proxy;
    cs->li = li;
    cs->nslots = desc_arg_slots(desc->str, desc->len);
    return cs;
}

static CallSite *link_concat(Thread *t, Class *c, const u1 *bsm, int nargs, bool with_recipe, Symbol *desc) {
    CallSite *cs = meta_alloc(sizeof(CallSite));
    cs->kind = CS_CONCAT;
    cs->nargs = param_types(desc->str, desc->len, cs->arg_types, 64);
    cs->nslots = desc_arg_slots(desc->str, desc->len);
    if (with_recipe && nargs >= 1) {
        cs->recipe = resolve_string(t, c, rd_u2(bsm + 4));
        if (!cs->recipe) return NULL;
        int nc = nargs - 1;
        Object *consts = gc_alloc_array(vm.c_ObjectArray, nc);
        if (!consts) { t->exception = vm.oom_error; return NULL; }
        keep_alive(t, consts);
        for (int i = 0; i < nc; i++) {
            u2 ci = rd_u2(bsm + 6 + 2 * i);
            const u1 *p = c->data + c->cp_off[ci];
            Object *v = NULL;
            Slot s[2];
            switch (p[0]) {
            case CONST_String: v = resolve_string(t, c, ci); break;
            case CONST_Integer: s[0].i = (jint)rd_u4(p + 1); v = box_value(t, T_INT, s); break;
            case CONST_Float: s[0].i = (jint)rd_u4(p + 1); v = box_value(t, T_FLOAT, s); break;
            case CONST_Long: case CONST_Double: {
                uint64_t raw = ((uint64_t)rd_u4(p + 1) << 32) | rd_u4(p + 5);
                memcpy(s, &raw, 8);
                v = box_value(t, p[0] == CONST_Long ? T_LONG : T_DOUBLE, s);
                break;
            }
            case CONST_Class: { Class *k = resolve_class(t, c, ci); v = k ? class_mirror(k) : NULL; break; }
            }
            ((Object **)ARRAY_DATA(consts))[i] = v;
        }
        cs->consts_holder = consts;
    } else {
        char buf[66];
        int n = cs->nargs < 64 ? cs->nargs : 64;
        for (int i = 0; i < n; i++) buf[i] = 1;
        cs->recipe = str_intern_utf8(t, buf, (size_t)n);
        cs->consts_holder = gc_alloc_array(vm.c_ObjectArray, 0);
        keep_alive(t, cs->consts_holder);
    }
    return cs;
}

static CallSite *link_record(Thread *t, Class *c, const u1 *bsm, int nargs, Symbol *name, Symbol *desc) {
    CallSite *cs = meta_alloc(sizeof(CallSite));
    cs->kind = CS_RECORD;
    cs->nslots = desc_arg_slots(desc->str, desc->len);
    if (sym_eq_c(name, "toString")) cs->rec_op = 0;
    else if (sym_eq_c(name, "hashCode")) cs->rec_op = 1;
    else cs->rec_op = 2;
    /* args: recordClass, names, getters... */
    if (nargs >= 2) {
        cs->rec_names = resolve_string(t, c, rd_u2(bsm + 6));
        cs->rec_nfields = nargs - 2;
        cs->rec_fields = meta_alloc(sizeof(Field *) * (cs->rec_nfields + 1));
        for (int i = 0; i < cs->rec_nfields; i++) {
            const u1 *mh = c->data + c->cp_off[rd_u2(bsm + 8 + 2 * i)];
            cs->rec_fields[i] = resolve_field(t, c, rd_u2(mh + 2), false);
            if (!cs->rec_fields[i]) return NULL;
        }
    }
    return cs;
}

static CallSite *link_site(Thread *t, Class *c, u2 idx) {
    const u1 *p = c->data + c->cp_off[idx];
    u2 bsm_idx = rd_u2(p + 1);
    Symbol *name, *desc;
    cp_name_and_type(c, rd_u2(p + 3), &name, &desc);
    if (!c->bootstrap_methods) { throw_new(t, "java/lang/BootstrapMethodError", "no BootstrapMethods"); return NULL; }
    /* locate bootstrap method entry */
    const u1 *b = c->bootstrap_methods + 2;
    for (int i = 0; i < bsm_idx; i++) b += 4 + 2 * rd_u2(b + 2);
    int nargs = rd_u2(b + 2);
    const u1 *mh = c->data + c->cp_off[rd_u2(b)];
    const u1 *mref = c->data + c->cp_off[rd_u2(mh + 2)];
    const char *owner; size_t olen;
    cp_class_name(c, rd_u2(mref + 1), &owner, &olen);
    Symbol *bname, *bdesc;
    cp_name_and_type(c, rd_u2(mref + 3), &bname, &bdesc);
    Symbol *osym = sym_intern(owner, olen);

    if (osym == sym_c("java/lang/invoke/LambdaMetafactory")) {
        return link_lambda(t, c, b, nargs, sym_eq_c(bname, "altMetafactory"), name, desc);
    }
    if (osym == sym_c("java/lang/invoke/StringConcatFactory")) {
        return link_concat(t, c, b, nargs, sym_eq_c(bname, "makeConcatWithConstants"), desc);
    }
    if (osym == sym_c("java/lang/runtime/ObjectMethods")) {
        return link_record(t, c, b, nargs, name, desc);
    }
    throw_newf(t, "java/lang/BootstrapMethodError", "unsupported bootstrap %.*s.%.*s",
               (int)olen, owner, bname->len, bname->str);
    return NULL;
}

/* ------------------------------------------------------------------ */
/* execution                                                           */
/* ------------------------------------------------------------------ */

static Object *box_slot(Thread *t, char type, Slot *v) {
    switch (type) {
    case 'Z': return box_value(t, T_BOOLEAN, v);
    case 'B': return box_value(t, T_BYTE, v);
    case 'C': return box_value(t, T_CHAR, v);
    case 'S': return box_value(t, T_SHORT, v);
    case 'I': return box_value(t, T_INT, v);
    case 'J': return box_value(t, T_LONG, v);
    case 'F': return box_value(t, T_FLOAT, v);
    case 'D': return box_value(t, T_DOUBLE, v);
    default: return v->ref;
    }
}

static Method *helper(Thread *t, const char *name, const char *desc) {
    Class *h = class_load_c(t, "java/lang/invoke/IndyHelpers");
    if (!h) return NULL;
    Method *m = class_find_method_c(h, name, desc);
    if (!m) throw_newf(t, "java/lang/NoSuchMethodError", "IndyHelpers.%s", name);
    return m;
}

/* Box arguments at 'base' (types[]) into an Object[] */
static Object *box_args(Thread *t, Slot *base, const char *types, int n) {
    Object *arr = gc_alloc_array(vm.c_ObjectArray, n);
    if (!arr) { t->exception = vm.oom_error; return NULL; }
    Slot *s = base;
    for (int i = 0; i < n; i++) {
        Object *o = box_slot(t, types[i], s);
        if (t->exception) return NULL;
        ((Object **)ARRAY_DATA(arr))[i] = o;
        s += slots_of(types[i]);
    }
    return arr;
}

static Object *box_fields(Thread *t, Object *rec, CallSite *cs) {
    Object *arr = gc_alloc_array(vm.c_ObjectArray, cs->rec_nfields);
    if (!arr) { t->exception = vm.oom_error; return NULL; }
    for (int i = 0; i < cs->rec_nfields; i++) {
        Field *fd = cs->rec_fields[i];
        uint8_t *a = (uint8_t *)rec + fd->offset;
        Slot v[2] = {{0}, {0}};
        char ty = (char)fd->type;
        switch (ty) {
        case 'B': v[0].i = *(jbyte *)a; break;
        case 'Z': v[0].i = *(uint8_t *)a; break;
        case 'C': v[0].i = *(jchar *)a; break;
        case 'S': v[0].i = *(jshort *)a; break;
        case 'I': case 'F': v[0].i = *(jint *)a; break;
        case 'J': case 'D': memcpy(v, a, 8); break;
        default: v[0].ref = *(Object **)a; ty = 'L';
        }
        Object *o = box_slot(t, ty, v);
        if (t->exception) return NULL;
        ((Object **)ARRAY_DATA(arr))[i] = o;
    }
    return arr;
}

int indy_execute(Thread *t, Class *c, u2 idx, Slot **spp, Frame *f) {
    CallSite *cs = CP_CACHE(c, idx);
    if (!cs) {
        cs = link_site(t, c, idx);
        if (!cs) return NAT_EXC;
        CP_CACHE(c, idx) = cs;
    }
    Slot *sp = *spp;
    Slot *base = sp - cs->nslots;
    switch (cs->kind) {
    case CS_LAMBDA: {
        Object *o = gc_alloc_object(cs->proxy);
        if (!o) { t->exception = vm.oom_error; return NAT_EXC; }
        LambdaInfo *li = cs->li;
        Slot *s = base;
        for (int i = 0; i < li->ncap; i++) {
            char ty = li->cap_types[i];
            uint8_t *dst = (uint8_t *)o + li->cap_off[i];
            if (ty == 'J' || ty == 'D') { memcpy(dst, s, 8); s += 2; }
            else if (ty == 'L') { *(Object **)dst = s->ref; s++; }
            else { *(jint *)dst = s->i; s++; }
        }
        base->ref = o;
        *spp = base + 1;
        return NAT_OK;
    }
    case CS_CONCAT: {
        Method *h = helper(t, "concat", "(Ljava/lang/String;[Ljava/lang/Object;[Ljava/lang/Object;)Ljava/lang/String;");
        if (!h) return NAT_EXC;
        Object *arr = box_args(t, base, cs->arg_types, cs->nargs);
        if (!arr) return NAT_EXC;
        base[0].ref = cs->recipe;
        base[1].ref = cs->consts_holder;
        base[2].ref = arr;
        f->sp = base + 3;
        int r = invoke_method(t, h, base, NULL);
        return r;
    }
    case CS_RECORD: {
        Object *rec = base[0].ref;
        if (!rec) { throw_npe(t); return NAT_EXC; }
        Method *h;
        if (cs->rec_op == 0) {
            h = helper(t, "recordToString", "(Ljava/lang/Object;Ljava/lang/String;[Ljava/lang/Object;)Ljava/lang/String;");
            if (!h) return NAT_EXC;
            Object *vals = box_fields(t, rec, cs);
            if (!vals) return NAT_EXC;
            base[1].ref = cs->rec_names;
            base[2].ref = vals;
        } else if (cs->rec_op == 1) {
            h = helper(t, "recordHashCode", "([Ljava/lang/Object;)I");
            if (!h) return NAT_EXC;
            Object *vals = box_fields(t, rec, cs);
            if (!vals) return NAT_EXC;
            base[0].ref = vals;
        } else {
            h = helper(t, "recordEquals", "(Ljava/lang/Object;Ljava/lang/Object;[Ljava/lang/Object;[Ljava/lang/Object;)Z");
            if (!h) return NAT_EXC;
            Object *other = base[1].ref;
            Object *va = box_fields(t, rec, cs);
            if (!va) return NAT_EXC;
            Object *vb = NULL;
            if (other && other->cls == rec->cls) {
                vb = box_fields(t, other, cs);
                if (!vb) return NAT_EXC;
            }
            base[2].ref = va;
            base[3].ref = vb;
        }
        return invoke_method(t, h, base, NULL);
    }
    }
    throw_new(t, "java/lang/InternalError", "bad call site");
    return NAT_EXC;
}
