/*
 * jc driver: loads the sources of a folder, declares classes, enters
 * members and compiles every class (method bodies one at a time).
 */
#include "jcint.h"
#include "../platform/platform.h"
#include <string.h>
#include <stdio.h>

void ctab_put(JClass *c);
bool ctab_has(const char *name);
void types_reset(void);
void jc_names_reset(void);
const uint8_t *rt_find_class(const char *name, size_t nlen, uint32_t *len, const uint32_t **cpoffs, const uint16_t **cpslots);

/* gen.c helpers */
typedef struct CtorExtra {
    int nsyn;
    JType *syn[40];
    const char *syn_names[40];
    int super_kind;
    JMethod *anon_super;
    JType **anon_super_formals;
    uint32_t endpos;
} CtorExtra;
extern CtorExtra *g_ctor_extra;
void gen_static_init(ClassGen *g, Func *f, Node *stmts, void (*prefix)(void *mg, void *arg), void *arg);
void gen_abstract(ClassGen *g, JMethod *m);
void gen_synthetic_field(ClassGen *g, const char *name, const char *desc, int access);
void gen_enum_methods(ClassGen *g, JClass *c);
void gen_enum_clinit_prefix(void *mg, void *arg);
void gen_record_methods(ClassGen *g, JClass *c, JField **fields, int n, bool ts, bool hc, bool eq);

typedef struct EnumInit { JClass *c; Node **news; const char **names; int n; } EnumInit;

static JcOptions *opt;
static JClass *source_classes;
static CompUnit *units;

/* ------------------------------------------------------------------ library lookup hook */

const uint8_t *jc_find_library_class(const char *name, uint32_t *len, const uint32_t **cpoff) {
    const uint8_t *d = rt_find_class(name, strlen(name), len, cpoff, NULL);
    if (d) return d;
    /* precompiled classes in the project folder (no source) */
    if (!opt) return NULL;
    char path[300];
    snprintf(path, sizeof path, "%s/%s.class", opt->dir, name);
    int h = plat_fs_open(path, PF_READ);
    if (h < 0) return NULL;
    int64_t sz = plat_fs_size(h);
    if (sz < 10 || sz > 1024 * 1024) { plat_fs_close(h); return NULL; }
    Pool *saved = jc_pool;
    jc_pool = NULL;
    uint8_t *buf = jm_alloc((size_t)sz);
    jc_pool = saved;
    int32_t r = plat_fs_read(h, buf, (uint32_t)sz);
    plat_fs_close(h);
    if (r != sz || buf[0] != 0xCA || buf[1] != 0xFE) { jm_free(buf); return NULL; }
    *len = (uint32_t)sz;
    *cpoff = NULL;
    return buf;
}

/* ------------------------------------------------------------------ declaring classes */

JClass *source_member_class(JClass *outer, const char *simple) {
    JClass *c = class_find(nmf("%s$%s", outer->name, simple));
    return c && c->is_source ? c : NULL;
}

static uint16_t class_access(Node *cd) {
    uint16_t a = cd->mods & (ACC_PUBLIC | ACC_PRIVATE | ACC_PROTECTED | ACC_STATIC | ACC_FINAL | ACC_ABSTRACT);
    switch (cd->op) {
    case TK_interface: a |= ACC_INTERFACE | ACC_ABSTRACT | (cd->mods & ACC_ANNOTATION); break;
    case TK_enum: a |= ACC_ENUM | ACC_FINAL; break;
    case TK_IDENT: a |= ACC_FINAL; break;   /* record */
    }
    return a;
}

JClass *declare_class(Node *cd, JClass *outer, CompUnit *u, const char *name) {
    JClass *c = jm_alloc(sizeof(JClass));
    c->name = name;
    c->simple = cd->name ? cd->name : nmc("");
    c->access = class_access(cd);
    c->is_source = 1;
    c->resolved = 1;
    c->outer = outer;
    c->decl = cd;
    c->file = u->file;
    c->unit = u;
    /* inner (non-static) member classes of classes carry this$0 */
    if (outer && !(cd->mods & ACC_STATIC) && cd->op == TK_class && !class_is_interface(outer) &&
        !(outer->access & ACC_INTERFACE))
        c->has_outer_this = 1;
    if (outer && class_is_interface(outer)) c->access |= ACC_STATIC | ACC_PUBLIC;
    if (c->access & ACC_INTERFACE) {
        /* interfaces nested anywhere are static */
        c->has_outer_this = 0;
    }
    if (cd->op == TK_enum || cd->op == TK_IDENT) c->has_outer_this = 0;
    if (ctab_has(name)) jc_error(cd->pos, "duplicate class: %s", name);
    ctab_put(c);
    cd->sym = c;
    return c;
}

static void declare_members(Node *cd, JClass *c, CompUnit *u) {
    for (Node *m = cd->d; m; m = m->next) {
        if (m->kind != N_CLASSDECL) continue;
        JClass *mc = declare_class(m, c, u, nmf("%s$%s", c->name, m->name));
        mc->next_source = source_classes;
        source_classes = mc;
        declare_members(m, mc, u);
    }
}

/* ------------------------------------------------------------------ headers & members */

static void enter_tparams(JClass *c, Node *tps) {
    int n = node_count(tps);
    if (!n) return;
    c->tparams = jm_alloc(sizeof(TParam) * (size_t)n);
    c->ntparams = (uint8_t)n;
    int i = 0;
    for (Node *t = tps; t; t = t->next, i++) { c->tparams[i].name = t->name; c->tparams[i].bound = ty_object; }
}

static void set_ctx(JClass *c) {
    a_class = c;
    a_unit = c->unit;
    jc_cur_file = c->file;
}

