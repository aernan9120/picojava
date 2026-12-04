/*
 * Attribution: name resolution, type checking, overload resolution and
 * generic type inference. Annotates the AST for the code generator:
 *   Node.type  - expression type (with generic arguments where known)
 *   Node.sym   - Local / JField / JMethod / JClass / LambdaInfo
 *   Node.op    - for names and field accesses: R_* resolution kind
 *   Node.u     - for calls: substituted parameter types (JType **)
 */
#include "jcint.h"
#include <string.h>
#include <stdio.h>

Scope   *a_scope;
Func    *a_func;
JClass  *a_class;
CompUnit *a_unit;

#define NF_GENRES 128      /* result type came from a generic type variable */
#define NF_SELFNEW 256     /* 'new' of a local class from inside itself */

typedef struct NewInfo {
    JType **ptypes;
    Node   *caps;          /* N_NAME nodes loading captured values (local/anon classes) */
    int     outer_hops;    /* how to load the outer instance (-1 = none) */
    JClass *outer_cls;
} NewInfo;

bool is_string(JType *t) { return t && t->tag == TY_CLASS && t->cls == ty_string->cls; }
bool is_object(JType *t) { return t && t->tag == TY_CLASS && t->cls == ty_object->cls; }

static JType *box_if_prim(JType *t) { return type_is_prim(t) ? type_box(t) : t; }
static JType *unboxed(JType *t) { if (type_is_prim(t)) return t; JType *u = type_unbox(t); return u ? u : t; }

JType *unary_promote(JType *t) {
    t = unboxed(t);
    if (t->tag == TY_BYTE || t->tag == TY_SHORT || t->tag == TY_CHAR) return &ty_int;
    return t;
}

JType *binary_promote(JType *a, JType *b) {
    a = unboxed(a);
    b = unboxed(b);
    if (a->tag == TY_DOUBLE || b->tag == TY_DOUBLE) return &ty_double;
    if (a->tag == TY_FLOAT || b->tag == TY_FLOAT) return &ty_float;
    if (a->tag == TY_LONG || b->tag == TY_LONG) return &ty_long;
    return &ty_int;
}

/* ------------------------------------------------------------------ scopes */

void attr_push_scope(void) {
    Scope *s = palloc(sizeof(Scope));
    s->parent = a_scope;
    s->func = a_func;
    a_scope = s;
}
void attr_pop_scope(void) { a_scope = a_scope->parent; }

Local *attr_declare_local(const char *name, JType *t, uint32_t pos) {
    for (Scope *s = a_scope; s && s->func == a_func; s = s->parent)
        for (Local *l = s->locals; l; l = l->next)
            if (l->name == name) jc_error(pos, "variable %s is already defined", name);
    Local *l;
    if (jc_method_pool) {
        l = pool_alloc(jc_method_pool, sizeof(Local));
        t = type_copy_to(t, jc_method_pool);
    } else l = palloc(sizeof(Local));
    l->name = name;
    l->type = t;
    l->owner = a_func;
    l->slot = -1;
    l->pos = pos;
    l->next = a_scope->locals;
    a_scope->locals = l;
    return l;
}

static Local *find_local(const char *name, Scope **where) {
    for (Scope *s = a_scope; s; s = s->parent) {
        for (Local *l = s->locals; l; l = l->next)
            if (l->name == name) { if (where) *where = s; return l; }
        /* leaving the scopes of a local/anonymous class method: its fields shadow outer locals */
        if (s->func && s->func->boundary && (!s->parent || s->parent->func != s->func) &&
            field_find(s->func->cls, name))
            return NULL;
    }
    return NULL;
}

static void add_capture(Func *f, Local *l) {
    for (Capture *c = f->caps; c; c = c->next) if (c->l == l) return;
    Capture *c = palloc(sizeof(Capture));
    c->l = l;
    Capture **t = &f->caps;
    while (*t) t = &(*t)->next;
    *t = c;
    f->ncaps++;
}

static void class_add_capture(JClass *k, Local *l) {
    /* captures stored as an array of Local* (in k->captures as Local**) */
    Local **arr = (Local **)k->captures;
    for (int i = 0; i < k->ncaptures; i++) if (arr[i] == l) return;
    Local **na = jm_alloc(sizeof(Local *) * (size_t)(k->ncaptures + 1));
    if (k->ncaptures) memcpy(na, arr, sizeof(Local *) * (size_t)k->ncaptures);
    na[k->ncaptures++] = l;
    k->captures = (Local *)na;
}

/* mark that the current code needs 'this' (lambdas then capture it) */
static void need_this(uint32_t pos) {
    for (Func *f = a_func; f; f = f->parent) {
        if (f->is_static) jc_error(pos, "non-static member cannot be referenced from a static context");
        if (!f->lambda) return;
        f->captures_this = 1;
    }
}

/* resolve a reference to local l from the current function */
static int ref_local(Local *l, JClass **via) {
    Func *f = a_func;
    for (; f && f != l->owner; f = f->parent) {
        if (f->boundary) {
            /* crossing a local/anonymous class: read via this.val$name of that class */
            class_add_capture(f->cls, l);
            for (Func *g = a_func; g != f; g = g->parent) if (g->lambda) g->captures_this = 1;
            if (via) *via = f->cls;
            return R_CAPFIELD;
        }
    }
    for (Func *g = a_func; g && g != l->owner; g = g->parent)
        if (g->lambda) add_capture(g, l);
    return R_LOCAL;
}

/* ------------------------------------------------------------------ types from source */

static JType *wildcard_bound(Node *t);

static JClass *find_member_class(JClass *c, const char *simple) {
    for (JClass *k = c; k; ) {
        if (k->is_source) {
            JClass *m = source_member_class(k, simple);
            if (m) return m;
        } else {
            char nb[300];
            snprintf(nb, sizeof nb, "%s$%s", k->name, simple);
            JClass *m = class_find(nb);
            if (m) return m;
        }
        /* inherited member classes */
        class_resolve(k);
        JClass *sup = k->super && k->super->tag == TY_CLASS ? k->super->cls : NULL;
        for (int i = 0; i < k->nifaces; i++) {
            if (k->ifaces[i]->tag != TY_CLASS) continue;
            JClass *m = find_member_class(k->ifaces[i]->cls, simple);
            if (m) return m;
        }
        k = sup;
    }
    return NULL;
}

/* simple class name -> class (NULL if none) */
static JClass *lookup_class_simple(const char *simple) {
    /* local classes */
    for (Scope *s = a_scope; s; s = s->parent)
        for (LClass *lc = s->lclasses; lc; lc = lc->next)
            if (lc->name == simple) return lc->cls;
    /* member classes of enclosing classes */
    for (JClass *c = a_class; c; c = c->outer) {
        if (c->simple == simple && c->is_source) return c;
        JClass *m = find_member_class(c, simple);
        if (m) return m;
    }
    if (!a_unit) return NULL;
    /* single type imports */
    for (Import *im = a_unit->imports; im; im = im->next) {
        if (im->is_static || im->on_demand) continue;
        const char *s = strrchr(im->name, '/');
        s = s ? s + 1 : im->name;
        if (!strcmp(s, simple)) {
            JClass *c = class_find(im->name);
            if (c) return c;
            /* import a.b.Outer.Inner written with dots */
            char buf[256];
            snprintf(buf, sizeof buf, "%s", im->name);
            for (char *p = buf + strlen(buf); p > buf; p--)
                if (*p == '/') { *p = '$'; if ((c = class_find(buf))) return c; }
        }
    }
    /* same package */
    char nb[300];
    if (a_unit->package) snprintf(nb, sizeof nb, "%s/%s", a_unit->package, simple);
    else snprintf(nb, sizeof nb, "%s", simple);
    JClass *c = class_find(nb);
    if (c) return c;
    /* on-demand imports and java.lang */
    for (Import *im = a_unit->imports; im; im = im->next) {
        if (im->is_static || !im->on_demand) continue;
        snprintf(nb, sizeof nb, "%s/%s", im->name, simple);
        c = class_find(nb);
        if (!c) { snprintf(nb, sizeof nb, "%s$%s", im->name, simple); c = class_find(nb); }   /* import Outer.* */
        if (c) return c;
    }
    snprintf(nb, sizeof nb, "java/lang/%s", simple);
    return class_find(nb);
}

/* qualified or simple dotted name -> class */
JType *attr_resolve_class_name(const char *name, uint32_t pos, bool soft) {
    const char *dot = strchr(name, '.');
    if (!dot) {
        JClass *c = lookup_class_simple(name);
        if (c) return type_class(c);
        if (soft) return NULL;
        jc_error(pos, "cannot find symbol: class %s", name);
    }
    /* try first component as a class, then walk member classes */
    char first[128];
    size_t l = (size_t)(dot - name);
    if (l >= sizeof first) l = sizeof first - 1;
    memcpy(first, name, l);
    first[l] = 0;
    JClass *c = lookup_class_simple(nmc(first));
    if (c) {
        const char *p = dot + 1;
        while (c && *p) {
            const char *e = strchr(p, '.');
            size_t n = e ? (size_t)(e - p) : strlen(p);
            c = find_member_class(c, nm(p, n));
            p = e ? e + 1 : p + n;
        }
        if (c) return type_class(c);
    }
    /* package qualified: a.b.C or a.b.C.D */
    char buf[256];
    snprintf(buf, sizeof buf, "%s", name);
    for (char *p = buf; *p; p++) if (*p == '.') *p = '/';
    c = class_find(buf);
    if (c) return type_class(c);
    for (char *p = buf + strlen(buf); p > buf; p--) {
        if (*p == '/') {
            *p = '$';
            if ((c = class_find(buf))) return type_class(c);
        }
    }
    if (soft) return NULL;
    jc_error(pos, "cannot find symbol: class %s", name);
}

static JType *tvar_lookup(const char *name) {
    /* method type parameters of enclosing functions, then class type parameters */
    for (Func *f = a_func; f; f = f->parent) {
        JMethod *m = f->m;
        if (m)
            for (int i = 0; i < m->ntparams; i++)
                if (m->tparams[i].name == name) {
                    JType *t = palloc(sizeof(JType));
                    t->tag = TY_TVAR;
                    t->name = name;
                    t->elem = m->tparams[i].bound;
                    return t;
                }
    }
    for (JClass *c = a_class; c; c = c->outer) {
        for (int i = 0; i < c->ntparams; i++)
            if (c->tparams[i].name == name) {
                JType *t = palloc(sizeof(JType));
                t->tag = TY_TVAR;
                t->name = name;
                t->elem = c->tparams[i].bound;
                return t;
            }
    }
    return NULL;
}

JType *attr_type(Node *t) {
    if (!t) return &ty_error;
    JType *r;
    if (t->kind == N_PRIMTYPE) {
        static JType *const prims[] = {&ty_void, &ty_boolean, &ty_byte, &ty_char, &ty_short, &ty_int, &ty_long, &ty_float, &ty_double};
        r = prims[t->op];
    } else if (t->kind == N_VAR_TYPE) {
        jc_error(t->pos, "'var' is not allowed here");
    } else {
        r = strchr(t->name, '.') ? NULL : tvar_lookup(t->name);
        if (!r) {
            r = attr_resolve_class_name(t->name, t->pos, false);
            if (t->a) {
                int n = node_count(t->a);
                JType **args = palloc(sizeof(JType *) * (size_t)n);
                int i = 0;
                for (Node *a = t->a; a; a = a->next) args[i++] = wildcard_bound(a);
                class_resolve(r->cls);
                if (r->cls->ntparams && n != r->cls->ntparams)
                    jc_error(t->pos, "wrong number of type arguments; required %d", r->cls->ntparams);
                r = type_param_class(r->cls, args, n);
            }
        }
    }
    for (int i = 0; i < (int)t->u.i; i++) r = type_array(r);
    t->type = r;
    return r;
}

static JType *wildcard_bound(Node *a) {
    if (a->kind == N_TYPE && a->name[0] == '?' && a->name[1] == 0) {
        if (!a->b) return ty_object;
        return attr_type(a->b);
    }
    JType *t = attr_type(a);
    if (type_is_prim(t)) jc_error(a->pos, "type argument cannot be primitive: %s", type_str(t));
    return t;
}