static void enter_header(JClass *c) {
    Node *cd = c->decl;
    set_ctx(c);
    a_func = NULL;
    a_scope = NULL;
    Pool *saved = jc_pool;
    jc_pool = NULL;
    int i = 0;
    for (Node *t = cd->a; t; t = t->next, i++)
        if (t->a) c->tparams[i].bound = type_erasure(attr_type(t->a));
    if (cd->op == TK_enum) {
        JType **args = jm_alloc(sizeof(JType *));
        args[0] = type_class(c);
        c->super = type_param_class(class_need("java/lang/Enum", cd->pos), args, 1);
    } else if (cd->op == TK_IDENT) {
        c->super = type_class(class_need("java/lang/Record", cd->pos));
    } else if (cd->op == TK_interface) {
        c->super = NULL;
    } else if (cd->b) {
        JType *s = attr_type(cd->b);
        if (s->tag != TY_CLASS || class_is_interface(s->cls)) jc_error(cd->b->pos, "cannot inherit from %s", type_str(s));
        if (s->cls->access & ACC_FINAL) jc_error(cd->b->pos, "cannot inherit from final %s", s->cls->simple);
        c->super = s;
    } else {
        c->super = ty_object;
    }
    Node *ifl = cd->op == TK_interface ? cd->b : cd->c;
    int n = node_count(ifl);
    if (n) {
        c->ifaces = jm_alloc(sizeof(JType *) * (size_t)n);
        i = 0;
        for (Node *t = ifl; t; t = t->next) {
            JType *it = attr_type(t);
            if (it->tag != TY_CLASS || !class_is_interface(it->cls)) jc_error(t->pos, "interface expected here");
            c->ifaces[i++] = it;
        }
        c->nifaces = (uint8_t)n;
    }
    jc_pool = saved;
}

static JMethod *new_method(JClass *c, const char *name, uint16_t access, JType *ret, JType **params, int np, Node *decl) {
    JMethod *m = jm_alloc(sizeof(JMethod));
    m->owner = c;
    m->name = name;
    m->access = access;
    m->ret = ret;
    m->params = params;
    m->nparams = (uint8_t)np;
    m->decl = decl;
    JType **er = jm_alloc(sizeof(JType *) * (size_t)(np ? np : 1));
    for (int i = 0; i < np; i++) er[i] = type_erasure(params[i]);
    m->desc = method_desc(type_erasure(ret), er, np);
    jm_free(er);
    JMethod **t = &c->methods;
    while (*t) t = &(*t)->next;
    *t = m;
    return m;
}

static JField *new_field(JClass *c, const char *name, uint16_t access, JType *t, Node *decl) {
    JField *f = jm_alloc(sizeof(JField));
    f->owner = c;
    f->name = name;
    f->access = access;
    f->type = t;
    f->desc = type_desc(type_erasure(t));
    f->decl = decl;
    JField **tl = &c->fields;
    while (*tl) tl = &(*tl)->next;
    *tl = f;
    return f;
}

typedef struct Synth { JMethod *m; int kind; JField *f; struct Synth *next; } Synth;   /* record members */
static Synth *synths;
enum { SY_ACCESSOR = 1, SY_CANON, SY_OBJ };

static bool has_method(JClass *c, const char *name, int np) {
    for (JMethod *m = c->methods; m; m = m->next) if (m->name == name && m->nparams == np) return true;
    return false;
}