/* type of a lambda parameter / functional interface component */
JType *lambda_param_type(JType *t) {
    if (t->tag == TY_TVAR) return t->elem ? t->elem : ty_object;
    return t;
}

/* ------------------------------------------------------------------ constants */

static bool fold(Node *e, int64_t *iv, double *dv, const char **sv, uint32_t *sl, JType **ty);

void field_const(JField *f) {
    if (f->const_done) return;
    f->const_done = 1;
    if (!f->decl || !(f->access & ACC_FINAL) || !f->decl->a) return;
    if (!type_is_prim(f->type) && !is_string(f->type)) return;
    Node *init = f->decl->a;
    if (init->kind != N_SPAN) return;
    /* parse and fold the initialiser in a temporary pool */
    Pool *saved = jc_pool;
    SrcFile *sf = jc_cur_file;
    JClass *sc = a_class;
    CompUnit *su = a_unit;
    Scope *ss = a_scope;
    Func *sfn = a_func;
    jc_pool = pool_new();
    a_class = f->owner;
    a_unit = f->owner->unit;
    a_scope = NULL;
    a_func = NULL;
    Node *e = parse_expr_span(f->owner->file, init->u.span);
    int64_t iv = 0; double dv = 0; const char *s = NULL; uint32_t l = 0; JType *t = NULL;
    attr_push_scope();
    bool ok = fold(e, &iv, &dv, &s, &l, &t);
    if (ok) {
        f->has_const = 1;
        if (type_is_prim(f->type)) {
            /* convert to the field type */
            if (type_is_integral(t) || t->tag == TY_CHAR || t->tag == TY_BOOLEAN) dv = (double)iv;
            else iv = (int64_t)dv;
            switch (f->type->tag) {
            case TY_BYTE: iv = (int8_t)iv; break;
            case TY_SHORT: iv = (int16_t)iv; break;
            case TY_CHAR: iv = (uint16_t)iv; break;
            case TY_INT: iv = (int32_t)iv; break;
            case TY_FLOAT: dv = (float)dv; break;
            }
            f->cival = iv;
            f->cdval = dv;
        } else if (s) {
            char *c = jm_alloc(l + 1);
            memcpy(c, s, l);
            f->csval = c;
            f->cslen = l;
        } else f->has_const = 0;
    }
    pool_free(jc_pool);
    jc_pool = saved;
    jc_cur_file = sf;
    a_class = sc;
    a_unit = su;
    a_scope = ss;
    a_func = sfn;
}

static JField *resolve_field_name(const char *name, uint32_t pos, int *hops, JClass **where);

/* constant folding of compile-time constant expressions */
static bool fold(Node *e, int64_t *iv, double *dv, const char **sv, uint32_t *sl, JType **ty) {
    switch (e->kind) {
    case N_LITERAL:
        switch (e->op) {
        case TY_INT: *ty = &ty_int; *iv = e->u.i; return true;
        case TY_LONG: *ty = &ty_long; *iv = e->u.i; return true;
        case TY_CHAR: *ty = &ty_char; *iv = e->u.i; return true;
        case TY_BOOLEAN: *ty = &ty_boolean; *iv = e->u.i; return true;
        case TY_FLOAT: *ty = &ty_float; *dv = e->u.d; return true;
        case TY_DOUBLE: *ty = &ty_double; *dv = e->u.d; return true;
        case TY_CLASS: *ty = ty_string; *sv = e->u.str.s; *sl = e->u.str.n; return true;
        }
        return false;
    case N_NAME: case N_FIELD: {
        JField *f = NULL;
        if (e->kind == N_NAME) {
            Local *l = find_local(e->name, NULL);
            if (l) {
                if (!l->has_const) return false;
                *ty = l->type;
                *iv = l->cival;
                return true;
            }
            int hops;
            JClass *w;
            f = resolve_field_name(e->name, e->pos, &hops, &w);
        } else {
            /* Class.CONST or a.b.Class.CONST */
            char buf[256];
            Node *x = e->a;
            const char *parts[16];
            int np = 0;
            while (x->kind == N_FIELD && np < 15) { parts[np++] = x->name; x = x->a; }
            if (x->kind != N_NAME) return false;
            parts[np++] = x->name;
            size_t n = 0;
            for (int i = np - 1; i >= 0; i--) n += (size_t)snprintf(buf + n, sizeof buf - n, "%s%s", n ? "." : "", parts[i]);
            if (find_local(x->name, NULL)) return false;
            JType *ct = attr_resolve_class_name(buf, e->pos, true);
            if (!ct) return false;
            f = field_find(ct->cls, e->name);
        }
        if (!f || !(f->access & ACC_STATIC) || !(f->access & ACC_FINAL)) {
            if (!f || !(f->access & ACC_FINAL)) return false;
        }
        field_const(f);
        if (!f->has_const) return false;
        *ty = f->type;
        if (f->csval || is_string(f->type)) { if (!f->csval) return false; *sv = f->csval; *sl = f->cslen; return true; }
        if (f->type->tag == TY_FLOAT || f->type->tag == TY_DOUBLE) *dv = f->cdval; else *iv = f->cival;
        return true;
    }
    case N_UNARY: {
        if (e->op == TK_INC || e->op == TK_DEC) return false;
        if (!fold(e->a, iv, dv, sv, sl, ty)) return false;
        bool fl = (*ty)->tag == TY_FLOAT || (*ty)->tag == TY_DOUBLE;
        switch (e->op) {
        case TK_MINUS: if (fl) *dv = -*dv; else *iv = -*iv; break;
        case TK_TILDE: *iv = ~*iv; break;
        case TK_NOT: *iv = !*iv; return true;
        case TK_PLUS: break;
        }
        if (!fl) { *ty = unary_promote(*ty); if ((*ty)->tag == TY_INT) *iv = (int32_t)*iv; }
        return true;
    }
    case N_CAST: {
        if (!fold(e->b, iv, dv, sv, sl, ty)) return false;
        JType *t = attr_type(e->a);
        if (is_string(t) && *sv) { *ty = t; return true; }
        if (!type_is_prim(t) || !type_is_prim(*ty)) return false;
        bool fl = (*ty)->tag == TY_FLOAT || (*ty)->tag == TY_DOUBLE;
        if (fl && t->tag != TY_FLOAT && t->tag != TY_DOUBLE) *iv = (int64_t)*dv;
        if (!fl && (t->tag == TY_FLOAT || t->tag == TY_DOUBLE)) *dv = (double)*iv;
        switch (t->tag) {
        case TY_BYTE: *iv = (int8_t)*iv; break;
        case TY_SHORT: *iv = (int16_t)*iv; break;
        case TY_CHAR: *iv = (uint16_t)*iv; break;
        case TY_INT: *iv = (int32_t)*iv; break;
        case TY_FLOAT: *dv = (float)*dv; break;
        }
        *ty = t;
        return true;
    }
    case N_BINARY: {
        int64_t ai = 0, bi = 0; double ad = 0, bd = 0; const char *as = NULL, *bs = NULL; uint32_t al = 0, bl = 0;
        JType *at = NULL, *bt = NULL;
        if (!fold(e->a, &ai, &ad, &as, &al, &at) || !fold(e->b, &bi, &bd, &bs, &bl, &bt)) return false;
        if (e->op == TK_PLUS && (is_string(at) || is_string(bt))) {
            char tmp[2][48];
            const char *s[2] = {as, bs};
            uint32_t l[2] = {al, bl};
            JType *tt[2] = {at, bt};
            int64_t ii[2] = {ai, bi};
            for (int k = 0; k < 2; k++) {
                if (is_string(tt[k])) continue;
                switch (tt[k]->tag) {
                case TY_CHAR: tmp[k][0] = (char)ii[k]; l[k] = 1; break;   /* ASCII only */
                case TY_BOOLEAN: l[k] = (uint32_t)snprintf(tmp[k], 48, "%s", ii[k] ? "true" : "false"); break;
                case TY_FLOAT: case TY_DOUBLE: return false;   /* Java's double formatting: leave to runtime */
                default: l[k] = (uint32_t)snprintf(tmp[k], 48, "%lld", (long long)ii[k]); break;
                }
                s[k] = tmp[k];
            }
            char *r = palloc(l[0] + l[1] + 1);
            memcpy(r, s[0], l[0]);
            memcpy(r + l[0], s[1], l[1]);
            *sv = r;
            *sl = l[0] + l[1];
            *ty = ty_string;
            return true;
        }
        if (is_string(at) || is_string(bt)) {
            if ((e->op == TK_EQ || e->op == TK_NE) && is_string(at) && is_string(bt)) return false;
            return false;
        }
        if (at->tag == TY_BOOLEAN && bt->tag == TY_BOOLEAN) {
            *ty = &ty_boolean;
            switch (e->op) {
            case TK_ANDAND: case TK_AMP: *iv = ai && bi; return true;
            case TK_OROR: case TK_BAR: *iv = ai || bi; return true;
            case TK_CARET: *iv = (ai != 0) ^ (bi != 0); return true;
            case TK_EQ: *iv = ai == bi; return true;
            case TK_NE: *iv = ai != bi; return true;
            }
            return false;
        }
        JType *pt = (e->op == TK_SHL || e->op == TK_SHR || e->op == TK_USHR) ? unary_promote(at) : binary_promote(at, bt);
        bool fl = pt->tag == TY_FLOAT || pt->tag == TY_DOUBLE;
        if (fl) {
            double x = (at->tag == TY_FLOAT || at->tag == TY_DOUBLE) ? ad : (double)ai;
            double y = (bt->tag == TY_FLOAT || bt->tag == TY_DOUBLE) ? bd : (double)bi;
            *ty = pt;
            switch (e->op) {
            case TK_PLUS: *dv = x + y; break;
            case TK_MINUS: *dv = x - y; break;
            case TK_STAR: *dv = x * y; break;
            case TK_SLASH: *dv = x / y; break;
            case TK_LT: *ty = &ty_boolean; *iv = x < y; return true;
            case TK_GT: *ty = &ty_boolean; *iv = x > y; return true;
            case TK_LE: *ty = &ty_boolean; *iv = x <= y; return true;
            case TK_GE: *ty = &ty_boolean; *iv = x >= y; return true;
            case TK_EQ: *ty = &ty_boolean; *iv = x == y; return true;
            case TK_NE: *ty = &ty_boolean; *iv = x != y; return true;
            default: return false;
            }
            if (pt->tag == TY_FLOAT) *dv = (float)*dv;
            return true;
        }
        int64_t x = ai, y = bi, r;
        bool is32 = pt->tag == TY_INT;
        *ty = pt;
        switch (e->op) {
        case TK_PLUS: r = x + y; break;
        case TK_MINUS: r = x - y; break;
        case TK_STAR: r = x * y; break;
        case TK_SLASH: if (!y) return false; r = is32 ? (int64_t)((int32_t)x / (int32_t)y) : x / y; break;
        case TK_PERCENT: if (!y) return false; r = is32 ? (int64_t)((int32_t)x % (int32_t)y) : x % y; break;
        case TK_AMP: r = x & y; break;
        case TK_BAR: r = x | y; break;
        case TK_CARET: r = x ^ y; break;
        case TK_SHL: r = is32 ? (int64_t)(int32_t)((uint32_t)x << (y & 31)) : (int64_t)((uint64_t)x << (y & 63)); break;
        case TK_SHR: r = is32 ? (int64_t)((int32_t)x >> (y & 31)) : x >> (y & 63); break;
        case TK_USHR: r = is32 ? (int64_t)(int32_t)((uint32_t)x >> (y & 31)) : (int64_t)((uint64_t)x >> (y & 63)); break;
        case TK_LT: *ty = &ty_boolean; *iv = x < y; return true;
        case TK_GT: *ty = &ty_boolean; *iv = x > y; return true;
        case TK_LE: *ty = &ty_boolean; *iv = x <= y; return true;
        case TK_GE: *ty = &ty_boolean; *iv = x >= y; return true;
        case TK_EQ: *ty = &ty_boolean; *iv = x == y; return true;
        case TK_NE: *ty = &ty_boolean; *iv = x != y; return true;
        default: return false;
        }
        *iv = is32 ? (int64_t)(int32_t)r : r;
        return true;
    }
    case N_COND: {
        int64_t ci; double cd; const char *cs = NULL; uint32_t cl; JType *ct;
        if (!fold(e->a, &ci, &cd, &cs, &cl, &ct)) return false;
        return fold(ci ? e->b : e->c, iv, dv, sv, sl, ty);
    }
    default:
        return false;
    }
}