void enter_class_members(JClass *c) {
    if (c->members_done) return;
    c->members_done = 1;
    Node *cd = c->decl;
    set_ctx(c);
    Pool *saved = jc_pool;
    jc_pool = NULL;
    bool iface = class_is_interface(c);
    /* record components */
    if (cd->op == TK_IDENT) {
        for (Node *p = cd->u.p; p; p = p->next) {
            JType *t = attr_type(p->a);
            new_field(c, p->name, ACC_PRIVATE | ACC_FINAL, t, NULL);
        }
    }
    /* enum constants */
    int ordinal = 0;
    for (Node *m = cd->d; m; m = m->next) {
        if (m->kind == N_ENUMCONST) {
            if (m->c) jc_error(m->pos, "enum constants with class bodies are not supported");
            JField *f = new_field(c, m->name, ACC_PUBLIC | ACC_STATIC | ACC_FINAL | ACC_ENUM, type_class(c), m);
            (void)f;
            ordinal++;
        }
    }
    for (Node *m = cd->d; m; m = m->next) {
        if (m->kind == N_FIELDDECL) {
            uint16_t acc = m->mods;
            if (iface) acc |= ACC_PUBLIC | ACC_STATIC | ACC_FINAL;
            JType *t = attr_type(m->a);
            for (Node *d = m->b; d; d = d->next) {
                JType *dt = t;
                for (int i = 0; i < (int)d->u.i; i++) dt = type_array(dt);
                for (JField *f = c->fields; f; f = f->next) if (f->name == d->name) jc_error(d->pos, "variable %s is already defined in class %s", d->name, c->simple);
                new_field(c, d->name, acc, dt, d);
            }
        } else if (m->kind == N_METHODDECL) {
            /* method type parameters must be visible while resolving the signature */
            Func tmpf = {0};
            JMethod tmpm = {0};
            int ntp = node_count(m->c);
            TParam *tps = ntp ? jm_alloc(sizeof(TParam) * (size_t)ntp) : NULL;
            int i = 0;
            for (Node *t = m->c; t; t = t->next, i++) { tps[i].name = t->name; tps[i].bound = ty_object; }
            tmpm.tparams = tps;
            tmpm.ntparams = (uint8_t)ntp;
            tmpf.m = &tmpm;
            tmpf.cls = c;
            a_func = &tmpf;
            i = 0;
            for (Node *t = m->c; t; t = t->next, i++) if (t->a) tps[i].bound = type_erasure(attr_type(t->a));
            bool ctor = m->name[0] == '<';
            if (ctor && (cd->op == TK_interface)) jc_error(m->pos, "interfaces cannot have constructors");
            if (!ctor && cd->name && m->a == NULL) jc_error(m->pos, "invalid method declaration; return type required");
            JType *ret = ctor ? &ty_void : attr_type(m->a);
            int np;
            JType **ps;
            if (ctor && (m->flags & NF_EXPRBODY)) {
                /* compact record constructor: parameters are the components */
                m->b = cd->u.p;
            }
            np = node_count(m->b);
            ps = jm_alloc(sizeof(JType *) * (size_t)(np ? np : 1));
            i = 0;
            bool va = false;
            for (Node *p = m->b; p; p = p->next, i++) {
                ps[i] = attr_type(p->a);
                if (p->flags & NF_VARARGS) va = true;
            }
            a_func = NULL;
            uint16_t acc = m->mods & (ACC_PUBLIC | ACC_PRIVATE | ACC_PROTECTED | ACC_STATIC | ACC_FINAL |
                                      ACC_SYNCHRONIZED | ACC_NATIVE | ACC_ABSTRACT);
            if (iface) {
                if (!(acc & ACC_PRIVATE)) acc |= ACC_PUBLIC;
                if (!(m->mods & (MOD_DEFAULT | ACC_STATIC | ACC_PRIVATE))) acc |= ACC_ABSTRACT;
            }
            if (cd->op == TK_enum && ctor) acc = (acc & ~(ACC_PUBLIC | ACC_PROTECTED)) | ACC_PRIVATE;
            if (va) acc |= ACC_VARARGS;
            if (!m->u.span.end && !(acc & (ACC_ABSTRACT | ACC_NATIVE)))
                jc_error(m->pos, "missing method body, or declare abstract");
            if (m->u.span.end && (acc & ACC_ABSTRACT)) jc_error(m->pos, "abstract methods cannot have a body");
            if ((acc & ACC_ABSTRACT) && !(c->access & ACC_ABSTRACT)) jc_error(m->pos, "%s is not abstract and has an abstract method %s", c->simple, m->name);
            for (JMethod *o = c->methods; o; o = o->next)
                if (o->name == m->name && o->nparams == np) {
                    bool same = true;
                    for (int k = 0; k < np; k++) if (!type_same(type_erasure(o->params[k]), type_erasure(ps[k]))) same = false;
                    if (same) jc_error(m->pos, "method %s is already defined in class %s", m->name, c->simple);
                }
            JMethod *jm = new_method(c, m->name, acc, ret, ps, np, m);
            jm->varargs = va;
            jm->tparams = tps;
            jm->ntparams = (uint8_t)ntp;
            m->sym = jm;
        }
    }
    /* implicit members */
    if (!iface && !has_method(c, nmc("<init>"), -1)) {
        bool any = false;
        for (JMethod *m = c->methods; m; m = m->next) if (m->name[0] == '<') any = true;
        if (!any && cd->name) {
            if (cd->op == TK_IDENT) {
                int np = node_count(cd->u.p);
                JType **ps = jm_alloc(sizeof(JType *) * (size_t)(np ? np : 1));
                int i = 0;
                for (Node *p = cd->u.p; p; p = p->next) ps[i++] = attr_type(p->a);
                JMethod *m = new_method(c, nmc("<init>"), ACC_PUBLIC, &ty_void, ps, np, NULL);
                Synth *s = jm_alloc(sizeof(Synth));
                s->m = m; s->kind = SY_CANON; s->next = synths; synths = s;
            } else {
                uint16_t acc = cd->op == TK_enum ? ACC_PRIVATE : (c->access & (ACC_PUBLIC | ACC_PROTECTED | ACC_PRIVATE));
                new_method(c, nmc("<init>"), acc, &ty_void, NULL, 0, NULL);
            }
        }
    }
    if (cd->op == TK_enum) {
        JType *arr = type_array(type_class(c));
        new_method(c, nmc("values"), ACC_PUBLIC | ACC_STATIC, arr, NULL, 0, NULL);
        JType **ps = jm_alloc(sizeof(JType *));
        ps[0] = ty_string;
        new_method(c, nmc("valueOf"), ACC_PUBLIC | ACC_STATIC, type_class(c), ps, 1, NULL);
    }
    if (cd->op == TK_IDENT) {
        /* toString/hashCode/equals (generated with ObjectMethods unless declared) */
        static const char *const on[3] = {"toString", "hashCode", "equals"};
        for (int k = 0; k < 3; k++) {
            if (has_method(c, nmc(on[k]), k == 2 ? 1 : 0)) continue;
            JType **ps = NULL;
            if (k == 2) { ps = jm_alloc(sizeof(JType *)); ps[0] = ty_object; }
            JMethod *m = new_method(c, nmc(on[k]), ACC_PUBLIC | ACC_FINAL, k == 0 ? ty_string : k == 1 ? &ty_int : &ty_boolean, ps, k == 2, NULL);
            Synth *s = jm_alloc(sizeof(Synth));
            s->m = m; s->kind = SY_OBJ; s->next = synths; synths = s;
        }
        for (JField *f = c->fields; f; f = f->next) {
            if (f->access & ACC_STATIC) continue;
            if (!has_method(c, f->name, 0)) {
                JMethod *m = new_method(c, f->name, ACC_PUBLIC, f->type, NULL, 0, NULL);
                Synth *s = jm_alloc(sizeof(Synth));
                s->m = m; s->kind = SY_ACCESSOR; s->f = f; s->next = synths; synths = s;
            }
        }
    }
    jc_pool = saved;
}

/* ------------------------------------------------------------------ compiling classes */

static const char *insert_syn(const char *desc, const char *syn) {
    return nmf("(%s%s", syn, desc + 1);
}

static void syn_prefix(JClass *c, char *buf, size_t cap) {
    size_t n = 0;
    buf[0] = 0;
    if (c->access & ACC_ENUM) n += (size_t)snprintf(buf + n, cap - n, "Ljava/lang/String;I");
    if (c->has_outer_this) n += (size_t)snprintf(buf + n, cap - n, "L%s;", c->outer->name);
    Local **caps = (Local **)c->captures;
    for (int i = 0; i < c->ncaptures && n < cap; i++) n += (size_t)snprintf(buf + n, cap - n, "%s", type_desc(type_erasure(caps[i]->type)));
}

const char *ctor_desc(JClass *c, JMethod *m) {
    if (!c->is_source || !m) return m ? m->desc : "()V";
    char syn[400];
    syn_prefix(c, syn, sizeof syn);
    if (!syn[0]) return m->desc;
    return insert_syn(m->desc, syn);
}

const char *anon_ctor_desc(JClass *ac) {
    char syn[400];
    syn_prefix(ac, syn, sizeof syn);
    JMethod *sm = ac->decl->u.p;
    const char *sd = "()V";
    if (sm) sd = sm->owner->is_source ? ctor_desc(sm->owner, sm) : sm->desc;
    return insert_syn(sd, syn);
}

static void fill_ctor_extra(CtorExtra *ce, JClass *c) {
    memset(ce, 0, sizeof *ce);
    if (c->access & ACC_ENUM) {
        ce->syn[ce->nsyn] = ty_string; ce->syn_names[ce->nsyn++] = NULL;
        ce->syn[ce->nsyn] = &ty_int; ce->syn_names[ce->nsyn++] = NULL;
        ce->super_kind = 1;
    }
    if (c->has_outer_this) { ce->syn[ce->nsyn] = type_class(c->outer); ce->syn_names[ce->nsyn++] = nmc("this$0"); }
    Local **caps = (Local **)c->captures;
    for (int i = 0; i < c->ncaptures && ce->nsyn < 40; i++) {
        ce->syn[ce->nsyn] = type_erasure(caps[i]->type);
        ce->syn_names[ce->nsyn++] = nmf("val$%s", caps[i]->name);
    }
}

/* instance field initialisers and initializer blocks, attributed for a constructor */
static Node *build_field_inits(JClass *c, bool is_static) {
    Node *head = NULL, **tail = &head;
    for (Node *m = c->decl->d; m; m = m->next) {
        if (m->kind == N_FIELDDECL) {
            bool st = (m->mods & ACC_STATIC) || class_is_interface(c);
            if (st != is_static) continue;
            for (Node *d = m->b; d; d = d->next) {
                if (!d->a) continue;
                Node *init = parse_expr_span(c->file, d->a->u.span);
                Node *lhs = node_new(N_NAME, d->pos);
                lhs->name = d->name;
                Node *as = node_new(N_ASSIGN, d->pos);
                as->op = TK_ASSIGN;
                as->a = lhs;
                as->b = init;
                Node *st_ = node_new(N_EXPRSTMT, d->pos);
                st_->a = as;
                /* resolve the name to this field (not a shadowing local) */
                JField *f = field_find_own(c, d->name);
                lhs->sym = f;
                attr_push_scope();
                JType *ft = f->type;
                attr_expr(init, ft);
                if (!attr_assign_ok(ft, init->type, init))
                    jc_error(init->pos, "incompatible types: %s cannot be converted to %s", type_str(init->type), type_str(ft));
                attr_pop_scope();
                lhs->op = is_static ? R_STATIC : R_FIELD;
                lhs->u.i = 0;
                lhs->type = ft;
                as->type = ft;
                *tail = st_;
                tail = &st_->next;
            }
        } else if (m->kind == N_INITBLOCK && ((m->mods & ACC_STATIC) != 0) == is_static) {
            Node *b = parse_body(c->file, m->u.span);
            attr_stmt(b);
            *tail = b;
            tail = &b->next;
        }
    }
    return head;
}

static Node *mk(int kind, uint32_t pos) { return node_new(kind, pos); }

/* body for synthesized record members */
static Node *synth_body(Synth *s, JClass *c, Node **params_out) {
    Node *b = mk(N_BLOCK, c->decl->pos);
    b->u.i = c->decl->pos;
    if (s->kind == SY_ACCESSOR) {
        Node *r = mk(N_RETURN, c->decl->pos);
        Node *f = mk(N_FIELD, c->decl->pos);
        f->a = mk(N_THIS, c->decl->pos);
        f->name = s->f->name;
        r->a = f;
        b->a = r;
        *params_out = NULL;
        return b;
    }
    /* canonical constructor: this.x = x; ... */
    Node *params = NULL, **pt = &params, **st = &b->a;
    for (Node *p = c->decl->u.p; p; p = p->next) {
        Node *np = mk(N_PARAM, p->pos);
        np->name = p->name;
        np->a = p->a;
        *pt = np;
        pt = &np->next;
        Node *f = mk(N_FIELD, p->pos);
        f->a = mk(N_THIS, p->pos);
        f->name = p->name;
        Node *v = mk(N_NAME, p->pos);
        v->name = p->name;
        Node *as = mk(N_ASSIGN, p->pos);
        as->op = TK_ASSIGN;
        as->a = f;
        as->b = v;
        Node *es = mk(N_EXPRSTMT, p->pos);
        es->a = as;
        *st = es;
        st = &es->next;
    }
    *params_out = params;
    return b;
}

static Node *ctor_field_inits(JClass *c, Func *f) {
    Func *sf = a_func;
    Scope *ss = a_scope;
    a_func = f;
    a_scope = NULL;
    attr_push_scope();
    a_scope->func = f;
    Node *inits = build_field_inits(c, false);
    a_func = sf;
    a_scope = ss;
    return inits;
}

typedef struct KeptPool { Pool *p; struct KeptPool *next; } KeptPool;