bool attr_const(Node *e, int64_t *iv, double *dv, const char **sv, uint32_t *sl, JType **ty) {
    *iv = 0; *dv = 0; *sv = NULL; *sl = 0; *ty = NULL;
    return fold(e, iv, dv, sv, sl, ty);
}

/* ------------------------------------------------------------------ assignment conversion */

static bool int_const_fits(Node *e, JType *to) {
    int64_t iv; double dv; const char *sv; uint32_t sl; JType *t;
    if (!attr_const(e, &iv, &dv, &sv, &sl, &t)) return false;
    if (!t || !(t->tag == TY_INT || t->tag == TY_CHAR || t->tag == TY_SHORT || t->tag == TY_BYTE)) return false;
    switch (to->tag) {
    case TY_BYTE: return iv >= -128 && iv <= 127;
    case TY_SHORT: return iv >= -32768 && iv <= 32767;
    case TY_CHAR: return iv >= 0 && iv <= 65535;
    }
    return false;
}

bool attr_assign_ok(JType *to, JType *from, Node *e) {
    if (to->tag == TY_ERROR || from->tag == TY_ERROR) return true;
    if (from->tag == TY_VOID) return false;
    if (type_assignable(to, from)) return true;
    if (type_is_prim(to) && type_is_prim(from) && e && int_const_fits(e, to)) return true;
    /* boxing */
    if (type_is_prim(from) && type_is_ref(to)) {
        JType *b = type_box(from);
        if (type_assignable(to, b)) return true;
        /* Byte b = 1; Character c = 'x'; */
        JType *u = type_unbox(to);
        if (u && e && (u->tag == TY_BYTE || u->tag == TY_SHORT || u->tag == TY_CHAR) && int_const_fits(e, u)) return true;
        return false;
    }
    /* unboxing */
    if (type_is_ref(from) && type_is_prim(to)) {
        JType *u = type_unbox(from);
        if (u) return type_assignable(to, u);
        /* generic result typed as Object/T: allow (checked at run time) */
        if (e && (e->flags & NF_GENRES)) return true;
        return false;
    }
    /* generic leniency: value produced through a type variable */
    if (e && (e->flags & NF_GENRES) && type_is_ref(to) && type_is_ref(from)) return true;
    if (to->tag == TY_TVAR && type_is_ref(from)) return true;
    return false;
}

static void check_assign(JType *to, Node *e, uint32_t pos) {
    if (!attr_assign_ok(to, e->type, e) && type_is_numeric(to) && type_is_numeric(unboxed(e->type)))
        jc_error(pos, "incompatible types: possible lossy conversion from %s to %s", type_str(e->type), type_str(to));
    if (!attr_assign_ok(to, e->type, e))
        jc_error(pos, "incompatible types: %s cannot be converted to %s", type_str(e->type), type_str(to));
}

/* ------------------------------------------------------------------ fields & methods by simple name */

/* find a field visible by simple name: current class (and supertypes), then outer classes */
static JField *resolve_field_name(const char *name, uint32_t pos, int *hops, JClass **where) {
    int h = 0;
    for (JClass *c = a_class; c; c = c->outer, h++) {
        JField *f = field_find(c, name);
        if (f) { *hops = h; *where = c; return f; }
        if (c->is_local || !c->has_outer_this) {
            /* static nested / local class: outer instance chain stops, statics still visible */
        }
    }
    /* static imports */
    if (a_unit) {
        for (Import *im = a_unit->imports; im; im = im->next) {
            if (!im->is_static) continue;
            if (im->on_demand || im->member == name) {
                JClass *c = class_find(im->name);
                if (!c) continue;
                JField *f = field_find(c, name);
                if (f && (f->access & ACC_STATIC)) { *hops = -1; *where = c; return f; }
            }
        }
    }
    (void)pos;
    return NULL;
}

/* number of this$0 hops from a_class to an enclosing class 'target' (instance access) */
static int outer_hops(JClass *target, uint32_t pos) {
    int h = 0;
    for (JClass *c = a_class; c; c = c->outer, h++) {
        if (c == target || type_is_subclass(c, target)) return h;
        if (!c->has_outer_this) jc_error(pos, "no enclosing instance of %s in scope", target->simple);
    }
    jc_error(pos, "no enclosing instance of %s in scope", target->simple);
}

/* ------------------------------------------------------------------ expressions */

static JType *attr_lambda(Node *e, JType *target);
static JType *attr_mref(Node *e, JType *target);
static JType *attr_call(Node *e, JType *expected);
static JType *attr_new(Node *e, JType *expected);

static bool is_poly(Node *e) {
    if (e->kind == N_LAMBDA || e->kind == N_METHODREF) return true;
    if (e->kind == N_COND) return is_poly(e->b) || is_poly(e->c);
    return false;
}

/* expression that may also name a type or package (for qualified access) */
static JType *attr_qualifier(Node *e, int *kind) {
    if (e->kind == N_NAME) {
        Local *l = find_local(e->name, NULL);
        int hops; JClass *w;
        if (!l && !resolve_field_name(e->name, e->pos, &hops, &w)) {
            JType *t = tvar_lookup(e->name) ? NULL : attr_resolve_class_name(e->name, e->pos, true);
            if (t) { *kind = R_TYPE; e->op = R_TYPE; e->type = t; return t; }
            *kind = R_PACKAGE;
            e->op = R_PACKAGE;
            e->sym = (void *)e->name;
            return NULL;
        }
    } else if (e->kind == N_FIELD) {
        int k;
        JType *q = attr_qualifier(e->a, &k);
        if (k == R_PACKAGE) {
            const char *pkg = e->a->sym;
            char buf[256];
            snprintf(buf, sizeof buf, "%s/%s", pkg, e->name);
            for (char *p = buf; *p; p++) if (*p == '.') *p = '/';
            JClass *c = class_find(buf);
            if (c) { *kind = R_TYPE; e->op = R_TYPE; e->type = type_class(c); return e->type; }
            *kind = R_PACKAGE;
            e->op = R_PACKAGE;
            e->sym = (void *)nmc(buf);
            return NULL;
        }
        if (k == R_TYPE) {
            JField *f = field_find(q->cls, e->name);
            if (!f) {
                JClass *m = find_member_class(q->cls, e->name);
                if (m) { *kind = R_TYPE; e->op = R_TYPE; e->type = type_class(m); return e->type; }
            }
        }
        /* otherwise an ordinary expression: reuse the evaluated qualifier */
        *kind = R_NONE;
        JType *t = attr_expr(e, NULL);
        return t;
    }
    *kind = R_NONE;
    return attr_expr(e, NULL);
}

static JType *attr_name(Node *e) {
    Scope *sc;
    Local *l = find_local(e->name, &sc);
    if (l) {
        JClass *via = NULL;
        e->op = (uint8_t)ref_local(l, &via);
        e->sym = l;
        if (via) e->u.cls = via;
        return l->type;
    }
    int hops;
    JClass *where;
    JField *f = resolve_field_name(e->name, e->pos, &hops, &where);
    if (f) {
        e->sym = f;
        if (f->access & ACC_STATIC) { e->op = R_STATIC; return f->type; }
        e->op = R_FIELD;
        e->u.i = outer_hops(where, e->pos);
        need_this(e->pos);
        return f->type;
    }
    if (tvar_lookup(e->name) || attr_resolve_class_name(e->name, e->pos, true))
        jc_error(e->pos, "%s is a type, not a variable", e->name);
    jc_error(e->pos, "cannot find symbol: variable %s", e->name);
}

static JType *attr_field(Node *e) {
    int k;
    JType *q = attr_qualifier(e->a, &k);
    if (k == R_PACKAGE) jc_error(e->pos, "cannot find symbol: %s", e->name);
    if (k == R_TYPE) {
        JField *f = field_find(q->cls, e->name);
        if (!f) {
            if (!strcmp(e->name, "length")) jc_error(e->pos, "cannot find symbol: length");
            jc_error(e->pos, "cannot find symbol: variable %s in class %s", e->name, q->cls->simple);
        }
        if (!(f->access & ACC_STATIC)) jc_error(e->pos, "non-static variable %s cannot be referenced from a static context", e->name);
        e->sym = f;
        e->op = R_STATIC;
        return f->type;
    }
    if (q->tag == TY_ARRAY) {
        if (strcmp(e->name, "length")) jc_error(e->pos, "cannot find symbol: %s", e->name);
        e->op = R_LENGTH;
        return &ty_int;
    }
    if (q->tag == TY_TVAR) q = q->elem ? q->elem : ty_object;
    if (q->tag != TY_CLASS) jc_error(e->pos, "%s cannot be dereferenced", type_str(q));
    JField *f = field_find(q->cls, e->name);
    if (!f) jc_error(e->pos, "cannot find symbol: variable %s in %s", e->name, type_str(q));
    e->sym = f;
    if (f->access & ACC_STATIC) { e->op = R_STATIC; return f->type; }
    e->op = R_FIELD;
    bool self = e->a->kind == N_THIS && !e->a->a;
    JType *t = self ? f->type : type_member(q, f->owner, f->type);
    if (t != f->type && f->type->tag == TY_TVAR) e->flags |= NF_GENRES;
    return t;
}

static bool is_lvalue(Node *e) {
    return e->kind == N_NAME || (e->kind == N_FIELD && e->op != R_LENGTH) || e->kind == N_INDEX;
}

static void check_lvalue(Node *e) {
    if (!is_lvalue(e)) jc_error(e->pos, "unexpected type: variable required");
    if (e->kind == N_NAME && (e->op == R_LOCAL || e->op == R_CAPFIELD)) {
        Local *l = e->sym;
        if (l->owner != a_func || e->op == R_CAPFIELD)
            jc_error(e->pos, "local variables referenced from %s must be final or effectively final",
                     e->op == R_CAPFIELD ? "an inner class" : "a lambda expression");
        if (l->is_final) jc_error(e->pos, "cannot assign a value to final variable %s", l->name);
    }
}

static JType *attr_binary(Node *e) {
    int op = e->op;
    JType *a = attr_expr(e->a, NULL);
    JType *b = attr_expr(e->b, NULL);
    if (a->tag == TY_VOID || b->tag == TY_VOID) jc_error(e->pos, "'void' type not allowed here");
    switch (op) {
    case TK_PLUS:
        if (is_string(a) || is_string(b)) return ty_string;
        /* fall through */
    case TK_MINUS: case TK_STAR: case TK_SLASH: case TK_PERCENT:
        if (!type_is_numeric(unboxed(a)) || !type_is_numeric(unboxed(b)))
            jc_error(e->pos, "bad operand types for binary operator '%s': %s and %s", tok_name(op), type_str(a), type_str(b));
        return binary_promote(a, b);
    case TK_SHL: case TK_SHR: case TK_USHR:
        if (!type_is_integral(unboxed(a)) || !type_is_integral(unboxed(b)))
            jc_error(e->pos, "bad operand types for binary operator '%s'", tok_name(op));
        return unary_promote(a);
    case TK_LT: case TK_GT: case TK_LE: case TK_GE:
        if (!type_is_numeric(unboxed(a)) || !type_is_numeric(unboxed(b)))
            jc_error(e->pos, "bad operand types for binary operator '%s': %s and %s", tok_name(op), type_str(a), type_str(b));
        return &ty_boolean;
    case TK_EQ: case TK_NE: {
        JType *ua = unboxed(a), *ub = unboxed(b);
        if ((type_is_prim(a) || type_is_prim(b)) && type_is_numeric(ua) && type_is_numeric(ub)) return &ty_boolean;
        if ((type_is_prim(a) || type_is_prim(b)) && ua->tag == TY_BOOLEAN && ub->tag == TY_BOOLEAN) return &ty_boolean;
        if (type_is_ref(a) && type_is_ref(b)) return &ty_boolean;
        jc_error(e->pos, "incomparable types: %s and %s", type_str(a), type_str(b));
    }
    case TK_ANDAND: case TK_OROR:
        if (unboxed(a)->tag != TY_BOOLEAN || unboxed(b)->tag != TY_BOOLEAN)
            jc_error(e->pos, "bad operand types for binary operator '%s'", tok_name(op));
        return &ty_boolean;
    case TK_AMP: case TK_BAR: case TK_CARET:
        if (unboxed(a)->tag == TY_BOOLEAN && unboxed(b)->tag == TY_BOOLEAN) return &ty_boolean;
        if (!type_is_integral(unboxed(a)) || !type_is_integral(unboxed(b)))
            jc_error(e->pos, "bad operand types for binary operator '%s'", tok_name(op));
        return binary_promote(a, b);
    }
    jc_error(e->pos, "unsupported operator");
}

static JType *lub(JType *a, JType *b) {
    if (a->tag == TY_NULL) return b;
    if (b->tag == TY_NULL) return a;
    if (type_assignable(a, b)) return a;
    if (type_assignable(b, a)) return b;
    if (a->tag == TY_CLASS && b->tag == TY_CLASS) {
        for (JType *s = a; s && s->tag == TY_CLASS; ) {
            class_resolve(s->cls);
            if (type_is_subclass(b->cls, s->cls)) return type_erasure(s);
            s = s->cls->super;
        }
    }
    return ty_object;
}

static JType *attr_cond(Node *e, JType *expected) {
    JType *c = attr_expr(e->a, &ty_boolean);
    if (unboxed(c)->tag != TY_BOOLEAN) jc_error(e->a->pos, "incompatible types: %s cannot be converted to boolean", type_str(c));
    JType *exp = expected && expected->tag != TY_VOID ? expected : NULL;
    JType *a = attr_expr(e->b, exp);
    JType *b = attr_expr(e->c, exp);
    if (a->tag == TY_VOID || b->tag == TY_VOID) jc_error(e->pos, "'void' type not allowed here");
    if (exp && (is_poly(e->b) || is_poly(e->c))) return exp;
    JType *ua = unboxed(a), *ub = unboxed(b);
    if (type_is_numeric(ua) && type_is_numeric(ub) && (type_is_prim(a) || type_is_prim(b))) {
        if (ua->tag == ub->tag) return ua;
        /* constant int fits in the other narrow type */
        if ((ua->tag == TY_CHAR || ua->tag == TY_BYTE || ua->tag == TY_SHORT) && int_const_fits(e->c, ua)) return ua;
        if ((ub->tag == TY_CHAR || ub->tag == TY_BYTE || ub->tag == TY_SHORT) && int_const_fits(e->b, ub)) return ub;
        return binary_promote(ua, ub);
    }
    if (type_is_numeric(ua) && type_is_numeric(ub) && type_unbox(a) && type_unbox(b) && ua->tag != ub->tag)
        return binary_promote(ua, ub);
    if (ua->tag == TY_BOOLEAN && ub->tag == TY_BOOLEAN && (type_is_prim(a) || type_is_prim(b))) return &ty_boolean;
    if (exp && type_is_ref(exp)) return exp;
    if (type_is_prim(a) && b->tag == TY_NULL) return type_box(a);
    if (type_is_prim(b) && a->tag == TY_NULL) return type_box(b);
    return lub(box_if_prim(a), box_if_prim(b));
}

static JType *attr_unary(Node *e) {
    JType *t = attr_expr(e->a, NULL);
    switch (e->op) {
    case TK_INC: case TK_DEC:
        check_lvalue(e->a);
        if (!type_is_numeric(unboxed(t))) jc_error(e->pos, "bad operand type %s for unary operator '%s'", type_str(t), tok_name(e->op));
        return t;
    case TK_PLUS: case TK_MINUS:
        if (!type_is_numeric(unboxed(t))) jc_error(e->pos, "bad operand type %s for unary operator '%s'", type_str(t), tok_name(e->op));
        return unary_promote(t);
    case TK_TILDE:
        if (!type_is_integral(unboxed(t))) jc_error(e->pos, "bad operand type %s for unary operator '~'", type_str(t));
        return unary_promote(t);
    case TK_NOT:
        if (unboxed(t)->tag != TY_BOOLEAN) jc_error(e->pos, "bad operand type %s for unary operator '!'", type_str(t));
        return &ty_boolean;
    }
    jc_error(e->pos, "bad unary operator");
}

static JType *attr_assign(Node *e) {
    JType *l = attr_expr(e->a, NULL);
    check_lvalue(e->a);
    if (e->op == TK_ASSIGN) {
        JType *r = attr_expr(e->b, l);
        (void)r;
        check_assign(l, e->b, e->b->pos);
        return l;
    }
    JType *r = attr_expr(e->b, NULL);
    if (e->op == TK_PLUSEQ && is_string(l)) return l;
    JType *ul = unboxed(l), *ur = unboxed(r);
    switch (e->op) {
    case TK_SHLEQ: case TK_SHREQ: case TK_USHREQ:
        if (!type_is_integral(ul) || !type_is_integral(ur)) goto bad;
        break;
    case TK_AMPEQ: case TK_BAREQ: case TK_CARETEQ:
        if (ul->tag == TY_BOOLEAN && ur->tag == TY_BOOLEAN) break;
        if (!type_is_integral(ul) || !type_is_integral(ur)) goto bad;
        break;
    default:
        if (!type_is_numeric(ul) || !type_is_numeric(ur)) goto bad;
    }
    return l;
bad:
    jc_error(e->pos, "bad operand types for '%s': %s and %s", tok_name(e->op), type_str(l), type_str(r));
}

static JType *attr_cast(Node *e) {
    JType *t = attr_type(e->a);
    JType *s = attr_expr(e->b, t);
    if (t->tag == TY_VOID) jc_error(e->pos, "illegal cast to void");
    if (type_is_prim(t) && type_is_prim(s)) {
        if ((t->tag == TY_BOOLEAN) != (s->tag == TY_BOOLEAN)) goto bad;
        return t;
    }
    if (type_is_prim(t)) {   /* unboxing cast */
        JType *u = type_unbox(s);
        if (u && (u->tag == t->tag || type_assignable(t, u))) return t;
        if (is_object(s) || s->tag == TY_TVAR || (s->tag == TY_CLASS && (!strcmp(s->cls->name, "java/lang/Number") || !strcmp(s->cls->name, "java/lang/Comparable")))) return t;
        goto bad;
    }
    if (type_is_prim(s)) {   /* boxing cast */
        if (type_assignable(t, type_box(s))) return t;
        goto bad;
    }
    return t;
bad:
    jc_error(e->pos, "incompatible types: %s cannot be converted to %s", type_str(s), type_str(t));
}

static JType *attr_newarray(Node *e, JType *expected) {
    JType *elem = e->a ? attr_type(e->a) : NULL;
    int dims = node_count(e->b) + (int)e->u.i;
    for (Node *d = e->b; d; d = d->next) {
        JType *t = attr_expr(d, &ty_int);
        if (unary_promote(t)->tag != TY_INT) jc_error(d->pos, "incompatible types: %s cannot be converted to int", type_str(t));
    }
    JType *t = elem;
    if (!t) t = expected;
    else for (int i = 0; i < dims; i++) t = type_array(t);
    if (e->c) {
        /* initializer */
        if (!t || t->tag != TY_ARRAY) jc_error(e->pos, "illegal initializer");
        JType *et = t->elem;
        for (Node *x = e->c->a; x; x = x->next) {
            if (x->kind == N_ARRAYINIT && et->tag != TY_ARRAY) jc_error(x->pos, "illegal initializer for %s", type_str(et));
            attr_expr(x, et);
            check_assign(et, x, x->pos);
        }
        e->c->type = t;
    }
    return t;
}

JType *attr_expr(Node *e, JType *expected) {
    JType *t;
    switch (e->kind) {
    case N_LITERAL:
        switch (e->op) {
        case TY_INT: t = &ty_int; break;
        case TY_LONG: t = &ty_long; break;
        case TY_FLOAT: t = &ty_float; break;
        case TY_DOUBLE: t = &ty_double; break;
        case TY_CHAR: t = &ty_char; break;
        case TY_BOOLEAN: t = &ty_boolean; break;
        case TY_NULL: t = &ty_null; break;
        default: t = ty_string; break;
        }
        break;
    case N_NAME: t = attr_name(e); break;
    case N_FIELD: t = attr_field(e); break;
    case N_CALL: t = attr_call(e, expected); break;
    case N_NEW: t = attr_new(e, expected); break;
    case N_NEWARRAY: t = attr_newarray(e, expected); break;
    case N_ARRAYINIT: {
        if (!expected || expected->tag != TY_ARRAY) jc_error(e->pos, "array initializer needs an explicit array type");
        /* convert to new T[]{...} */
        Node *init = node_new(N_ARRAYINIT, e->pos);
        init->a = e->a;
        e->kind = N_NEWARRAY;
        e->a = NULL;
        e->b = NULL;
        e->u.i = 0;
        e->c = init;
        t = attr_newarray(e, expected);
        break;
    }
    case N_INDEX: {
        JType *a = attr_expr(e->a, NULL);
        JType *i = attr_expr(e->b, &ty_int);
        if (a->tag != TY_ARRAY) jc_error(e->pos, "array required, but %s found", type_str(a));
        if (unary_promote(i)->tag != TY_INT) jc_error(e->b->pos, "incompatible types: %s cannot be converted to int", type_str(i));
        t = a->elem;
        break;
    }
    case N_UNARY: t = attr_unary(e); break;
    case N_BINARY: t = attr_binary(e); break;
    case N_ASSIGN: t = attr_assign(e); break;
    case N_COND: t = attr_cond(e, expected); break;
    case N_CAST: t = attr_cast(e); break;
    case N_INSTANCEOF: {
        JType *s = attr_expr(e->a, NULL);
        JType *ty = attr_type(e->b);
        if (type_is_prim(s) || type_is_prim(ty)) jc_error(e->pos, "unexpected type for instanceof");
        if (e->name) {
            Local *l;
            /* pattern variables may be re-declared in sibling conditions */
            Local **pp = &a_scope->locals;
            while (*pp && (*pp)->name != e->name) pp = &(*pp)->next;
            if (*pp) *pp = (*pp)->next;
            l = attr_declare_local(e->name, ty, e->pos);
            e->sym = l;
        }
        t = &ty_boolean;
        break;
    }
    case N_THIS:
        if (e->a) {
            JType *q = attr_type(e->a);
            e->u.i = outer_hops(q->cls, e->pos);
            need_this(e->pos);
            t = type_class(q->cls);
        } else {
            need_this(e->pos);
            e->u.i = 0;
            t = type_class(a_class);
        }
        break;
    case N_SUPER:
        jc_error(e->pos, "'super' must be followed by a method call or field access");
    case N_CLASSLIT: {
        JType *ct = attr_type(e->a);
        JType **args = palloc(sizeof(JType *));
        args[0] = ct->tag == TY_VOID ? type_class(class_need("java/lang/Void", e->pos)) : box_if_prim(ct);
        t = type_param_class(class_need("java/lang/Class", e->pos), args, 1);
        break;
    }
    case N_LAMBDA:
        t = attr_lambda(e, expected);
        break;
    case N_METHODREF:
        t = attr_mref(e, expected);
        break;
    case N_SWITCHEXPR: {
        extern JType *attr_switch(Node *s, bool is_expr, JType *expected);
        t = attr_switch(e, true, expected);
        break;
    }
    case N_EXPLICIT_CTOR:
        jc_error(e->pos, "call to %s must be first statement in constructor", e->op == TK_this ? "this" : "super");
    case N_TYPE: case N_PRIMTYPE:
        jc_error(e->pos, "illegal start of expression");
    default:
        jc_error(e->pos, "unsupported expression");
    }
    e->type = t;
    return t;
}