static void compile_method(ClassGen *g, JClass *c, JMethod *m, Func *parent, Scope *outer_scope, int boundary, CtorExtra *ce) {
    Node *decl = m->decl;
    if (m->access & (ACC_ABSTRACT | ACC_NATIVE)) { gen_abstract(g, m); return; }
    Pool *saved_pool = jc_pool, *saved_mpool = jc_method_pool;
    Pool *mp = pool_new();
    jc_pool = mp;
    Func *f = palloc(sizeof(Func));
    f->cls = c;
    f->m = m;
    f->parent = parent;
    f->boundary = (uint8_t)boundary;
    f->is_static = (m->access & ACC_STATIC) != 0;
    f->is_ctor = m->name[0] == '<';
    f->ret = m->ret;
    Synth *sy = NULL;
    for (Synth *s = synths; s; s = s->next) if (s->m == m) sy = s;
    Scope *ss = a_scope;
    a_scope = outer_scope;
    set_ctx(c);
    CtorExtra local_ce;
    if (f->is_ctor && !ce) { fill_ctor_extra(&local_ce, c); ce = &local_ce; }
    if (ce) ce->endpos = decl ? decl->pos : c->decl->pos;
    KeptPool *kept = NULL;
    bool streaming = decl && !sy && !(decl->flags & NF_EXPRBODY);
    if (!streaming) {
        /* synthesized / implicit / compact bodies: small, compile in one go */
        Node *body = NULL, *params = NULL;
        if (sy) body = synth_body(sy, c, &params);
        else if (decl) {
            body = parse_body(c->file, decl->u.span);
            params = decl->b;
            Synth tmp = {m, SY_CANON, NULL, NULL};
            Node *pp;
            Node *assigns = synth_body(&tmp, c, &pp);
            Node **t = &body->a;
            while (*t) t = &(*t)->next;
            *t = assigns->a;
        }
        attr_method_body(f, body, params);
        Node *inits = NULL;
        if (f->is_ctor) {
            bool explicit_this = body && body->a && body->a->kind == N_EXPRSTMT && body->a->a->kind == N_EXPLICIT_CTOR && body->a->a->op == TK_this;
            if (!explicit_this) inits = ctor_field_inits(c, f);
        }
        g_field_inits = inits;
        g_ctor_extra = ce;
        gen_method(g, m, f, body, params);
    } else {
        /* statement at a time: memory use is bounded by the largest statement */
        jc_method_pool = mp;
        Node *params = decl->b;
        BodyParser *bp = body_begin(c->file, decl->u.span);
        AttrSave sv = attr_body_begin(f, params);
        MG *mg = NULL;
        bool first = true;
        for (;;) {
            Pool *sp = pool_new();
            jc_pool = sp;
            int lc = jc_lambda_count;
            Node *st_ = body_next(bp);
            if (!st_) { pool_free(sp); jc_pool = mp; break; }
            attr_body_stmt(f, st_, first);
            if (first) {
                bool expl = f->is_ctor && st_->kind == N_EXPRSTMT && st_->a->kind == N_EXPLICIT_CTOR;
                if (f->is_ctor) {
                    Node *inits = NULL;
                    if (!(expl && st_->a->op == TK_this)) { jc_pool = mp; inits = ctor_field_inits(c, f); jc_pool = sp; }
                    g_field_inits = inits;
                    g_ctor_extra = ce;
                }
                mg = gen_begin(g, m, f, params);
                if (f->is_ctor) gen_prologue(mg, expl ? st_ : NULL);
                if (!expl) gen_body_stmt(mg, st_);
                first = false;
            } else gen_body_stmt(mg, st_);
            if (jc_lambda_count != lc) {
                KeptPool *k = pool_alloc(mp, sizeof(KeptPool));
                k->p = sp;
                k->next = kept;
                kept = k;
            } else pool_free(sp);
            jc_pool = mp;
        }
        if (!mg) {
            if (f->is_ctor) { g_field_inits = ctor_field_inits(c, f); g_ctor_extra = ce; }
            mg = gen_begin(g, m, f, params);
            if (f->is_ctor) gen_prologue(mg, NULL);
        }
        attr_body_end(sv);
        gen_finish(mg, body_end_pos(bp));
        jc_method_pool = saved_mpool;
    }
    a_scope = ss;
    g_field_inits = NULL;
    g_ctor_extra = NULL;
    gen_lambdas(g);
    for (KeptPool *k = kept; k; ) { KeptPool *n = k->next; pool_free(k->p); k = n; }
    pool_free(mp);
    jc_pool = saved_pool;
    jc_method_pool = saved_mpool;
}

static void compile_clinit(ClassGen *g, JClass *c) {
    Pool *saved_pool = jc_pool;
    jc_pool = pool_new();
    Func *f = palloc(sizeof(Func));
    f->cls = c;
    f->is_static = 1;
    JMethod *cm = palloc(sizeof(JMethod));
    cm->name = nmc("<clinit>");
    cm->owner = c;
    cm->ret = &ty_void;
    f->m = cm;
    f->ret = &ty_void;
    set_ctx(c);
    Func *sf = a_func;
    Scope *ss = a_scope;
    a_func = f;
    a_scope = NULL;
    attr_push_scope();
    a_scope->func = f;
    EnumInit ei = {0};
    if (c->access & ACC_ENUM) {
        int n = 0;
        for (Node *m = c->decl->d; m; m = m->next) if (m->kind == N_ENUMCONST) n++;
        ei.c = c;
        ei.n = n;
        ei.news = palloc(sizeof(Node *) * (size_t)(n ? n : 1));
        ei.names = palloc(sizeof(char *) * (size_t)(n ? n : 1));
        int i = 0;
        for (Node *m = c->decl->d; m; m = m->next) {
            if (m->kind != N_ENUMCONST) continue;
            Node *nw = node_new(N_NEW, m->pos);
            Node *tn = node_new(N_TYPE, m->pos);
            tn->name = c->simple;
            tn->type = type_class(c);
            nw->a = tn;
            if (m->flags & NF_PAREN) nw->b = parse_args_span(c->file, m->u.span);
            /* resolve the enum constructor directly (attr_new refuses private/abstract checks are fine) */
            JMethod *ctor = attr_find_ctor(c, nw->b, m->pos, NULL);
            nw->sym = ctor;
            nw->type = type_class(c);
            /* argument conversions use declared parameter types */
            nw->u.p = ctor->params;
            ei.news[i] = nw;
            ei.names[i] = m->name;
            i++;
        }
    }
    Node *inits = build_field_inits(c, true);
    attr_pop_scope();
    a_func = sf;
    a_scope = ss;
    bool need = inits || (c->access & ACC_ENUM);
    if (need) {
        gen_static_init(g, f, inits, (c->access & ACC_ENUM) ? gen_enum_clinit_prefix : NULL, &ei);
        gen_lambdas(g);
    }
    pool_free(jc_pool);
    jc_pool = saved_pool;
}

static void emit_fields(ClassGen *g, JClass *c) {
    for (JField *f = c->fields; f; f = f->next) gen_field(g, f);
    if (c->has_outer_this) gen_synthetic_field(g, "this$0", nmf("L%s;", c->outer->name), ACC_FINAL | ACC_SYNTHETIC);
    Local **caps = (Local **)c->captures;
    for (int i = 0; i < c->ncaptures; i++)
        gen_synthetic_field(g, nmf("val$%s", caps[i]->name), type_desc(type_erasure(caps[i]->type)), ACC_FINAL | ACC_PRIVATE | ACC_SYNTHETIC);
    if (c->access & ACC_ENUM) gen_synthetic_field(g, "$VALUES", nmf("[L%s;", c->name), ACC_PRIVATE | ACC_STATIC | ACC_FINAL | ACC_SYNTHETIC);
}

static void check_abstract_impl(JClass *c) {
    if (c->access & (ACC_ABSTRACT | ACC_INTERFACE)) return;
    /* every abstract method from supertypes must be implemented */
    JClass *stack[32];
    int sp = 0;
    if (c->super && c->super->tag == TY_CLASS) stack[sp++] = c->super->cls;
    for (int i = 0; i < c->nifaces && sp < 32; i++) stack[sp++] = c->ifaces[i]->cls;
    while (sp) {
        JClass *k = stack[--sp];
        class_resolve(k);
        if (k->is_source) enter_class_members(k); else class_abstract_members(k);
        if (k->access & (ACC_ABSTRACT | ACC_INTERFACE)) {
            for (JMethod *m = k->methods; m; m = m->next) {
                if (!(m->access & ACC_ABSTRACT)) continue;
                JMethod *impl = method_find_exact(c, m->name, m->desc);
                if (impl && !(impl->access & ACC_ABSTRACT)) continue;
                /* generic interface methods: match by name and parameter count */
                JMethod *cands[48];
                int n = methods_named(c, m->name, cands, 48);
                bool ok = false;
                for (int i = 0; i < n; i++) if (!(cands[i]->access & ACC_ABSTRACT) && cands[i]->nparams == m->nparams) ok = true;
                if (!ok) jc_error(c->decl->pos, "%s is not abstract and does not override abstract method %s in %s", c->simple[0] ? c->simple : "<anonymous class>", m->name, k->simple);
            }
            if (k->super && k->super->tag == TY_CLASS && sp < 32) stack[sp++] = k->super->cls;
            for (int i = 0; i < k->nifaces && sp < 32; i++) stack[sp++] = k->ifaces[i]->cls;
        }
    }
}

/* bridge methods: when a class implements a generic interface method with a narrower signature
 * (e.g. compareTo(Person) for Comparable<Person>.compareTo(Object)) the VM needs the erased one */
static void gen_bridges(ClassGen *g, JClass *c);

void compile_class(JClass *c) {
    enter_class_members(c);
    check_abstract_impl(c);
    ClassGen *g = cg_begin(c);
    emit_fields(g, c);
    for (JMethod *m = c->methods; m; m = m->next) {
        if ((c->access & ACC_ENUM) && !m->decl && (m->name == nmc("values") || m->name == nmc("valueOf"))) continue;
        bool obj = false;
        for (Synth *s = synths; s; s = s->next) if (s->m == m && s->kind == SY_OBJ) obj = true;
        if (obj) continue;
        compile_method(g, c, m, NULL, NULL, 0, NULL);
    }
    if (c->access & ACC_ENUM) gen_enum_methods(g, c);
    if (c->decl->op == TK_IDENT) {
        JField *fs[64];
        int n = 0;
        for (JField *f = c->fields; f && n < 64; f = f->next) if (!(f->access & ACC_STATIC)) fs[n++] = f;
        bool want[3] = {false, false, false};
        for (Synth *s = synths; s; s = s->next)
            if (s->kind == SY_OBJ && s->m->owner == c) want[s->m->name == nmc("toString") ? 0 : s->m->name == nmc("hashCode") ? 1 : 2] = true;
        gen_record_methods(g, c, fs, n, want[0], want[1], want[2]);
    }
    gen_bridges(g, c);
    compile_clinit(g, c);
    cg_end(g, opt->out_dir ? opt->out_dir : opt->dir);
}

/* ------------------------------------------------------------------ local and anonymous classes */

typedef struct Attrstate { Scope *s; Func *f; JClass *c; CompUnit *u; SrcFile *file; Pool *pool; } Attrstate;
static Attrstate save_attr(void) { Attrstate a = {a_scope, a_func, a_class, a_unit, jc_cur_file, jc_pool}; return a; }
static void restore_attr(Attrstate a) { a_scope = a.s; a_func = a.f; a_class = a.c; a_unit = a.u; jc_cur_file = a.file; jc_pool = a.pool; }