/* ------------------------------------------------------------------ method resolution */

#define MAXC 48

typedef struct {
    JMethod *m;
    int phase;              /* 1 strict, 2 boxing, 3 varargs */
    JType **formals;        /* per argument (varargs expanded) */
} Cand;

/* does a type mention a type variable from the given list? */
static bool mentions_tvar(JType *t, TParam *tp, int n) {
    switch (t->tag) {
    case TY_TVAR:
        for (int i = 0; i < n; i++) if (tp[i].name == t->name) return true;
        return false;
    case TY_ARRAY: return mentions_tvar(t->elem, tp, n);
    case TY_CLASS:
        for (int i = 0; i < t->nargs; i++) if (t->args && mentions_tvar(t->args[i], tp, n)) return true;
        return false;
    }
    return false;
}

static bool has_tvar(JType *t) {
    switch (t->tag) {
    case TY_TVAR: return true;
    case TY_ARRAY: return has_tvar(t->elem);
    case TY_CLASS:
        for (int i = 0; t->args && i < t->nargs; i++) if (has_tvar(t->args[i])) return true;
        return false;
    }
    return false;
}

static int lambda_arity(Node *a) { return a->kind == N_LAMBDA ? node_count(a->a) : -1; }

static bool poly_compatible(Node *a, JType *formal) {
    JType *f = formal;
    if (f->tag == TY_TVAR) return false;
    if (f->tag != TY_CLASS) return false;
    JMethod *sam = functional_method(f->cls);
    if (!sam) return false;
    if (a->kind == N_COND) return poly_compatible(a->b, formal) || poly_compatible(a->c, formal);
    if (a->kind == N_METHODREF) return true;
    if (lambda_arity(a) != sam->nparams) return false;
    /* void-compatibility: expression lambdas fit both; block lambdas: check for 'return expr' */
    if (!(a->flags & NF_EXPRBODY)) {
        bool returns_value = false;
        /* shallow scan of the body for return statements with a value */
        Node *stack[64];
        int sp = 0;
        stack[sp++] = a->b;
        while (sp) {
            Node *s = stack[--sp];
            for (; s; s = s->next) {
                if (s->kind == N_RETURN) { if (s->a) returns_value = true; }
                else if (s->kind == N_LAMBDA || s->kind == N_LOCALCLASS || s->kind == N_CLASSDECL) continue;
                Node *kids[4] = {s->a, s->b, s->c, s->d};
                if (s->kind == N_BLOCK || s->kind == N_IF || s->kind == N_WHILE || s->kind == N_DOWHILE ||
                    s->kind == N_FOR || s->kind == N_FOREACH || s->kind == N_TRY || s->kind == N_CATCH ||
                    s->kind == N_SWITCH || s->kind == N_CASE || s->kind == N_LABELED || s->kind == N_SYNC)
                    for (int k = 0; k < 4; k++) if (kids[k] && sp < 63 && (k != 0 || s->kind == N_BLOCK || s->kind == N_CASE || s->kind == N_TRY || s->kind == N_LABELED)) stack[sp++] = kids[k];
            }
        }
        if ((sam->ret->tag == TY_VOID) == returns_value) return false;
    }
    return true;
}

static bool arg_ok(Node *a, JType *formal, int phase, TParam *mtp, int nmtp) {
    if (is_poly(a)) return poly_compatible(a, formal);
    JType *at = a->type;
    if (at->tag == TY_VOID) return false;
    JType *f = formal;
    if (nmtp && mentions_tvar(f, mtp, nmtp)) {
        if (f->tag == TY_TVAR) {
            if (type_is_prim(at)) return phase >= 2;
            JType *b = f->elem ? f->elem : ty_object;
            return type_assignable(type_erasure(b), at) || at->tag == TY_NULL;
        }
        f = type_erasure(type_subst(f, mtp, NULL, nmtp));
    }
    if (f->tag == TY_TVAR) f = f->elem ? f->elem : ty_object;
    if (phase == 1) return type_assignable(type_erasure(f), at) || (type_is_prim(f) && type_is_prim(at) && type_assignable(f, at));
    return attr_assign_ok(type_erasure(f), at, NULL) || type_assignable(type_erasure(f), at) ||
           (a->flags & NF_GENRES);
}

static JType **formals_for(JMethod *m, JType *recv, int nargs, bool varargs_expand) {
    JType **f = palloc(sizeof(JType *) * (size_t)(nargs ? nargs : 1));
    for (int i = 0; i < nargs; i++) {
        JType *p;
        if (varargs_expand && i >= m->nparams - 1) p = m->params[m->nparams - 1]->elem;
        else p = m->params[i];
        f[i] = recv ? type_member(recv, m->owner, p) : p;
    }
    return f;
}

static bool more_specific(JMethod *a, JMethod *b) {
    if (a->nparams != b->nparams) return a->nparams > b->nparams ? false : true;
    for (int i = 0; i < a->nparams; i++) {
        JType *pa = type_erasure(a->params[i]), *pb = type_erasure(b->params[i]);
        if (!type_assignable(pb, pa)) {
            /* primitive vs boxed: prefer primitive params */
            if (type_is_prim(pa) && !type_is_prim(pb)) continue;
            return false;
        }
    }
    return true;
}

/* unify formal (with method type vars) against actual, filling bindings */
static void unify(JType *formal, JType *actual, TParam *tp, int n, JType **bind) {
    if (!actual || actual->tag == TY_NULL || actual->tag == TY_ERROR) return;
    switch (formal->tag) {
    case TY_TVAR:
        for (int i = 0; i < n; i++)
            if (tp[i].name == formal->name) {
                JType *a = box_if_prim(actual);
                if (!bind[i]) bind[i] = a;
                else if (!type_same(bind[i], a) && !type_assignable(bind[i], a)) {
                    if (type_assignable(a, bind[i])) bind[i] = a;
                    else bind[i] = lub(bind[i], a);
                }
                return;
            }
        return;
    case TY_ARRAY:
        if (actual->tag == TY_ARRAY) unify(formal->elem, actual->elem, tp, n, bind);
        return;
    case TY_CLASS: {
        if (!formal->args) return;
        JType *v = type_as_super(actual, formal->cls);
        if (!v || !v->args || v->nargs != formal->nargs) return;
        for (int i = 0; i < formal->nargs; i++) unify(formal->args[i], v->args[i], tp, n, bind);
        return;
    }
    }
}

/* reverse: expected type tells us the result's type arguments */
static void unify_expected(JType *ret, JType *expected, TParam *tp, int n, JType **bind) {
    if (!expected || !type_is_ref(expected)) return;
    if (ret->tag == TY_TVAR) {
        for (int i = 0; i < n; i++)
            if (tp[i].name == ret->name && !bind[i] && !is_object(expected)) bind[i] = expected;
        return;
    }
    if (ret->tag == TY_CLASS && ret->args && expected->tag == TY_CLASS && expected->args) {
        /* view ret as expected's class */
        if (ret->cls == expected->cls) {
            for (int i = 0; i < ret->nargs && i < expected->nargs; i++) unify_expected(ret->args[i], expected->args[i], tp, n, bind);
        } else {
            JType *v = type_as_super(ret, expected->cls);
            if (v && v->args)
                for (int i = 0; i < v->nargs && i < expected->nargs; i++) unify_expected(v->args[i], expected->args[i], tp, n, bind);
        }
    }
}

/* attribute lambda/method-ref arguments against their (partially inferred) formal types */
static void attr_poly_args(Node *args, JType **formals, JMethod *m, TParam *tp, int n, JType **bind) {
    int i = 0;
    for (Node *a = args; a; a = a->next, i++) {
        if (!is_poly(a)) continue;
        JType *f = formals[i];
        JType *target = n ? type_subst(f, tp, NULL, 0) : f;
        if (n) {
            /* substitute what we know, leave the rest as type variables */
            JType *tmp[16];
            for (int k = 0; k < n && k < 16; k++) tmp[k] = bind[k] ? bind[k] : NULL;
            target = f;
            for (int k = 0; k < n && k < 16; k++)
                if (tmp[k]) {
                    TParam one = tp[k];
                    JType *arg1[1] = {tmp[k]};
                    target = type_subst(target, &one, arg1, 1);
                }
        }
        JType *t = attr_expr(a, target);
        /* infer remaining variables from the lambda's result */
        if (n && a->kind == N_LAMBDA && a->sym) {
            LambdaInfo *li = a->sym;
            JType *ft = f;
            if (ft->tag == TY_CLASS) {
                JMethod *sam = li->sam;
                JType *sret = type_member(ft, sam->owner, sam->ret);
                if (li->func->inferred_ret && sret->tag != TY_VOID) unify(sret, li->func->inferred_ret, tp, n, bind);
                /* lambda parameter types also bind variables (explicitly typed lambdas) */
                for (int k = 0; k < sam->nparams; k++) unify(type_member(ft, sam->owner, sam->params[k]), li->ptypes[k], tp, n, bind);
            }
        }
        (void)t;
        (void)m;
    }
}

/* choose and check a method for a call; fills e->sym, e->u.p (formal types) and returns result type */
static JMethod *select_method(JMethod **cands, int nc, Node *args, JType *recv, uint32_t pos, const char *name,
                              JType ***formals_out, bool *varargs_out, bool want_static) {
    int nargs = node_count(args);
    JMethod *best = NULL;
    JType **best_f = NULL;
    bool best_va = false;
    for (int phase = 1; phase <= 3 && !best; phase++) {
        JMethod *ok[MAXC];
        JType **okf[MAXC];
        int nok = 0;
        for (int i = 0; i < nc; i++) {
            JMethod *m = cands[i];
            if (want_static && !(m->access & ACC_STATIC)) continue;
            bool va = phase == 3;
            if (va && !m->varargs) continue;
            if (!va && m->nparams != nargs) continue;
            if (va && nargs < m->nparams - 1) continue;
            JType **f = formals_for(m, recv, nargs, va);
            bool good = true;
            int k = 0;
            for (Node *a = args; a; a = a->next, k++)
                if (!arg_ok(a, f[k], phase, m->tparams, m->ntparams)) { good = false; break; }
            if (good && nok < MAXC) { ok[nok] = m; okf[nok] = f; nok++; }
        }
        if (!nok) continue;
        /* most specific */
        int bi = 0;
        for (int i = 1; i < nok; i++) {
            bool i_over_b = more_specific(ok[i], ok[bi]);
            bool b_over_i = more_specific(ok[bi], ok[i]);
            if (i_over_b && !b_over_i) bi = i;
            else if (i_over_b && b_over_i) {
                /* same signature: prefer the one declared in a subclass / non-abstract */
                if ((ok[bi]->access & ACC_ABSTRACT) && !(ok[i]->access & ACC_ABSTRACT)) bi = i;
                else if (ok[i]->owner != ok[bi]->owner && type_is_subclass(ok[i]->owner, ok[bi]->owner)) bi = i;
            }
        }
        best = ok[bi];
        best_f = okf[bi];
        best_va = phase == 3;
    }
    if (!best) {
        char buf[200];
        size_t n = 0;
        buf[0] = 0;
        for (Node *a = args; a; a = a->next) {
            const char *s = is_poly(a) ? (a->kind == N_LAMBDA ? "lambda" : "method reference") : type_str(a->type);
            n += (size_t)snprintf(buf + n, sizeof buf - n, "%s%s", n ? "," : "", s);
            if (n >= sizeof buf) break;
        }
        if (!nc) jc_error(pos, "cannot find symbol: method %s(%s)", name, buf);
        if (nc == 1) {
            JMethod *m = cands[0];
            char want[200];
            size_t w = 0;
            for (int i = 0; i < m->nparams; i++)
                w += (size_t)snprintf(want + w, sizeof want - w, "%s%s", w ? "," : "", type_str(m->params[i]));
            jc_error(pos, "method %s(%s) cannot be applied to (%s)", name, want, buf);
        }
        jc_error(pos, "no suitable method found for %s(%s)", name, buf);
    }
    *formals_out = best_f;
    *varargs_out = best_va;
    return best;
}