void compile_local_class(Node *cd, const char *name) {
    Pool *saved_mpool = jc_method_pool;
    jc_method_pool = NULL;
    Attrstate st = save_attr();
    JClass *outer = a_class;
    Func *encl = a_func;
    Scope *scope = a_scope;
    const char *cname;
    if (!name) cname = nmf("%s$%d", outer->name, ++outer->anon_count);
    else cname = nmf("%s$%d%s", outer->name, ++outer->anon_count, name);
    Pool *saved = jc_pool;
    jc_pool = NULL;
    JClass *c = declare_class(cd, outer, outer->unit, cname);
    jc_pool = saved;
    c->is_local = 1;
    c->has_outer_this = encl && !encl->is_static && !(c->access & (ACC_INTERFACE | ACC_ENUM)) && cd->op != TK_IDENT;
    if (cd->op == TK_enum || cd->op == TK_interface || cd->op == TK_IDENT) c->access |= ACC_STATIC;
    if (name) {
        LClass *lc = saved_mpool ? pool_alloc(saved_mpool, sizeof(LClass)) : palloc(sizeof(LClass));
        lc->name = name;
        lc->cls = c;
        lc->next = scope->lclasses;
        scope->lclasses = lc;
    }
    /* header */
    Pool *hp = jc_pool;
    jc_pool = NULL;
    if (!name) {
        /* anonymous: super type was resolved by attr_new */
        JType *st_ = cd->type;
        if (cd->c) {   /* implements interface */
            c->super = ty_object;
            c->ifaces = jm_alloc(sizeof(JType *));
            c->ifaces[0] = st_;
            c->nifaces = 1;
        } else c->super = st_;
        c->access = ACC_FINAL;
    } else {
        enter_tparams(c, cd->a);
        enter_header(c);
        a_class = outer;
        a_unit = outer->unit;
        a_func = encl;
        a_scope = scope;
    }
    jc_pool = hp;
    declare_members(cd, c, outer->unit);
    enter_class_members(c);
    if (!name) {
        Pool *pp = jc_pool;
        jc_pool = NULL;
        new_method(c, nmc("<init>"), 0, &ty_void, NULL, 0, NULL);
        jc_pool = pp;
    }
    a_class = outer;
    a_func = encl;
    a_scope = scope;
    /* phase A: attribute all method bodies (collects captured variables) */
    typedef struct PM { JMethod *m; Pool *pool; Func *f; Node *body; Node *params; Node *inits; struct PM *next; } PM;
    PM *pms = NULL, **pt = &pms;
    bool has_ctor = false;
    for (JMethod *m = c->methods; m; m = m->next) {
        if (m->name[0] == '<') has_ctor = true;
        if (m->access & (ACC_ABSTRACT | ACC_NATIVE)) continue;
        if (!m->decl && !(m->name[0] == '<')) continue;
        PM *pm = jm_alloc(sizeof(PM));
        pm->m = m;
        pm->pool = pool_new();
        jc_pool = pm->pool;
        Func *f = palloc(sizeof(Func));
        f->cls = c;
        f->m = m;
        f->parent = encl;
        f->boundary = 1;
        f->is_static = (m->access & ACC_STATIC) != 0;
        f->is_ctor = m->name[0] == '<';
        f->ret = m->ret;
        pm->f = f;
        if (m->decl) { pm->body = parse_body(c->file, m->decl->u.span); pm->params = m->decl->b; }
        a_class = c;
        a_scope = scope;
        attr_method_body(f, pm->body, pm->params);
        if (f->is_ctor) {
            bool explicit_this = pm->body && pm->body->a && pm->body->a->kind == N_EXPRSTMT && pm->body->a->a->kind == N_EXPLICIT_CTOR && pm->body->a->a->op == TK_this;
            if (!explicit_this) {
                a_func = f;
                attr_push_scope();
                a_scope->func = f;
                pm->inits = build_field_inits(c, false);
                attr_pop_scope();
                a_func = encl;
            }
        }
        a_class = outer;
        a_scope = scope;
        *pt = pm;
        pt = &pm->next;
    }
    (void)has_ctor;
    jc_pool = saved;
    restore_attr(st);
    if (c->decl->op != TK_interface) check_abstract_impl(c);
    /* phase C: generate */
    ClassGen *g = cg_begin(c);
    emit_fields(g, c);
    for (JMethod *m = c->methods; m; m = m->next)
        if (m->access & (ACC_ABSTRACT | ACC_NATIVE)) gen_abstract(g, m);
    for (PM *pm = pms; pm; pm = pm->next) {
        jc_pool = pm->pool;
        CtorExtra ce;
        fill_ctor_extra(&ce, c);
        if (!name) {
            /* anonymous class constructor: forward super constructor arguments */
            ce.super_kind = 2;
            ce.anon_super = cd->u.p;
            if (ce.anon_super) {
                const char *sd = ce.anon_super->owner->is_source ? ctor_desc(ce.anon_super->owner, ce.anon_super) : ce.anon_super->desc;
                const char *p = strchr(sd, '(') + 1;
                while (*p != ')' && ce.nsyn < 40) { ce.syn[ce.nsyn] = type_from_desc(&p); ce.syn_names[ce.nsyn++] = NULL; }
            }
        }
        ce.endpos = cd->pos;
        g_field_inits = pm->inits;
        g_ctor_extra = pm->f->is_ctor ? &ce : NULL;
        a_class = c;
        jc_cur_file = c->file;
        if (!name && pm->f->is_ctor) {
            /* synthesized constructor: super constructor parameters (synthetic prefix added by ctor_desc) */
            JMethod *sm = cd->u.p;
            pm->m->desc = sm ? (sm->owner->is_source ? ctor_desc(sm->owner, sm) : sm->desc) : nmc("()V");
        }
        gen_method(g, pm->m, pm->f, pm->body, pm->params);
        g_field_inits = NULL;
        g_ctor_extra = NULL;
        gen_lambdas(g);
        pool_free(pm->pool);
    }
    gen_bridges(g, c);
    jc_pool = saved;
    compile_clinit(g, c);
    restore_attr(st);
    cg_end(g, opt->out_dir ? opt->out_dir : opt->dir);
    while (pms) { PM *n = pms->next; jm_free(pms); pms = n; }
    restore_attr(st);
    jc_pool = saved;
    jc_method_pool = saved_mpool;
}

/* ------------------------------------------------------------------ bridges */

void gen_bridge_method(ClassGen *g, JClass *c, JMethod *target, const char *bdesc);

static bool mentions_any_tvar(JType *t) {
    if (t->tag == TY_TVAR) return true;
    if (t->tag == TY_ARRAY) return mentions_any_tvar(t->elem);
    if (t->tag == TY_CLASS && t->args) for (int i = 0; i < t->nargs; i++) if (mentions_any_tvar(t->args[i])) return true;
    return false;
}

static void gen_bridges(ClassGen *g, JClass *c) {
    if (class_is_interface(c)) return;
    const char *done[64];
    int ndone = 0;
    for (JMethod *m = c->methods; m; m = m->next) {
        if ((m->access & (ACC_STATIC | ACC_PRIVATE)) || m->name[0] == '<') continue;
        JClass *sups[34];
        int ns = 0;
        if (c->super && c->super->tag == TY_CLASS) sups[ns++] = c->super->cls;
        for (int i = 0; i < c->nifaces && ns < 34; i++) sups[ns++] = c->ifaces[i]->cls;
        for (int k = 0; k < ns; k++) {
            JMethod *cands[48];
            int n = methods_named(sups[k], m->name, cands, 48);
            for (int i = 0; i < n; i++) {
                JMethod *M = cands[i];
                if (M->nparams != m->nparams || M->desc == m->desc || (M->access & (ACC_STATIC | ACC_PRIVATE))) continue;
                bool ok = true;
                for (int a = 0; a < m->nparams && ok; a++) {
                    JType *pe = type_erasure(M->params[a]), *me = type_erasure(m->params[a]);
                    if (type_same(pe, me)) continue;
                    if (!mentions_any_tvar(M->params[a]) || !type_assignable(pe, me)) ok = false;
                }
                JType *mr = type_erasure(m->ret), *Mr = type_erasure(M->ret);
                if (ok && !type_same(mr, Mr) && !(type_is_ref(mr) && type_assignable(Mr, mr))) ok = false;
                if (!ok) continue;
                /* already present (declared or bridged)? */
                bool have = false;
                for (JMethod *x = c->methods; x; x = x->next) if (x->name == M->name && x->desc == M->desc) have = true;
                for (int d = 0; d < ndone; d++) if (done[d] == M->desc && have == false && 0) {}
                for (int d = 0; d < ndone; d++) if (done[d] == nmf("%s%s", M->name, M->desc)) have = true;
                if (have) continue;
                if (ndone < 64) done[ndone++] = nmf("%s%s", M->name, M->desc);
                gen_bridge_method(g, c, m, M->desc);
            }
        }
    }
}