/* finish a call: inference, poly args, result type */
static JType *finish_call(Node *e, JMethod *m, JType **formals, bool va, JType *recv, Node *args, JType *expected) {
    int nargs = node_count(args);
    int n = m->ntparams;
    JType **bind = n ? palloc(sizeof(JType *) * (size_t)n) : NULL;
    /* explicit type arguments */
    if (e->kind == N_CALL && e->c && n) {
        int i = 0;
        for (Node *ta = e->c; ta && i < n; ta = ta->next) bind[i++] = attr_type(ta);
    }
    int i = 0;
    for (Node *a = args; a; a = a->next, i++) if (!is_poly(a) && n) unify(formals[i], a->type, m->tparams, n, bind);
    attr_poly_args(args, formals, m, m->tparams, n, bind);
    JType *ret = recv ? type_member(recv, m->owner, m->ret) : m->ret;
    if (n) {
        unify_expected(ret, expected, m->tparams, n, bind);
        for (int k = 0; k < n; k++) if (!bind[k]) bind[k] = m->tparams[k].bound ? m->tparams[k].bound : ty_object;
        ret = type_subst(ret, m->tparams, bind, n);
        for (int k = 0; k < nargs; k++) formals[k] = type_subst(formals[k], m->tparams, bind, n);
    }
    /* check non-poly arguments (with boxing etc.) */
    i = 0;
    for (Node *a = args; a; a = a->next, i++) {
        if (is_poly(a)) continue;
        JType *f = formals[i];
        if (f->tag == TY_TVAR) f = f->elem ? f->elem : ty_object;
        formals[i] = f;
    }
    e->u.p = formals;
    if (va) e->flags |= NF_VARARGS;
    if (m->ret->tag == TY_TVAR || (has_tvar(m->ret) && ret->tag == TY_CLASS)) e->flags |= NF_GENRES;
    if (ret->tag == TY_TVAR) ret = ret->elem ? ret->elem : ty_object;
    (void)nargs;
    return ret;
}

static void attr_args(Node *args) {
    for (Node *a = args; a; a = a->next)
        if (!is_poly(a)) attr_expr(a, NULL);
}

/* methods visible by simple name: innermost enclosing class that has a member of that name */
static JType *attr_call(Node *e, JType *expected) {
    JMethod *cands[MAXC];
    int nc = 0;
    JType *recv = NULL;
    bool static_only = false;
    attr_args(e->b);
    if (!e->a) {
        int hops = 0;
        JClass *found = NULL;
        for (JClass *c = a_class; c; c = c->outer, hops++) {
            nc = methods_named(c, e->name, cands, MAXC);
            if (nc) { found = c; break; }
        }
        if (!found && a_unit) {
            for (Import *im = a_unit->imports; im && !nc; im = im->next) {
                if (!im->is_static || !(im->on_demand || im->member == e->name)) continue;
                JClass *c = class_find(im->name);
                if (!c) continue;
                nc = methods_named(c, e->name, cands, MAXC);
                if (nc) { found = c; static_only = true; hops = -1; }
            }
        }
        JType **formals;
        bool va;
        JMethod *m = select_method(cands, nc, e->b, NULL, e->pos, e->name, &formals, &va, static_only);
        e->sym = m;
        if (!(m->access & ACC_STATIC)) {
            e->op = 0;
            e->d = NULL;
            /* implicit receiver: this or an outer instance */
            int h = 0;
            JClass *c = a_class;
            for (; c && c != found; c = c->outer) h++;
            Node *th = node_new(N_THIS, e->pos);
            th->u.i = outer_hops(m->owner, e->pos);
            if (h > (int)th->u.i) th->u.i = h;
            need_this(e->pos);
            th->type = type_class(found ? found : a_class);
            e->a = th;
            e->flags |= NF_STATIC_CTX;   /* marks implicit receiver (no type substitution) */
        }
        return finish_call(e, m, formals, va, NULL, e->b, expected);
    }
    /* explicit receiver */
    bool is_super = false;
    int kind = R_NONE;
    JClass *rc;
    if (e->a->kind == N_SUPER) {
        is_super = true;
        if (e->a->a) {
            /* Iface.super.m() */
            JType *q = attr_type(e->a->a);
            rc = q->cls;
            recv = NULL;
        } else {
            class_resolve(a_class);
            if (!a_class->super) jc_error(e->pos, "no superclass");
            rc = a_class->super->cls;
            recv = a_class->super;
        }
        need_this(e->pos);
        e->a->type = type_class(rc);
        e->a->u.i = 0;
    } else {
        JType *q = attr_qualifier(e->a, &kind);
        if (kind == R_PACKAGE) jc_error(e->a->pos, "cannot find symbol: %s", (const char *)e->a->sym);
        if (kind == R_TYPE) { rc = q->cls; static_only = true; }
        else {
            if (q->tag == TY_TVAR) q = q->elem ? q->elem : ty_object;
            if (q->tag == TY_ARRAY) {
                /* arrays: clone() and Object methods */
                rc = ty_object->cls;
                if (!strcmp(e->name, "clone") && !e->b) {
                    nc = methods_named(rc, e->name, cands, MAXC);
                    JType **formals; bool va;
                    JMethod *m = select_method(cands, nc, e->b, NULL, e->pos, e->name, &formals, &va, false);
                    e->sym = m;
                    finish_call(e, m, formals, va, NULL, e->b, expected);
                    e->flags |= NF_GENRES;
                    return q;
                }
            } else if (q->tag != TY_CLASS) jc_error(e->pos, "%s cannot be dereferenced", type_str(q));
            else rc = q->cls;
            recv = (e->a->kind == N_THIS && !e->a->a) ? NULL : q;
        }
    }
    nc = methods_named(rc, e->name, cands, MAXC);
    JType **formals;
    bool va;
    JMethod *m = select_method(cands, nc, e->b, recv, e->pos, e->name, &formals, &va, false);
    if (static_only && !(m->access & ACC_STATIC))
        jc_error(e->pos, "non-static method %s(%s) cannot be referenced from a static context", m->name, "");
    if (is_super && (m->access & ACC_ABSTRACT)) jc_error(e->pos, "abstract method %s cannot be accessed directly", m->name);
    e->sym = m;
    e->op = is_super;
    return finish_call(e, m, formals, va, recv, e->b, expected);
}

JMethod *attr_find_ctor(JClass *c, Node *args, uint32_t pos, JType **inst) {
    JMethod *cands[MAXC];
    int nc = methods_named(c, nmc("<init>"), cands, MAXC);
    JType **formals;
    bool va;
    attr_args(args);
    JMethod *m = select_method(cands, nc, args, inst ? *inst : NULL, pos, c->simple, &formals, &va, false);
    (void)formals;
    return m;
}

static JType *attr_new(Node *e, JType *expected) {
    JType *t;
    if (e->d) {
        /* outer.new Inner(...) */
        JType *o = attr_expr(e->d, NULL);
        if (o->tag != TY_CLASS) jc_error(e->pos, "qualified new of non-class");
        JClass *ic = find_member_class(o->cls, e->a->name);
        if (!ic) jc_error(e->pos, "cannot find symbol: class %s", e->a->name);
        t = type_class(ic);
        e->a->type = t;
    } else {
        t = attr_type(e->a);
    }
    if (t->tag != TY_CLASS) jc_error(e->pos, "cannot instantiate %s", type_str(t));
    JClass *c = t->cls;
    class_resolve(c);
    /* diamond: take type arguments from the expected type */
    if ((e->a->flags & NF_DIAMOND) && c->ntparams) {
        JType **bind = palloc(sizeof(JType *) * c->ntparams);
        JType *self = type_param_class(c, NULL, 0);
        /* build C<T1..Tn> with c's own type variables */
        JType **own = palloc(sizeof(JType *) * c->ntparams);
        for (int i = 0; i < c->ntparams; i++) {
            own[i] = palloc(sizeof(JType));
            own[i]->tag = TY_TVAR;
            own[i]->name = c->tparams[i].name;
            own[i]->elem = c->tparams[i].bound;
        }
        self = type_param_class(c, own, c->ntparams);
        if (expected) unify_expected(self, expected, c->tparams, c->ntparams, bind);
        /* constructor arguments can also determine them (new ArrayList<>(otherList)) */
        attr_args(e->b);
        JMethod *cands[MAXC];
        int nc = methods_named(c, nmc("<init>"), cands, MAXC);
        if (nc) {
            JType **formals; bool va;
            JMethod *m = select_method(cands, nc, e->b, self, e->pos, c->simple, &formals, &va, false);
            int k = 0;
            for (Node *a = e->b; a; a = a->next, k++) if (!is_poly(a)) unify(formals[k], a->type, c->tparams, c->ntparams, bind);
            (void)m;
        }
        for (int i = 0; i < c->ntparams; i++) if (!bind[i]) bind[i] = c->tparams[i].bound ? c->tparams[i].bound : ty_object;
        t = type_param_class(c, bind, c->ntparams);
        e->a->type = t;
    }
    NewInfo *ni = palloc(sizeof(NewInfo));
    ni->outer_hops = -1;
    if (e->c) {
        /* anonymous class */
        Node *cd = e->c;
        if (class_is_interface(c)) { cd->c = e->a; cd->b = NULL; if (e->b) jc_error(e->pos, "anonymous class implementing an interface cannot have arguments"); }
        else cd->b = e->a;
        cd->type = t;                    /* super type (with type args) */
        /* resolve the super constructor first */
        attr_args(e->b);
        JType **sformals = NULL;
        if (!class_is_interface(c)) {
            JMethod *cands[MAXC];
            int nc = methods_named(c, nmc("<init>"), cands, MAXC);
            bool va;
            JMethod *sm = select_method(cands, nc, e->b, t, e->pos, c->simple, &sformals, &va, false);
            cd->u.p = sm;
            finish_call(e, sm, sformals, va, t, e->b, NULL);
            sformals = e->u.p;
            if (va) cd->flags |= NF_VARARGS;
        }
        if (a_class->ntparams || 1) {}
        compile_local_class(cd, NULL);
        JClass *ac = cd->sym;
        ni->ptypes = sformals;
        if (ac->has_outer_this) { ni->outer_hops = 0; ni->outer_cls = a_class; need_this(e->pos); }
        /* captured values, loaded in this context */
        Local **caps = (Local **)ac->captures;
        Node **tail = &ni->caps;
        for (int i = 0; i < ac->ncaptures; i++) {
            Node *nn = node_new(N_NAME, e->pos);
            nn->name = caps[i]->name;
            attr_expr(nn, NULL);
            *tail = nn;
            tail = &nn->next;
        }
        e->sym = ac;      /* gen uses the anonymous class' synthetic constructor */
        e->u.p = ni;
        return t;
    }
    if (c->access & ACC_ABSTRACT) jc_error(e->pos, "%s is abstract; cannot be instantiated", c->simple);
    attr_args(e->b);
    JMethod *cands[MAXC];
    int nc = methods_named(c, nmc("<init>"), cands, MAXC);
    JType **formals; bool va;
    JMethod *m = select_method(cands, nc, e->b, t, e->pos, c->simple, &formals, &va, false);
    finish_call(e, m, formals, va, t, e->b, NULL);
    ni->ptypes = e->u.p;
    e->sym = m;
    /* inner classes need their outer instance */
    if (c->is_source && c->has_outer_this && !e->d) {
        ni->outer_hops = outer_hops(c->outer, e->pos);
        ni->outer_cls = c->outer;
        need_this(e->pos);
    }
    if (c->is_source && c->is_local) {
        Local **caps = (Local **)c->captures;
        Node **tail = &ni->caps;
        for (int i = 0; i < c->ncaptures; i++) {
            Node *nn = node_new(N_NAME, e->pos);
            nn->name = caps[i]->name;
            attr_expr(nn, NULL);
            *tail = nn;
            tail = &nn->next;
        }
        if (c->gen || !c->members_done) e->flags |= NF_SELFNEW;
    }
    e->u.p = ni;
    return t;
}

/* ------------------------------------------------------------------ lambdas & method references */

static JMethod *sam_of(JType *target, uint32_t pos, const char *what) {
    if (!target || target->tag == TY_TVAR) jc_error(pos, "%s not expected here (no target type)", what);
    if (target->tag != TY_CLASS) jc_error(pos, "incompatible types: %s is not a functional interface", type_str(target));
    JMethod *sam = functional_method(target->cls);
    if (!sam) jc_error(pos, "incompatible types: %s is not a functional interface", type_str(target));
    return sam;
}

static JType *attr_lambda(Node *e, JType *target) {
    jc_lambda_count++;
    JMethod *sam = sam_of(target, e->pos, "lambda expression");
    int n = node_count(e->a);
    if (n != sam->nparams) jc_error(e->pos, "incompatible parameter types in lambda expression");
    LambdaInfo *li = palloc(sizeof(LambdaInfo));
    li->sam = sam;
    li->iface = target;
    li->ptypes = palloc(sizeof(JType *) * (size_t)(n ? n : 1));
    JType *R = type_member(target, sam->owner, sam->ret);
    if (R->tag == TY_TVAR) R = NULL;   /* still being inferred */
    Func *f = palloc(sizeof(Func));
    f->parent = a_func;
    f->cls = a_class;
    f->lambda = e;
    f->is_static = a_func ? a_func->is_static : 1;
    f->ret = R;
    li->func = f;
    Func *sf = a_func;
    a_func = f;
    attr_push_scope();
    int i = 0;
    Local **lt = &li->params;
    for (Node *p = e->a; p; p = p->next, i++) {
        JType *pt;
        if (p->a) pt = attr_type(p->a);
        else pt = lambda_param_type(type_member(target, sam->owner, sam->params[i]));
        li->ptypes[i] = pt;
        Local *l = attr_declare_local(p->name, pt, p->pos);
        p->sym = l;
        p->type = pt;
    }
    (void)lt;
    if (e->flags & NF_EXPRBODY) {
        JType *bt = attr_expr(e->b, R && R->tag != TY_VOID ? R : NULL);
        if (R && R->tag != TY_VOID) {
            check_assign(R, e->b, e->b->pos);
        } else if (!R && bt->tag != TY_VOID) {
            f->inferred_ret = bt;
        }
        if (R && R->tag == TY_VOID) {
            /* void-compatible: must be a statement expression */
            int k = e->b->kind;
            if (k != N_CALL && k != N_ASSIGN && k != N_NEW && !(k == N_UNARY && (e->b->op == TK_INC || e->b->op == TK_DEC)))
                jc_error(e->b->pos, "bad return type in lambda expression: %s cannot be converted to void", type_str(bt));
        }
    } else {
        attr_stmt(e->b);
    }
    attr_pop_scope();
    a_func = sf;
    if (R) li->rtype = R;
    else li->rtype = f->inferred_ret ? box_if_prim(f->inferred_ret) : type_erasure(sam->ret);
    if (li->rtype->tag == TY_TVAR) li->rtype = type_erasure(li->rtype);
    e->sym = li;
    return target;
}

static Node *mk_name(const char *n, uint32_t pos) { Node *x = node_new(N_NAME, pos); x->name = n; return x; }

static Node *expr_to_typenode(Node *e) {
    if (e->kind == N_TYPE || e->kind == N_PRIMTYPE) return e;
    char buf[256];
    const char *parts[32];
    int np = 0;
    Node *x = e;
    while (x->kind == N_FIELD && np < 31) { parts[np++] = x->name; x = x->a; }
    if (x->kind != N_NAME) return NULL;
    parts[np++] = x->name;
    size_t n = 0;
    for (int i = np - 1; i >= 0; i--) n += (size_t)snprintf(buf + n, sizeof buf - n, "%s%s", n ? "." : "", parts[i]);
    Node *t = node_new(N_TYPE, e->pos);
    t->name = nm(buf, n);
    return t;
}

static int mref_counter;
int jc_lambda_count;

static JType *attr_mref(Node *e, JType *target) {
    JMethod *sam = sam_of(target, e->pos, "method reference");
    int n = sam->nparams;
    Node *lam = node_new(N_LAMBDA, e->pos);
    lam->flags |= NF_EXPRBODY;
    Node **pt = &lam->a;
    Node *pargs = NULL, **at = &pargs;
    for (int i = 0; i < n; i++) {
        Node *p = node_new(N_PARAM, e->pos);
        p->name = nmf("$p%d", i);
        *pt = p;
        pt = &p->next;
        Node *a = mk_name(p->name, e->pos);
        *at = a;
        at = &a->next;
    }
    Node *body;
    LambdaInfo tmpinfo = {0};
    if (e->name[0] == '<') {
        /* constructor reference */
        Node *tn = expr_to_typenode(e->a);
        if (!tn) jc_error(e->pos, "bad constructor reference");
        JType *t = attr_type(tn);
        if (t->tag == TY_ARRAY) {
            body = node_new(N_NEWARRAY, e->pos);
            Node *et = node_new(tn->kind, tn->pos);
            *et = *tn;
            et->u.i = tn->u.i - 1;
            et->next = NULL;
            body->a = et;
            body->b = pargs;
        } else {
            body = node_new(N_NEW, e->pos);
            Node *tc = node_new(tn->kind, tn->pos);
            *tc = *tn;
            if (t->tag == TY_CLASS && !tn->a && t->cls->ntparams) tc->flags |= NF_DIAMOND;
            body->a = tc;
            body->b = pargs;
        }
    } else if (e->a->kind == N_SUPER) {
        body = node_new(N_CALL, e->pos);
        body->a = e->a;
        body->name = e->name;
        body->b = pargs;
    } else {
        int kind = R_NONE;
        JType *q;
        if (e->a->kind == N_TYPE || e->a->kind == N_PRIMTYPE) { q = attr_type(e->a); kind = R_TYPE; }
        else if (e->a->kind == N_THIS) { q = attr_expr(e->a, NULL); kind = R_NONE; }
        else q = attr_qualifier(e->a, &kind);
        if (kind == R_PACKAGE) jc_error(e->pos, "cannot find symbol");
        body = node_new(N_CALL, e->pos);
        body->name = e->name;
        if (kind == R_TYPE) {
            JClass *c = q->tag == TY_ARRAY ? ty_object->cls : q->cls;
            JMethod *ms[MAXC];
            int nm_ = methods_named(c, e->name, ms, MAXC);
            bool has_static = false, has_inst = false;
            for (int i = 0; i < nm_; i++) {
                if ((ms[i]->access & ACC_STATIC) && (ms[i]->nparams == n || (ms[i]->varargs && n >= ms[i]->nparams - 1))) has_static = true;
                if (!(ms[i]->access & ACC_STATIC) && n >= 1 && (ms[i]->nparams == n - 1 || (ms[i]->varargs && n - 1 >= ms[i]->nparams - 1))) has_inst = true;
            }
            if (has_static) {
                body->a = e->a;
                body->b = pargs;
            } else if (has_inst) {
                /* first parameter is the receiver; give it the referenced type */
                Node *recv = pargs;
                body->a = recv;
                body->b = pargs->next;
                recv->next = NULL;
                tmpinfo.iface = q;    /* remember receiver type for parameter 0 */
            } else {
                jc_error(e->pos, "invalid method reference: cannot find symbol %s", e->name);
            }
        } else {
            /* bound receiver: evaluate once when the lambda is created */
            if (e->a->kind == N_THIS) {
                body->a = e->a;
            } else {
                Local *l = attr_declare_local(nmf("$recv%d", mref_counter++), q, e->pos);
                tmpinfo.bound_recv = l;
                tmpinfo.bound_expr = e->a;
                body->a = mk_name(l->name, e->pos);
            }
            body->b = pargs;
        }
    }
    lam->b = body;
    /* explicit type for the receiver parameter of unbound references */
    if (tmpinfo.iface && lam->a) {
        JType *p0 = lambda_param_type(type_member(target, sam->owner, sam->params[0]));
        if (!type_assignable(type_erasure(tmpinfo.iface), type_erasure(p0)) || p0->tag != TY_CLASS) {
            /* parameter type is wider than the method's class: cast it */
            Node *cast = node_new(N_CAST, e->pos);
            cast->a = expr_to_typenode(e->a);
            if (!cast->a) cast->a = e->a;
            cast->b = body->a;
            body->a = cast;
        }
    }
    JType *t = attr_lambda(lam, target);
    LambdaInfo *li = lam->sym;
    li->bound_recv = tmpinfo.bound_recv;
    li->bound_expr = tmpinfo.bound_expr;
    /* turn this node into the lambda */
    e->kind = N_LAMBDA;
    e->a = lam->a;
    e->b = lam->b;
    e->flags = lam->flags;
    e->sym = li;
    li->func->lambda = e;
    return t;
}

/* ------------------------------------------------------------------ statements */

typedef struct SwCtx {
    JType *expected;
    JType *result;
    struct SwCtx *prev;
} SwCtx;
static SwCtx *cur_sw;

static JType *merge_result(JType *a, JType *b) {
    if (!a) return b;
    JType *ua = unboxed(a), *ub = unboxed(b);
    if (type_is_numeric(ua) && type_is_numeric(ub)) return ua->tag == ub->tag && type_is_prim(a) == type_is_prim(b) ? a : binary_promote(ua, ub);
    if (ua->tag == TY_BOOLEAN && ub->tag == TY_BOOLEAN) return &ty_boolean;
    return lub(box_if_prim(a), box_if_prim(b));
}

JType *attr_switch(Node *s, bool is_expr, JType *expected) {
    JType *st = attr_expr(s->a, NULL);
    JType *u = unboxed(st);
    int kind;
    if (u->tag == TY_INT || u->tag == TY_CHAR || u->tag == TY_SHORT || u->tag == TY_BYTE) kind = 0;
    else if (is_string(st)) kind = 1;
    else if (st->tag == TY_CLASS && (st->cls->access & ACC_ENUM)) kind = 2;
    else if (type_is_ref(st)) kind = 3;   /* pattern-less object switch: only null/default */
    else jc_error(s->a->pos, "incompatible types: %s cannot be switched on", type_str(st));
    s->op = (uint8_t)kind;
    SwCtx ctx = {expected && expected->tag != TY_VOID ? expected : NULL, NULL, cur_sw};
    if (is_expr) cur_sw = &ctx;
    attr_push_scope();
    bool has_default = false;
    for (Node *c = s->b; c; c = c->next) {
        if (!c->a) has_default = true;
        for (Node *l = c->a; l; l = l->next) {
            if (l->kind == N_EMPTY) { has_default = true; continue; }
            if (l->kind == N_LITERAL && l->op == TY_NULL) { l->type = &ty_null; continue; }
            if (kind == 2 && l->kind == N_NAME) {
                JField *f = field_find(st->cls, l->name);
                if (!f || !(f->access & ACC_ENUM)) jc_error(l->pos, "an enum switch case label must be the unqualified name of an enumeration constant");
                l->sym = f;
                l->op = R_STATIC;
                l->type = st;
                continue;
            }
            JType *lt = attr_expr(l, NULL);
            int64_t iv; double dv; const char *sv; uint32_t sl; JType *ct;
            if (kind == 2 && l->kind == N_FIELD && l->op == R_STATIC) continue;
            if (!attr_const(l, &iv, &dv, &sv, &sl, &ct)) jc_error(l->pos, "constant expression required");
            if (kind == 1) {
                if (!sv) jc_error(l->pos, "incompatible types: %s cannot be converted to String", type_str(lt));
                l->kind = N_LITERAL; l->op = TY_CLASS; l->u.str.s = sv; l->u.str.n = sl;
            } else {
                if (kind != 0 || !type_is_integral(ct) || !attr_assign_ok(u, ct, l))
                    jc_error(l->pos, "incompatible types: %s cannot be converted to %s", type_str(lt), type_str(st));
                l->kind = N_LITERAL; l->op = TY_INT; l->u.i = iv;
            }
            for (Node *c2 = s->b; c2; c2 = c2->next)
                for (Node *l2 = c2->a; l2 && l2 != l; l2 = l2->next)
                    if (l2->kind == N_LITERAL && l2->op == l->op && l2->op != TY_NULL &&
                        (l->op == TY_INT ? l2->u.i == l->u.i : (l2->u.str.n == l->u.str.n && !memcmp(l2->u.str.s, l->u.str.s, l->u.str.n))))
                        jc_error(l->pos, "duplicate case label");
        }
        if (c->flags & NF_ARROW) {
            attr_push_scope();
            attr_stmt(c->b);
            attr_pop_scope();
        } else {
            for (Node *x = c->b; x; x = x->next) attr_stmt(x);
        }
    }
    attr_pop_scope();
    if (is_expr) {
        cur_sw = ctx.prev;
        if (!has_default && kind != 2) jc_error(s->pos, "the switch expression does not cover all possible input values");
        JType *r = ctx.expected ? ctx.expected : ctx.result;
        if (!r) jc_error(s->pos, "switch expression does not have any result expressions");
        return r;
    }
    return &ty_void;
}