/* ------------------------------------------------------------------ driver */

static void load_unit(const char *dir, const char *fname) {
    char path[300];
    snprintf(path, sizeof path, "%s/%s", dir, fname);
    int h = plat_fs_open(path, PF_READ);
    if (h < 0) jc_fatal("cannot open %s", path);
    int64_t sz = plat_fs_size(h);
    if (sz < 0 || sz > 512 * 1024) { plat_fs_close(h); jc_fatal("%s: file too large", fname); }
    SrcFile *f = jm_alloc(sizeof(SrcFile));
    f->path = nmc(path);
    f->name = nmc(fname);
    f->text = jm_alloc((size_t)sz + 1);
    f->len = (uint32_t)plat_fs_read(h, f->text, (uint32_t)sz);
    plat_fs_close(h);
    f->text[f->len] = 0;
    jc_cur_file = f;
    CompUnit *u = parse_unit(f);
    u->next = units;
    units = u;
}

static bool is_main(JMethod *m) {
    return m->name == nmc("main") && (m->access & ACC_STATIC) && m->nparams == 1 &&
           m->params[0]->tag == TY_ARRAY && is_string(m->params[0]->elem) && m->ret->tag == TY_VOID;
}

int jc_compile(JcOptions *o, const char *primary) {
    opt = o;
    o->classes_written = 0;
    o->main_class[0] = 0;
    memset(&jc_err, 0, sizeof jc_err);
    units = NULL;
    source_classes = NULL;
    synths = NULL;
    jc_pool = NULL;
    a_scope = NULL; a_func = NULL; a_class = NULL; a_unit = NULL;
    jc_cur_file = NULL;
    int start_written = cg_count_written();
    if (setjmp(jc_abort)) {
        jc_pool = NULL;
        opt = NULL;
        return 1;
    }
    jc_names_reset();
    types_reset();
    ty_object = type_class(class_need("java/lang/Object", 0));
    ty_string = type_class(class_need("java/lang/String", 0));
    /* sources: every .java file in the folder */
    int d = plat_fs_opendir(o->dir);
    if (d < 0) jc_fatal("cannot open folder %s", o->dir);
    PlatDirEntry *e = jm_alloc(sizeof(PlatDirEntry));
    char **names = NULL;
    int nn = 0;
    while (plat_fs_readdir(d, e) == 1) {
        size_t l = strlen(e->name);
        if (e->is_dir || l < 6 || strcmp(e->name + l - 5, ".java")) continue;
        names = jm_realloc(names, sizeof(char *) * (size_t)(nn + 1));
        names[nn++] = (char *)nmc(e->name);
    }
    plat_fs_closedir(d);
    jm_free(e);
    if (!nn) jc_fatal("no .java files in %s", o->dir);
    for (int i = 0; i < nn; i++) load_unit(o->dir, names[i]);
    jm_free(names);
    /* declare all classes */
    for (CompUnit *u = units; u; u = u->next) {
        for (Node *cd = u->classes; cd; cd = cd->next) {
            const char *nmx = u->package ? nmf("%s/%s", u->package, cd->name) : nmc(cd->name);
            JClass *c = declare_class(cd, NULL, u, nmx);
            c->next_source = source_classes;
            source_classes = c;
            declare_members(cd, c, u);
        }
    }
    for (JClass *c = source_classes; c; c = c->next_source) enter_tparams(c, c->decl->a);
    for (JClass *c = source_classes; c; c = c->next_source) enter_header(c);
    /* cyclic inheritance check */
    for (JClass *c = source_classes; c; c = c->next_source) {
        int n = 0;
        for (JType *s = c->super; s && s->tag == TY_CLASS && n < 100; s = s->cls->super, n++)
            if (s->cls == c) jc_error(c->decl->pos, "cyclic inheritance involving %s", c->simple);
    }
    if (o->verbose) printf("[jc] parsed+headers: used %u KB\n", (unsigned)(jm_used() / 1024));
    for (JClass *c = source_classes; c; c = c->next_source) enter_class_members(c);
    if (o->verbose) printf("[jc] members: used %u KB\n", (unsigned)(jm_used() / 1024));
    for (JClass *c = source_classes; c; c = c->next_source) {
        compile_class(c);
        extern size_t jc_stat_palloc, jc_stat_nodes, jc_stat_types, jc_stat_names, jc_stat_libscan, jc_stat_classes;
        if (o->verbose) printf("[jc]   names %u KB, libscan %u KB, lib classes %u\n", (unsigned)(jc_stat_names / 1024), (unsigned)(jc_stat_libscan / 1024), (unsigned)jc_stat_classes);
        if (o->verbose) printf("[jc] %s: used %u KB peak %u KB (palloc %u KB, %u nodes, %u types)\n", c->name, (unsigned)(jm_used() / 1024), (unsigned)(jm_peak() / 1024),
                               (unsigned)(jc_stat_palloc / 1024), (unsigned)jc_stat_nodes, (unsigned)jc_stat_types);
    }
    /* main class of the primary file */
    for (JClass *c = source_classes; c; c = c->next_source) {
        if (c->outer || (primary && strcmp(c->file->name, primary))) continue;
        for (JMethod *m = c->methods; m; m = m->next)
            if (is_main(m)) { snprintf(o->main_class, sizeof o->main_class, "%s", c->name); break; }
        if (o->main_class[0]) break;
    }
    o->classes_written = cg_count_written() - start_written;
    opt = NULL;
    return 0;
}