static Func *enclosing_method(void) {
    Func *f = a_func;
    while (f && f->lambda) f = f->parent;
    return f;
}

static JType *catch_type(Node *types) {
    JType *t = NULL;
    for (Node *x = types; x; x = x->next) {
        JType *xt = attr_type(x);
        JClass *thr = class_need("java/lang/Throwable", x->pos);
        if (xt->tag != TY_CLASS || !type_is_subclass(xt->cls, thr))
            jc_error(x->pos, "incompatible types: %s cannot be converted to Throwable", type_str(xt));
        t = t ? lub(t, xt) : xt;
    }
    return t;
}

void attr_stmt(Node *s) {
    switch (s->kind) {
    case N_BLOCK:
        attr_push_scope();
        for (Node *x = s->a; x; x = x->next) attr_stmt(x);
        attr_pop_scope();
        break;
    case N_LOCALVAR: {
        JType *t = s->a->kind == N_VAR_TYPE ? NULL : attr_type(s->a);
        if (t && t->tag == TY_VOID) jc_error(s->pos, "illegal type void for a variable");
        for (Node *d = s->b; d; d = d->next) {
            JType *dt = t;
            for (int i = 0; dt && i < (int)d->u.i; i++) dt = type_array(dt);
            if (d->a) {
                if (!dt) {
                    if (d->a->kind == N_ARRAYINIT) jc_error(d->pos, "cannot infer type for local variable %s (array initializer needs an explicit target-type)", d->name);
                    if (d->a->kind == N_LAMBDA || d->a->kind == N_METHODREF) jc_error(d->pos, "cannot infer type for local variable %s (lambda expression needs an explicit target-type)", d->name);
                    dt = attr_expr(d->a, NULL);
                    if (dt->tag == TY_NULL) jc_error(d->pos, "cannot infer type for local variable %s (variable initializer is 'null')", d->name);
                    if (dt->tag == TY_VOID) jc_error(d->pos, "cannot infer type for local variable %s (variable initializer is 'void')", d->name);
                } else {
                    /* the variable is not in scope in its own initialiser (except for lambdas: recursion is illegal anyway) */
                    attr_expr(d->a, dt);
                    check_assign(dt, d->a, d->a->pos);
                }
            } else if (!dt) jc_error(d->pos, "cannot infer type for local variable %s (cannot use 'var' on variable without initializer)", d->name);
            Local *l = attr_declare_local(d->name, dt, d->pos);
            l->is_final = (s->mods & ACC_FINAL) != 0;
            if (l->is_final && d->a && type_is_prim(dt)) {
                int64_t iv; double dv; const char *sv; uint32_t sl; JType *ct;
                if (attr_const(d->a, &iv, &dv, &sv, &sl, &ct) && type_is_integral(ct) && type_is_integral(dt)) { l->has_const = 1; l->cival = iv; }
            }
            d->sym = l;
            d->type = dt;
        }
        break;
    }
    case N_EXPRSTMT:
        if (s->a->kind == N_EXPLICIT_CTOR) {
            Func *m = enclosing_method();
            (void)m;
            jc_error(s->pos, "call to %s must be first statement in constructor", s->a->op == TK_this ? "this" : "super");
        }
        attr_expr(s->a, NULL);
        break;
    case N_IF: {
        JType *c = attr_expr(s->a, &ty_boolean);
        if (unboxed(c)->tag != TY_BOOLEAN) jc_error(s->a->pos, "incompatible types: %s cannot be converted to boolean", type_str(c));
        attr_push_scope(); attr_stmt(s->b); attr_pop_scope();
        if (s->c) { attr_push_scope(); attr_stmt(s->c); attr_pop_scope(); }
        break;
    }
    case N_WHILE: case N_DOWHILE: {
        if (s->kind == N_DOWHILE) { attr_push_scope(); attr_stmt(s->b); attr_pop_scope(); }
        JType *c = attr_expr(s->a, &ty_boolean);
        if (unboxed(c)->tag != TY_BOOLEAN) jc_error(s->a->pos, "incompatible types: %s cannot be converted to boolean", type_str(c));
        if (s->kind == N_WHILE) { attr_push_scope(); attr_stmt(s->b); attr_pop_scope(); }
        break;
    }
    case N_FOR:
        attr_push_scope();
        for (Node *x = s->a; x; x = x->next) attr_stmt(x);
        if (s->b) {
            JType *c = attr_expr(s->b, &ty_boolean);
            if (unboxed(c)->tag != TY_BOOLEAN) jc_error(s->b->pos, "incompatible types: %s cannot be converted to boolean", type_str(c));
        }
        for (Node *x = s->c; x; x = x->next) attr_stmt(x);
        attr_push_scope(); attr_stmt(s->d); attr_pop_scope();
        attr_pop_scope();
        break;
    case N_FOREACH: {
        attr_push_scope();
        JType *it = attr_expr(s->b, NULL);
        JType *et;
        if (it->tag == TY_ARRAY) { et = it->elem; s->op = 1; }
        else {
            JClass *iter = class_need("java/lang/Iterable", s->pos);
            JType *v = (it->tag == TY_CLASS || it->tag == TY_TVAR) ? type_as_super(it, iter) : NULL;
            if (!v) jc_error(s->b->pos, "for-each not applicable to expression type %s", type_str(it));
            et = v->args && v->nargs ? lambda_param_type(v->args[0]) : ty_object;
            s->op = 2;
        }
        Node *lv = s->a;
        JType *vt = lv->a->kind == N_VAR_TYPE ? et : attr_type(lv->a);
        if (!attr_assign_ok(vt, et, NULL) && !(is_object(et) && type_is_ref(vt)))
            jc_error(s->pos, "incompatible types: %s cannot be converted to %s", type_str(et), type_str(vt));
        Local *l = attr_declare_local(lv->b->name, vt, lv->b->pos);
        l->is_final = (lv->mods & ACC_FINAL) != 0;
        lv->b->sym = l;
        lv->b->type = vt;
        s->type = et;
        attr_push_scope(); attr_stmt(s->d); attr_pop_scope();
        attr_pop_scope();
        break;
    }
    case N_RETURN: {
        Func *f = a_func;
        if (f->lambda && !f->ret) {
            if (s->a) {
                JType *t = attr_expr(s->a, NULL);
                f->inferred_ret = f->inferred_ret ? merge_result(f->inferred_ret, t) : t;
            }
            break;
        }
        JType *r = f->ret ? f->ret : &ty_void;
        if (f->is_ctor || r->tag == TY_VOID) {
            if (s->a) jc_error(s->a->pos, "incompatible types: unexpected return value");
            break;
        }
        if (!s->a) jc_error(s->pos, "missing return value");
        attr_expr(s->a, r);
        check_assign(r, s->a, s->a->pos);
        break;
    }
    case N_BREAK: case N_CONTINUE: case N_EMPTY:
        break;
    case N_THROW: {
        JType *t = attr_expr(s->a, NULL);
        JClass *thr = class_need("java/lang/Throwable", s->pos);
        if (t->tag != TY_NULL && !(t->tag == TY_CLASS && type_is_subclass(t->cls, thr)) && t->tag != TY_TVAR)
            jc_error(s->a->pos, "incompatible types: %s cannot be converted to Throwable", type_str(t));
        break;
    }
    case N_TRY:
        attr_push_scope();
        for (Node *r = s->d; r; r = r->next) {
            if (r->kind == N_LOCALVAR) attr_stmt(r);
            else attr_expr(r->a, NULL);
        }
        attr_stmt(s->a);
        attr_pop_scope();
        for (Node *c = s->b; c; c = c->next) {
            attr_push_scope();
            JType *ct = catch_type(c->a);
            Local *l = attr_declare_local(c->name, ct, c->pos);
            c->sym = l;
            c->type = ct;
            attr_stmt(c->b);
            attr_pop_scope();
        }
        if (s->c) attr_stmt(s->c);
        break;
    case N_SWITCH:
        attr_switch(s, false, NULL);
        break;
    case N_LABELED:
        attr_stmt(s->a);
        break;
    case N_SYNC: {
        JType *t = attr_expr(s->a, NULL);
        if (!type_is_ref(t) || t->tag == TY_NULL) jc_error(s->a->pos, "unexpected type: reference required");
        attr_stmt(s->b);
        break;
    }
    case N_ASSERT: {
        JType *c = attr_expr(s->a, &ty_boolean);
        if (unboxed(c)->tag != TY_BOOLEAN) jc_error(s->a->pos, "incompatible types: %s cannot be converted to boolean", type_str(c));
        if (s->b) attr_expr(s->b, NULL);
        break;
    }
    case N_YIELD: {
        if (!cur_sw) jc_error(s->pos, "yield outside of switch expression");
        JType *t = attr_expr(s->a, cur_sw->expected);
        if (cur_sw->expected) check_assign(cur_sw->expected, s->a, s->a->pos);
        else cur_sw->result = merge_result(cur_sw->result, t);
        break;
    }
    case N_LOCALCLASS:
        compile_local_class(s->u.p, ((Node *)s->u.p)->name);
        break;
    default:
        jc_error(s->pos, "unsupported statement");
    }
}

/* explicit constructor call this(...) / super(...) */
static void attr_explicit_ctor(Node *e) {
    JClass *target;
    JType *recv;
    if (e->op == TK_this) { target = a_class; recv = NULL; }
    else {
        if (!a_class->super) jc_error(e->pos, "no superclass");
        target = a_class->super->cls;
        recv = a_class->super;
        if (a_class->access & ACC_ENUM) jc_error(e->pos, "call to super not allowed in enum constructor");
    }
    attr_args(e->b);
    JMethod *cands[MAXC];
    int nc = methods_named(target, nmc("<init>"), cands, MAXC);
    JType **formals; bool va;
    /* arguments are evaluated before 'this' exists: treat as static context for lambdas */
    JMethod *m = select_method(cands, nc, e->b, recv, e->pos, target->simple, &formals, &va, false);
    finish_call(e, m, formals, va, recv, e->b, NULL);
    e->sym = m;
    e->type = &ty_void;
}

AttrSave attr_body_begin(Func *f, Node *params) {
    AttrSave sv = {a_func, a_scope};
    a_func = f;
    attr_push_scope();
    a_scope->func = f;
    int i = 0;
    JMethod *m = f->m;
    for (Node *p = params; p; p = p->next, i++) {
        JType *t = m && i < m->nparams ? m->params[i] : attr_type(p->a);
        Local *l = attr_declare_local(p->name, t, p->pos);
        p->sym = l;
        p->type = l->type;
    }
    attr_push_scope();
    return sv;
}

void attr_body_stmt(Func *f, Node *x, bool first) {
    if (first && f->is_ctor && x->kind == N_EXPRSTMT && x->a->kind == N_EXPLICIT_CTOR) {
        attr_explicit_ctor(x->a);
        return;
    }
    attr_stmt(x);
}

void attr_body_end(AttrSave sv) {
    a_func = sv.f;
    a_scope = sv.s;
}

void attr_method_body(Func *f, Node *body, Node *params) {
    AttrSave sv = attr_body_begin(f, params);
    if (body)
        for (Node *x = body->a; x; x = x->next) attr_body_stmt(f, x, x == body->a);
    attr_body_end(sv);
}
