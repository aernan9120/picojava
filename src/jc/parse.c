/*
 * Java parser.
 *
 * parse_unit() reads the declarations of a file; method / initializer bodies
 * and field initialisers are only skipped and remembered as source spans.
 * parse_body() later parses one body into an AST (in the current pool).
 */
#include "jc.h"
#include <string.h>

typedef struct {
    Lexer L;
    SrcFile *f;
    bool in_body;          /* parsing statements (anonymous class bodies etc.) */
    bool in_case_label;    /* 'X ->' is a case arrow, not a lambda */
} P;

#define TOK (p->L.tok)
#define K (p->L.tok.kind)

static void next(P *p) { lex_next(&p->L); }
static bool accept(P *p, int k) { if (K == k) { next(p); return true; } return false; }
static void expect(P *p, int k) {
    if (K != k && (k == TK_SEMI || k == TK_RPAREN || k == TK_RBRACK) && POS_LINE(p->L.prev_pos) != POS_LINE(TOK.pos))
        jc_error(p->L.prev_pos, "'%s' expected", tok_name(k));
    if (K != k) jc_error(TOK.pos, "'%s' expected but found '%s'", tok_name(k), tok_name(K));
    next(p);
}
static const char *ident(P *p) {
    if (K != TK_IDENT) jc_error(TOK.pos, "identifier expected but found '%s'", tok_name(K));
    const char *n = TOK.name;
    next(p);
    return n;
}
static bool is_ident(P *p, const char *s) { return K == TK_IDENT && strcmp(TOK.name, s) == 0; }

/* '>' that may be the first half of '>>', '>>>', '>=', ... */
static void expect_gt(P *p) {
    switch (K) {
    case TK_GT: next(p); return;
    case TK_SHR: TOK.kind = TK_GT; TOK.off++; return;
    case TK_USHR: TOK.kind = TK_SHR; TOK.off++; return;
    case TK_GE: TOK.kind = TK_ASSIGN; TOK.off++; return;
    case TK_SHREQ: TOK.kind = TK_GE; TOK.off++; return;
    case TK_USHREQ: TOK.kind = TK_SHREQ; TOK.off++; return;
    default: jc_error(TOK.pos, "'>' expected");
    }
}

/* skip balanced (), [], {} starting at the current opening token */
static void skip_balanced(P *p) {
    int depth = 0;
    do {
        if (K == TK_EOF) jc_error(TOK.pos, "unexpected end of file");
        if (K == TK_LPAREN || K == TK_LBRACE || K == TK_LBRACK) depth++;
        else if (K == TK_RPAREN || K == TK_RBRACE || K == TK_RBRACK) depth--;
        next(p);
    } while (depth > 0);
}

static void skip_annotation(P *p) {
    expect(p, TK_AT);
    if (K == TK_interface) return;   /* @interface: caller handles */
    ident(p);
    while (accept(p, TK_DOT)) ident(p);
    if (K == TK_LPAREN) skip_balanced(p);
}

static uint16_t modifiers(P *p) {
    uint16_t m = 0;
    for (;;) {
        switch (K) {
        case TK_public: m |= ACC_PUBLIC; break;
        case TK_private: m |= ACC_PRIVATE; break;
        case TK_protected: m |= ACC_PROTECTED; break;
        case TK_static: m |= ACC_STATIC; break;
        case TK_final: m |= ACC_FINAL; break;
        case TK_abstract: m |= ACC_ABSTRACT; break;
        case TK_native: m |= ACC_NATIVE; break;
        case TK_synchronized: m |= ACC_SYNCHRONIZED; break;
        case TK_transient: m |= ACC_TRANSIENT; break;
        case TK_volatile: m |= ACC_VOLATILE; break;
        case TK_strictfp: break;
        case TK_default: {
            /* 'default' as a modifier only when not followed by ':' or '->' */
            Lexer save = p->L;
            next(p);
            if (K == TK_COLON || K == TK_ARROW) { p->L = save; return m; }
            p->L = save;
            m |= MOD_DEFAULT;
            break;
        }
        case TK_AT: {
            Lexer save = p->L;
            next(p);
            if (K == TK_interface) { p->L = save; return m; }
            p->L = save;
            skip_annotation(p);
            continue;
        }
        case TK_IDENT:
            if (!strcmp(TOK.name, "sealed") || !strcmp(TOK.name, "non")) {
                Lexer save = p->L;
                next(p);
                if (!strcmp(save.tok.name, "non")) {   /* non-sealed */
                    if (K == TK_MINUS) { next(p); if (is_ident(p, "sealed")) { next(p); continue; } }
                    p->L = save; return m;
                }
                if (K == TK_IDENT || K == TK_class || K == TK_interface || K == TK_abstract ||
                    K == TK_public || K == TK_static || K == TK_final) continue;
                p->L = save;
            }
            return m;
        default:
            return m;
        }
        next(p);
    }
}

/* ------------------------------------------------------------------ types */

static bool is_prim_tok(int k) {
    return k == TK_boolean || k == TK_byte || k == TK_char || k == TK_short || k == TK_int ||
           k == TK_long || k == TK_float || k == TK_double;
}
static int prim_ty(int k) {
    switch (k) {
    case TK_boolean: return TY_BOOLEAN;
    case TK_byte: return TY_BYTE;
    case TK_char: return TY_CHAR;
    case TK_short: return TY_SHORT;
    case TK_int: return TY_INT;
    case TK_long: return TY_LONG;
    case TK_float: return TY_FLOAT;
    case TK_double: return TY_DOUBLE;
    }
    return TY_VOID;
}

static Node *type_args(P *p, bool soft);

/* soft = return NULL instead of raising an error (speculative parsing) */
static Node *parse_type_x(P *p, bool soft, bool allow_dims) {
    while (K == TK_AT) skip_annotation(p);
    Node *t;
    if (is_prim_tok(K)) {
        t = node_new(N_PRIMTYPE, TOK.pos);
        t->op = (uint8_t)prim_ty(K);
        next(p);
    } else if (K == TK_void) {
        t = node_new(N_PRIMTYPE, TOK.pos);
        t->op = TY_VOID;
        next(p);
        return t;
    } else if (K == TK_IDENT) {
        t = node_new(N_TYPE, TOK.pos);
        char buf[256];
        size_t n = 0;
        Node *args = NULL;
        for (;;) {
            const char *id = TOK.name;
            size_t l = strlen(id);
            if (n + l + 2 >= sizeof buf) { if (soft) return NULL; jc_error(TOK.pos, "name too long"); }
            if (n) buf[n++] = '.';
            memcpy(buf + n, id, l);
            n += l;
            next(p);
            if (K == TK_LT) {
                args = type_args(p, soft);
                if (!args && soft) return NULL;
                if (args == (Node *)1) args = NULL, t->flags |= NF_DIAMOND;
            }
            if (K == TK_DOT) {
                Lexer save = p->L;
                next(p);
                while (K == TK_AT) skip_annotation(p);
                if (K == TK_IDENT) { if (args) args = NULL; continue; }   /* Outer<T>.Inner: drop outer args */
                p->L = save;
            }
            break;
        }
        t->name = nm(buf, n);
        t->a = args;
    } else {
        if (soft) return NULL;
        jc_error(TOK.pos, "type expected but found '%s'", tok_name(K));
    }
    if (allow_dims) {
        while (K == TK_LBRACK) {
            Lexer save = p->L;
            next(p);
            if (K != TK_RBRACK) { p->L = save; break; }
            next(p);
            t->u.i++;
        }
    }
    return t;
}
static Node *parse_type(P *p) { return parse_type_x(p, false, true); }

/* returns list, (Node*)1 for diamond '<>', NULL on soft failure */
static Node *type_args(P *p, bool soft) {
    expect(p, TK_LT);
    if (K == TK_GT) { next(p); return (Node *)1; }
    Node *head = NULL, **tail = &head;
    for (;;) {
        Node *a;
        while (K == TK_AT) skip_annotation(p);
        if (K == TK_QUES) {
            a = node_new(N_TYPE, TOK.pos);
            a->name = nmc("?");
            next(p);
            if (K == TK_extends || K == TK_super) {
                a->op = K == TK_super;
                next(p);
                a->b = parse_type_x(p, soft, true);
                if (!a->b) return NULL;
            }
        } else {
            a = parse_type_x(p, soft, true);
            if (!a) return NULL;
        }
        *tail = a;
        tail = &a->next;
        if (K == TK_COMMA) { next(p); continue; }
        if (K == TK_GT || K == TK_SHR || K == TK_USHR || K == TK_GE || K == TK_SHREQ || K == TK_USHREQ) { expect_gt(p); break; }
        if (soft) return NULL;
        jc_error(TOK.pos, "'>' expected");
    }
    return head;
}

static Node *type_params(P *p) {
    Node *head = NULL, **tail = &head;
    expect(p, TK_LT);
    for (;;) {
        while (K == TK_AT) skip_annotation(p);
        Node *tp = node_new(N_TPARAM, TOK.pos);
        tp->name = ident(p);
        if (accept(p, TK_extends)) {
            tp->a = parse_type(p);
            while (accept(p, TK_AMP)) parse_type(p);   /* extra bounds ignored */
        }
        *tail = tp;
        tail = &tp->next;
        if (!accept(p, TK_COMMA)) break;
    }
    expect_gt(p);
    return head;
}

/* ------------------------------------------------------------------ expressions */

static Node *expr(P *p);
static Node *block(P *p);
static Node *statement(P *p);
static Node *class_body(P *p, Node *cd);
static Node *class_decl(P *p, uint16_t mods, uint32_t pos);

static Node *args(P *p) {
    expect(p, TK_LPAREN);
    Node *head = NULL, **tail = &head;
    if (K != TK_RPAREN) {
        for (;;) {
            Node *e = expr(p);
            *tail = e;
            tail = &e->next;
            if (!accept(p, TK_COMMA)) break;
        }
    }
    expect(p, TK_RPAREN);
    return head;
}

static Node *array_init(P *p) {
    Node *n = node_new(N_ARRAYINIT, TOK.pos);
    expect(p, TK_LBRACE);
    Node **tail = &n->a;
    while (K != TK_RBRACE) {
        Node *e = K == TK_LBRACE ? array_init(p) : expr(p);
        *tail = e;
        tail = &e->next;
        if (!accept(p, TK_COMMA)) break;
    }
    expect(p, TK_RBRACE);
    return n;
}

static Node *lambda_body(P *p, Node *lam) {
    expect(p, TK_ARROW);
    if (K == TK_LBRACE) lam->b = block(p);
    else { lam->b = expr(p); lam->flags |= NF_EXPRBODY; }
    return lam;
}

/* after '(' : is this a lambda parameter list? (scan to matching ')' then check '->') */
static bool paren_is_lambda(P *p) {
    Lexer save = p->L;
    int depth = 1;
    next(p);   /* past '(' */
    while (depth > 0 && K != TK_EOF) {
        if (K == TK_LPAREN) depth++;
        else if (K == TK_RPAREN) depth--;
        if (depth > 0) next(p);
    }
    bool r = false;
    if (K == TK_RPAREN) { next(p); r = K == TK_ARROW; }
    p->L = save;
    return r;
}

static Node *lambda_params(P *p, uint32_t pos) {
    Node *lam = node_new(N_LAMBDA, pos);
    expect(p, TK_LPAREN);
    Node **tail = &lam->a;
    while (K != TK_RPAREN) {
        modifiers(p);
        Node *prm = node_new(N_PARAM, TOK.pos);
        /* either "ident" or "Type ident" */
        Lexer save = p->L;
        if (K == TK_IDENT) {
            next(p);
            if (K == TK_COMMA || K == TK_RPAREN) { prm->name = save.tok.name; goto have; }
            p->L = save;
        }
        if (is_ident(p, "var")) { next(p); prm->name = ident(p); goto have; }
        prm->a = parse_type(p);
        if (accept(p, TK_ELLIPSIS)) { prm->flags |= NF_VARARGS; prm->a->u.i++; }
        prm->name = ident(p);
    have:
        *tail = prm;
        tail = &prm->next;
        if (!accept(p, TK_COMMA)) break;
    }
    expect(p, TK_RPAREN);
    return lambda_body(p, lam);
}

/* can this token start an operand after a cast "(Type)"? */
static bool cast_follows(int k) {
    switch (k) {
    case TK_IDENT: case TK_INT: case TK_LONG: case TK_FLOAT: case TK_DOUBLE: case TK_CHAR:
    case TK_STRING: case TK_true: case TK_false: case TK_null: case TK_this: case TK_super:
    case TK_new: case TK_LPAREN: case TK_NOT: case TK_TILDE: case TK_switch:
        return true;
    }
    return is_prim_tok(k);
}

static Node *switch_body(P *p, Node *sw, bool is_expr);

static Node *creator(P *p, uint32_t pos, Node *outer) {
    /* after 'new' */
    if (K == TK_LT) type_args(p, false);      /* constructor type args: ignored */
    Node *t = parse_type_x(p, false, false);
    if (K == TK_LBRACK) {
        Node *n = node_new(N_NEWARRAY, pos);
        n->a = t;
        Node **tail = &n->b;
        while (K == TK_LBRACK) {
            next(p);
            if (K == TK_RBRACK) { next(p); n->u.i++; continue; }
            if (n->u.i) jc_error(TOK.pos, "']' expected");
            Node *e = expr(p);
            expect(p, TK_RBRACK);
            *tail = e;
            tail = &e->next;
        }
        if (K == TK_LBRACE) {
            if (n->b) jc_error(TOK.pos, "array creation with both dimension expression and initialization");
            n->c = array_init(p);
        } else if (!n->b) jc_error(TOK.pos, "array dimension missing");
        return n;
    }
    Node *n = node_new(N_NEW, pos);
    n->a = t;
    n->d = outer;
    n->b = args(p);
    if (K == TK_LBRACE) {
        Node *cd = node_new(N_CLASSDECL, TOK.pos);
        cd->op = TK_class;
        cd->name = NULL;     /* anonymous */
        class_body(p, cd);
        n->c = cd;
    }
    return n;
}

static Node *primary(P *p) {
    uint32_t pos = TOK.pos;
    Node *n;
    switch (K) {
    case TK_INT: n = node_new(N_LITERAL, pos); n->op = TY_INT; n->u.i = TOK.ival; next(p); return n;
    case TK_LONG: n = node_new(N_LITERAL, pos); n->op = TY_LONG; n->u.i = TOK.ival; next(p); return n;
    case TK_FLOAT: n = node_new(N_LITERAL, pos); n->op = TY_FLOAT; n->u.d = TOK.dval; next(p); return n;
    case TK_DOUBLE: n = node_new(N_LITERAL, pos); n->op = TY_DOUBLE; n->u.d = TOK.dval; next(p); return n;
    case TK_CHAR: n = node_new(N_LITERAL, pos); n->op = TY_CHAR; n->u.i = TOK.ival; next(p); return n;
    case TK_true: case TK_false:
        n = node_new(N_LITERAL, pos); n->op = TY_BOOLEAN; n->u.i = K == TK_true; next(p); return n;
    case TK_null: n = node_new(N_LITERAL, pos); n->op = TY_NULL; next(p); return n;
    case TK_STRING:
        n = node_new(N_LITERAL, pos);
        n->op = TY_CLASS;
        n->u.str.s = TOK.str;
        n->u.str.n = TOK.slen;
        next(p);
        return n;
    case TK_this:
        next(p);
        if (K == TK_LPAREN) {
            n = node_new(N_EXPLICIT_CTOR, pos);
            n->op = TK_this;
            n->b = args(p);
            return n;
        }
        return node_new(N_THIS, pos);
    case TK_super:
        next(p);
        if (K == TK_LPAREN) {
            n = node_new(N_EXPLICIT_CTOR, pos);
            n->op = TK_super;
            n->b = args(p);
            return n;
        }
        n = node_new(N_SUPER, pos);
        if (K == TK_COLONCOLON) return n;
        if (K != TK_DOT) jc_error(TOK.pos, "'.' expected after super");
        return n;
    case TK_new:
        next(p);
        return creator(p, pos, NULL);
    case TK_switch: {
        next(p);
        n = node_new(N_SWITCHEXPR, pos);
        expect(p, TK_LPAREN);
        n->a = expr(p);
        expect(p, TK_RPAREN);
        return switch_body(p, n, true);
    }
    case TK_LPAREN: {
        if (paren_is_lambda(p)) return lambda_params(p, pos);
        /* cast? */
        Lexer save = p->L;
        next(p);
        if (is_prim_tok(K)) {
            Node *t = parse_type(p);
            expect(p, TK_RPAREN);
            n = node_new(N_CAST, pos);
            n->a = t;
            n->b = NULL;
            /* operand: unary expression */
            extern Node *jc_parse_unary(P *p);
            n->b = jc_parse_unary(p);
            return n;
        }
        if (K == TK_IDENT) {
            Pool *pl = jc_pool;
            Node *t = parse_type_x(p, true, true);
            while (t && K == TK_AMP) { next(p); if (!parse_type_x(p, true, true)) t = NULL; }  /* intersection casts */
            if (t && K == TK_RPAREN) {
                next(p);
                if (cast_follows(K)) {
                    n = node_new(N_CAST, pos);
                    n->a = t;
                    extern Node *jc_parse_unary(P *p);
                    n->b = jc_parse_unary(p);
                    return n;
                }
            }
            (void)pl;
        }
        p->L = save;
        next(p);
        n = expr(p);
        expect(p, TK_RPAREN);
        n->flags |= NF_PAREN;
        return n;
    }
    case TK_IDENT: {
        const char *id = TOK.name;
        next(p);
        if (K == TK_ARROW && !p->in_case_label) {
            n = node_new(N_LAMBDA, pos);
            Node *prm = node_new(N_PARAM, pos);
            prm->name = id;
            n->a = prm;
            return lambda_body(p, n);
        }
        if (K == TK_LPAREN) {
            n = node_new(N_CALL, pos);
            n->name = id;
            n->b = args(p);
            return n;
        }
        n = node_new(N_NAME, pos);
        n->name = id;
        return n;
    }
    case TK_LT: {
        /* <T>method(...) unqualified generic call */
        Node *ta = type_args(p, false);
        n = node_new(N_CALL, pos);
        n->c = ta == (Node *)1 ? NULL : ta;
        n->name = ident(p);
        n->b = args(p);
        return n;
    }
    default:
        if (is_prim_tok(K) || K == TK_void) {
            /* int.class, int[].class, int[]::new */
            Node *t = parse_type(p);
            if (K == TK_COLONCOLON) return t;
            expect(p, TK_DOT);
            expect(p, TK_class);
            n = node_new(N_CLASSLIT, pos);
            n->a = t;
            return n;
        }
        jc_error(pos, "illegal start of expression: '%s'", tok_name(K));
    }
}

/* convert a name/field-access expression to a type node (for X[].class, X[]::new) */
static Node *expr_to_type(Node *e) {
    char buf[256];
    size_t n = 0;
    const char *parts[32];
    int np = 0;
    Node *x = e;
    while (x->kind == N_FIELD && np < 32) { parts[np++] = x->name; x = x->a; }
    if (x->kind != N_NAME) jc_error(e->pos, "type expected");
    parts[np++] = x->name;
    for (int i = np - 1; i >= 0; i--) {
        size_t l = strlen(parts[i]);
        if (n + l + 2 >= sizeof buf) break;
        if (n) buf[n++] = '.';
        memcpy(buf + n, parts[i], l);
        n += l;
    }
    Node *t = node_new(N_TYPE, e->pos);
    t->name = nm(buf, n);
    return t;
}

static Node *postfix(P *p, Node *n) {
    for (;;) {
        uint32_t pos = TOK.pos;
        if (K == TK_DOT) {
            next(p);
            if (K == TK_new) {          /* outer.new Inner() */
                next(p);
                n = creator(p, pos, n);
                continue;
            }
            if (K == TK_class) {
                next(p);
                Node *c = node_new(N_CLASSLIT, pos);
                c->a = expr_to_type(n);
                n = c;
                continue;
            }
            if (K == TK_this) {
                next(p);
                Node *t = node_new(N_THIS, pos);
                t->a = expr_to_type(n);
                n = t;
                continue;
            }
            if (K == TK_super) {        /* Iface.super.m() */
                next(p);
                Node *t = node_new(N_SUPER, pos);
                t->a = expr_to_type(n);
                n = t;
                continue;
            }
            Node *targs = NULL;
            if (K == TK_LT) { targs = type_args(p, false); if (targs == (Node *)1) targs = NULL; }
            const char *id = ident(p);
            if (K == TK_LPAREN) {
                Node *c = node_new(N_CALL, pos);
                c->a = n;
                c->name = id;
                c->c = targs;
                c->b = args(p);
                n = c;
            } else {
                Node *f = node_new(N_FIELD, pos);
                f->a = n;
                f->name = id;
                n = f;
            }
        } else if (K == TK_LBRACK) {
            /* array type for X[].class / X[]::new ? */
            Lexer save = p->L;
            next(p);
            if (K == TK_RBRACK) {
                Node *t = expr_to_type(n);
                p->L = save;
                while (K == TK_LBRACK) { next(p); expect(p, TK_RBRACK); t->u.i++; }
                if (K == TK_COLONCOLON) { n = t; continue; }
                expect(p, TK_DOT);
                expect(p, TK_class);
                Node *c = node_new(N_CLASSLIT, pos);
                c->a = t;
                n = c;
                continue;
            }
            Node *ix = node_new(N_INDEX, pos);
            ix->a = n;
            ix->b = expr(p);
            expect(p, TK_RBRACK);
            n = ix;
        } else if (K == TK_COLONCOLON) {
            next(p);
            Node *m = node_new(N_METHODREF, pos);
            m->a = n;
            if (K == TK_new) { next(p); m->name = nmc("<init>"); }
            else m->name = ident(p);
            n = m;
        } else if (K == TK_INC || K == TK_DEC) {
            Node *u = node_new(N_UNARY, pos);
            u->op = (uint8_t)K;
            u->flags |= NF_POSTFIX;
            u->a = n;
            next(p);
            n = u;
        } else return n;
    }
}

Node *jc_parse_unary(P *p) {
    uint32_t pos = TOK.pos;
    switch (K) {
    case TK_PLUS: case TK_MINUS: case TK_NOT: case TK_TILDE: case TK_INC: case TK_DEC: {
        int op = K;
        next(p);
        /* fold negative literals so that -2147483648 works */
        if (op == TK_MINUS && (K == TK_INT || K == TK_LONG)) {
            Node *lit = primary(p);
            lit->u.i = -lit->u.i;
            if (lit->op == TY_INT) lit->u.i = (int32_t)lit->u.i;
            lit->pos = pos;
            return postfix(p, lit);
        }
        Node *u = node_new(N_UNARY, pos);
        u->op = (uint8_t)op;
        u->a = jc_parse_unary(p);
        return u;
    }
    }
    Node *n = primary(p);
    return postfix(p, n);
}

static int binprec(int k) {
    switch (k) {
    case TK_OROR: return 1;
    case TK_ANDAND: return 2;
    case TK_BAR: return 3;
    case TK_CARET: return 4;
    case TK_AMP: return 5;
    case TK_EQ: case TK_NE: return 6;
    case TK_LT: case TK_GT: case TK_LE: case TK_GE: case TK_instanceof: return 7;
    case TK_SHL: case TK_SHR: case TK_USHR: return 8;
    case TK_PLUS: case TK_MINUS: return 9;
    case TK_STAR: case TK_SLASH: case TK_PERCENT: return 10;
    }
    return 0;
}

static Node *binary(P *p, int minprec) {
    Node *l = jc_parse_unary(p);
    for (;;) {
        int k = K, pr = binprec(k);
        if (!pr || pr < minprec) return l;
        uint32_t pos = TOK.pos;
        next(p);
        if (k == TK_instanceof) {
            Node *n = node_new(N_INSTANCEOF, pos);
            n->a = l;
            accept(p, TK_final);
            n->b = parse_type(p);
            if (K == TK_IDENT) n->name = ident(p);    /* pattern */
            l = n;
            continue;
        }
        Node *r = binary(p, pr + 1);
        Node *n = node_new(N_BINARY, pos);
        n->op = (uint8_t)k;
        n->a = l;
        n->b = r;
        l = n;
    }
}

static bool is_assign_op(int k) {
    return k == TK_ASSIGN || (k >= TK_PLUSEQ && k <= TK_USHREQ);
}

static Node *expr(P *p) {
    Node *c = binary(p, 1);
    if (K == TK_QUES) {
        uint32_t pos = TOK.pos;
        next(p);
        Node *n = node_new(N_COND, pos);
        n->a = c;
        n->b = expr(p);
        expect(p, TK_COLON);
        n->c = expr(p);   /* right assoc: lambda / conditional / assignment allowed */
        return n;
    }
    if (is_assign_op(K)) {
        uint32_t pos = TOK.pos;
        Node *n = node_new(N_ASSIGN, pos);
        n->op = (uint8_t)K;
        next(p);
        n->a = c;
        n->b = expr(p);
        return n;
    }
    return c;
}

/* ------------------------------------------------------------------ statements */

static Node *local_var_rest(P *p, Node *type, uint16_t mods, uint32_t pos) {
    Node *lv = node_new(N_LOCALVAR, pos);
    lv->a = type;
    lv->mods = mods;
    Node **tail = &lv->b;
    for (;;) {
        Node *d = node_new(N_VARDECL, TOK.pos);
        d->name = ident(p);
        while (K == TK_LBRACK) { next(p); expect(p, TK_RBRACK); d->u.i++; }
        if (accept(p, TK_ASSIGN)) d->a = K == TK_LBRACE ? array_init(p) : expr(p);
        *tail = d;
        tail = &d->next;
        if (!accept(p, TK_COMMA)) break;
    }
    return lv;
}

/* speculative: does a local variable declaration start here? returns type node or NULL */
static Node *try_local_decl_type(P *p) {
    if (is_prim_tok(K)) return parse_type(p);
    if (K != TK_IDENT) return NULL;
    Lexer save = p->L;
    if (is_ident(p, "var")) {
        next(p);
        if (K == TK_IDENT) return node_new(N_VAR_TYPE, save.tok.pos);
        p->L = save;
        return NULL;
    }
    Node *t = parse_type_x(p, true, true);
    if (t && K == TK_IDENT) {
        Lexer s2 = p->L;
        next(p);
        int k = K;
        p->L = s2;
        if (k == TK_ASSIGN || k == TK_SEMI || k == TK_COMMA || k == TK_LBRACK || k == TK_COLON) return t;
    }
    p->L = save;
    return NULL;
}

static Node *switch_body(P *p, Node *sw, bool is_expr) {
    expect(p, TK_LBRACE);
    Node **tail = &sw->b;
    while (K != TK_RBRACE) {
        Node *c = node_new(N_CASE, TOK.pos);
        if (accept(p, TK_default)) {
            c->a = NULL;
        } else {
            expect(p, TK_case);
            Node **lt = &c->a;
            for (;;) {
                Node *e;
                if (K == TK_null) { e = primary(p); }
                else if (K == TK_default) { next(p); e = node_new(N_EMPTY, TOK.pos); }   /* case null, default */
                else { p->in_case_label = true; e = binary(p, 1); p->in_case_label = false; }   /* no '?:' or lambdas in labels */
                *lt = e;
                lt = &e->next;
                if (!accept(p, TK_COMMA)) break;
            }
        }
        if (accept(p, TK_ARROW)) {
            c->flags |= NF_ARROW;
            if (K == TK_LBRACE) c->b = block(p);
            else if (K == TK_throw) c->b = statement(p);
            else {
                Node *es = node_new(is_expr ? N_YIELD : N_EXPRSTMT, TOK.pos);
                es->a = expr(p);
                expect(p, TK_SEMI);
                c->b = es;
            }
        } else {
            expect(p, TK_COLON);
            Node **st = &c->b;
            while (K != TK_case && K != TK_default && K != TK_RBRACE) {
                Node *s = statement(p);
                *st = s;
                st = &s->next;
            }
        }
        *tail = c;
        tail = &c->next;
    }
    expect(p, TK_RBRACE);
    return sw;
}

static Node *block(P *p) {
    Node *b = node_new(N_BLOCK, TOK.pos);
    expect(p, TK_LBRACE);
    Node **tail = &b->a;
    while (K != TK_RBRACE) {
        if (K == TK_EOF) jc_error(TOK.pos, "reached end of file while parsing");
        Node *s = statement(p);
        *tail = s;
        tail = &s->next;
    }
    b->u.i = TOK.pos;    /* position of '}' */
    next(p);
    return b;
}

static Node *statement(P *p) {
    uint32_t pos = TOK.pos;
    Node *n;
    switch (K) {
    case TK_LBRACE: return block(p);
    case TK_SEMI: next(p); return node_new(N_EMPTY, pos);
    case TK_if:
        next(p);
        n = node_new(N_IF, pos);
        expect(p, TK_LPAREN);
        n->a = expr(p);
        expect(p, TK_RPAREN);
        n->b = statement(p);
        if (accept(p, TK_else)) n->c = statement(p);
        return n;
    case TK_while:
        next(p);
        n = node_new(N_WHILE, pos);
        expect(p, TK_LPAREN);
        n->a = expr(p);
        expect(p, TK_RPAREN);
        n->b = statement(p);
        return n;
    case TK_do:
        next(p);
        n = node_new(N_DOWHILE, pos);
        n->b = statement(p);
        expect(p, TK_while);
        expect(p, TK_LPAREN);
        n->a = expr(p);
        expect(p, TK_RPAREN);
        expect(p, TK_SEMI);
        return n;
    case TK_for: {
        next(p);
        expect(p, TK_LPAREN);
        uint16_t mods = modifiers(p);
        uint32_t tpos = TOK.pos;
        Node *t = K != TK_SEMI ? try_local_decl_type(p) : NULL;
        if (t && K == TK_IDENT) {
            Lexer save = p->L;
            const char *vn = ident(p);
            if (K == TK_COLON) {
                next(p);
                n = node_new(N_FOREACH, pos);
                Node *lv = node_new(N_LOCALVAR, tpos);
                lv->a = t;
                lv->mods = mods;
                Node *d = node_new(N_VARDECL, save.tok.pos);
                d->name = vn;
                lv->b = d;
                n->a = lv;
                n->b = expr(p);
                expect(p, TK_RPAREN);
                n->d = statement(p);
                return n;
            }
            p->L = save;
        }
        n = node_new(N_FOR, pos);
        if (t) {
            n->a = local_var_rest(p, t, mods, tpos);
        } else if (K != TK_SEMI) {
            Node **tail = &n->a;
            for (;;) {
                Node *es = node_new(N_EXPRSTMT, TOK.pos);
                es->a = expr(p);
                *tail = es;
                tail = &es->next;
                if (!accept(p, TK_COMMA)) break;
            }
        }
        expect(p, TK_SEMI);
        if (K != TK_SEMI) n->b = expr(p);
        expect(p, TK_SEMI);
        if (K != TK_RPAREN) {
            Node **tail = &n->c;
            for (;;) {
                Node *es = node_new(N_EXPRSTMT, TOK.pos);
                es->a = expr(p);
                *tail = es;
                tail = &es->next;
                if (!accept(p, TK_COMMA)) break;
            }
        }
        expect(p, TK_RPAREN);
        n->d = statement(p);
        return n;
    }
    case TK_return:
        next(p);
        n = node_new(N_RETURN, pos);
        if (K != TK_SEMI) n->a = expr(p);
        expect(p, TK_SEMI);
        return n;
    case TK_break: case TK_continue:
        n = node_new(K == TK_break ? N_BREAK : N_CONTINUE, pos);
        next(p);
        if (K == TK_IDENT) n->name = ident(p);
        expect(p, TK_SEMI);
        return n;
    case TK_throw:
        next(p);
        n = node_new(N_THROW, pos);
        n->a = expr(p);
        expect(p, TK_SEMI);
        return n;
    case TK_try: {
        next(p);
        n = node_new(N_TRY, pos);
        if (accept(p, TK_LPAREN)) {
            Node **tail = &n->d;
            while (K != TK_RPAREN) {
                uint16_t mods = modifiers(p);
                uint32_t rp = TOK.pos;
                Node *t = try_local_decl_type(p);
                Node *r;
                if (t) r = local_var_rest(p, t, mods, rp);
                else { r = node_new(N_EXPRSTMT, rp); r->a = expr(p); }   /* existing variable */
                *tail = r;
                tail = &r->next;
                if (!accept(p, TK_SEMI)) break;
            }
            expect(p, TK_RPAREN);
        }
        n->a = block(p);
        Node **tail = &n->b;
        while (K == TK_catch) {
            Node *c = node_new(N_CATCH, TOK.pos);
            next(p);
            expect(p, TK_LPAREN);
            modifiers(p);
            Node **tt = &c->a;
            for (;;) {
                Node *t = parse_type(p);
                *tt = t;
                tt = &t->next;
                if (!accept(p, TK_BAR)) break;
            }
            c->name = ident(p);
            expect(p, TK_RPAREN);
            c->b = block(p);
            *tail = c;
            tail = &c->next;
        }
        if (accept(p, TK_finally)) n->c = block(p);
        if (!n->b && !n->c && !n->d) jc_error(pos, "'try' without 'catch' or 'finally'");
        return n;
    }
    case TK_switch:
        next(p);
        n = node_new(N_SWITCH, pos);
        expect(p, TK_LPAREN);
        n->a = expr(p);
        expect(p, TK_RPAREN);
        switch_body(p, n, false);
        return n;
    case TK_synchronized:
        next(p);
        n = node_new(N_SYNC, pos);
        expect(p, TK_LPAREN);
        n->a = expr(p);
        expect(p, TK_RPAREN);
        n->b = block(p);
        return n;
    case TK_assert:
        next(p);
        n = node_new(N_ASSERT, pos);
        n->a = expr(p);
        if (accept(p, TK_COLON)) n->b = expr(p);
        expect(p, TK_SEMI);
        return n;
    case TK_class: case TK_interface: case TK_enum: case TK_abstract: case TK_final: case TK_static:
    case TK_AT: {
        uint16_t mods = modifiers(p);
        if (K == TK_class || K == TK_interface || K == TK_enum || is_ident(p, "record")) {
            Node *lc = node_new(N_LOCALCLASS, pos);
            Lexer save = p->L;
            if (is_ident(p, "record")) { next(p); if (K != TK_IDENT) { p->L = save; goto local_var; } p->L = save; }
            lc->u.p = class_decl(p, mods, pos);
            return lc;
        }
    local_var: {
        Node *t = try_local_decl_type(p);
        if (!t) t = parse_type(p);
        n = local_var_rest(p, t, mods, pos);
        expect(p, TK_SEMI);
        return n;
    }
    }
    default:
        break;
    }
    if (K == TK_IDENT) {
        /* labeled statement? */
        Lexer save = p->L;
        const char *id = TOK.name;
        next(p);
        if (K == TK_COLON) {
            next(p);
            n = node_new(N_LABELED, pos);
            n->name = id;
            n->a = statement(p);
            return n;
        }
        if (!strcmp(id, "yield") && K != TK_ASSIGN && K != TK_DOT && K != TK_LPAREN && K != TK_LBRACK &&
            K != TK_INC && K != TK_DEC) {
            n = node_new(N_YIELD, pos);
            n->a = expr(p);
            expect(p, TK_SEMI);
            return n;
        }
        if (!strcmp(id, "record") && K == TK_IDENT) {
            p->L = save;
            Node *lc = node_new(N_LOCALCLASS, pos);
            lc->u.p = class_decl(p, 0, pos);
            return lc;
        }
        p->L = save;
    }
    {
        Node *t = try_local_decl_type(p);
        if (t) {
            n = local_var_rest(p, t, 0, pos);
            expect(p, TK_SEMI);
            return n;
        }
    }
    n = node_new(N_EXPRSTMT, pos);
    n->a = expr(p);
    switch (n->a->kind) {
    case N_ASSIGN: case N_CALL: case N_NEW: case N_EXPLICIT_CTOR: break;
    case N_UNARY:
        if (n->a->op == TK_INC || n->a->op == TK_DEC) break;
        /* fall through */
    default:
        jc_error(pos, "not a statement");
    }
    expect(p, TK_SEMI);
    return n;
}

/* ------------------------------------------------------------------ declarations */

/* remember a {...} body as a span */
static Span body_span(P *p) {
    Span s;
    s.pos = TOK.pos;
    s.start = TOK.off;
    if (K != TK_LBRACE) jc_error(TOK.pos, "'{' expected");
    skip_balanced(p);
    s.end = p->L.prev_end;
    return s;
}

/* skip an expression (field initialiser) and remember its span */
static Span expr_span(P *p) {
    Span s;
    s.pos = TOK.pos;
    s.start = TOK.off;
    Pool *saved = jc_pool;
    jc_pool = pool_new();
    if (K == TK_LBRACE) array_init(p); else expr(p);
    pool_free(jc_pool);
    jc_pool = saved;
    s.end = p->L.prev_end;
    return s;
}

static Node *params(P *p) {
    expect(p, TK_LPAREN);
    Node *head = NULL, **tail = &head;
    while (K != TK_RPAREN) {
        modifiers(p);
        Node *prm = node_new(N_PARAM, TOK.pos);
        prm->a = parse_type(p);
        if (accept(p, TK_ELLIPSIS)) { prm->flags |= NF_VARARGS; prm->a->u.i++; }
        if (K == TK_this) { next(p); if (!accept(p, TK_COMMA)) break; continue; }   /* receiver parameter */
        prm->name = ident(p);
        while (K == TK_LBRACK) { next(p); expect(p, TK_RBRACK); prm->a->u.i++; }
        *tail = prm;
        tail = &prm->next;
        if (!accept(p, TK_COMMA)) break;
    }
    expect(p, TK_RPAREN);
    return head;
}

static void member(P *p, Node *cd, Node ***tail) {
    uint32_t pos = TOK.pos;
    if (accept(p, TK_SEMI)) return;
    uint16_t mods = modifiers(p);
    Node *m;
    if (K == TK_LBRACE) {
        m = node_new(N_INITBLOCK, pos);
        m->mods = mods;
        m->u.span = body_span(p);
        goto add;
    }
    if (K == TK_class || K == TK_interface || K == TK_enum || (K == TK_AT) ||
        (is_ident(p, "record") && ({ Lexer s = p->L; next(p); bool r = K == TK_IDENT; p->L = s; r; }))) {
        m = class_decl(p, mods, pos);
        goto add;
    }
    Node *tps = NULL;
    if (K == TK_LT) tps = type_params(p);
    /* constructor? */
    if (K == TK_IDENT && cd->name && !strcmp(TOK.name, cd->name)) {
        Lexer save = p->L;
        next(p);
        if (K == TK_LPAREN) {
            m = node_new(N_METHODDECL, pos);
            m->mods = mods;
            m->name = nmc("<init>");
            m->c = tps;
            m->b = params(p);
            if (accept(p, TK_throws)) { do parse_type(p); while (accept(p, TK_COMMA)); }
            m->u.span = body_span(p);
            goto add;
        }
        if (K == TK_LBRACE && cd->op == TK_IDENT) {   /* compact record constructor */
            m = node_new(N_METHODDECL, pos);
            m->mods = mods;
            m->name = nmc("<init>");
            m->flags |= NF_EXPRBODY;   /* marks compact form */
            m->u.span = body_span(p);
            goto add;
        }
        p->L = save;
    }
    Node *t = parse_type(p);
    uint32_t npos = TOK.pos;
    const char *name = ident(p);
    if (K == TK_LPAREN) {
        m = node_new(N_METHODDECL, npos);
        m->mods = mods;
        m->name = name;
        m->a = t;
        m->c = tps;
        m->b = params(p);
        while (K == TK_LBRACK) { next(p); expect(p, TK_RBRACK); t->u.i++; }
        if (accept(p, TK_throws)) { do parse_type(p); while (accept(p, TK_COMMA)); }
        if (K == TK_default) { next(p); expr(p); }   /* annotation element default */
        if (K == TK_LBRACE) m->u.span = body_span(p);
        else expect(p, TK_SEMI);
        goto add;
    }
    /* field(s) */
    m = node_new(N_FIELDDECL, pos);
    m->mods = mods;
    m->a = t;
    {
        Node **dt = &m->b;
        for (;;) {
            Node *d = node_new(N_VARDECL, npos);
            d->name = name;
            while (K == TK_LBRACK) { next(p); expect(p, TK_RBRACK); d->u.i++; }
            if (accept(p, TK_ASSIGN)) {
                Node *sp = node_new(N_SPAN, TOK.pos);
                sp->u.span = expr_span(p);
                d->a = sp;
            }
            *dt = d;
            dt = &d->next;
            if (!accept(p, TK_COMMA)) break;
            npos = TOK.pos;
            name = ident(p);
        }
    }
    expect(p, TK_SEMI);
add:
    **tail = m;
    *tail = &m->next;
}

static Node *class_body(P *p, Node *cd) {
    expect(p, TK_LBRACE);
    Node **tail = &cd->d;
    if (cd->op == TK_enum) {
        /* constants */
        while (K == TK_IDENT || K == TK_AT) {
            while (K == TK_AT) skip_annotation(p);
            Node *ec = node_new(N_ENUMCONST, TOK.pos);
            ec->name = ident(p);
            if (K == TK_LPAREN) {
                ec->u.span.pos = TOK.pos;
                ec->u.span.start = TOK.off;
                skip_balanced(p);
                ec->u.span.end = p->L.prev_end;
                ec->flags |= NF_PAREN;
            }
            if (K == TK_LBRACE) {
                Node *body = node_new(N_CLASSDECL, TOK.pos);
                body->op = TK_class;
                class_body(p, body);
                ec->c = body;
            }
            *tail = ec;
            tail = &ec->next;
            if (!accept(p, TK_COMMA)) break;
        }
        if (K != TK_RBRACE) expect(p, TK_SEMI);
    }
    while (K != TK_RBRACE) {
        if (K == TK_EOF) jc_error(TOK.pos, "reached end of file while parsing");
        member(p, cd, &tail);
    }
    next(p);
    return cd;
}

static Node *class_decl(P *p, uint16_t mods, uint32_t pos) {
    Node *cd = node_new(N_CLASSDECL, pos);
    cd->mods = mods;
    if (K == TK_AT) {             /* annotation type: parse as interface, ignored */
        next(p);
        expect(p, TK_interface);
        cd->op = TK_interface;
        cd->mods |= ACC_ANNOTATION;
    } else if (is_ident(p, "record")) {
        next(p);
        cd->op = TK_IDENT;        /* record marker */
    } else {
        cd->op = (uint8_t)K;
        next(p);
    }
    cd->pos = TOK.pos;
    cd->name = ident(p);
    if (K == TK_LT) cd->a = type_params(p);
    if (cd->op == TK_IDENT) {
        /* record components -> stored as params in a synthetic N_METHODDECL in c? use u.p */
        cd->u.p = params(p);
    }
    if (accept(p, TK_extends)) {
        if (cd->op == TK_interface) {
            Node **t = &cd->b;
            do { Node *x = parse_type(p); *t = x; t = &x->next; } while (accept(p, TK_COMMA));
        } else cd->b = parse_type(p);
    }
    if (accept(p, TK_implements)) {
        Node **t = &cd->c;
        do { Node *x = parse_type(p); *t = x; t = &x->next; } while (accept(p, TK_COMMA));
    }
    if (is_ident(p, "permits")) { next(p); do parse_type(p); while (accept(p, TK_COMMA)); }
    class_body(p, cd);
    return cd;
}

CompUnit *parse_unit(SrcFile *f) {
    P pp = {0}, *p = &pp;
    p->f = f;
    jc_cur_file = f;
    lex_init(&p->L, f->text, f->len, 0, 1, 1);
    CompUnit *cu = jm_alloc(sizeof(CompUnit));
    cu->file = f;
    /* package */
    while (K == TK_AT) skip_annotation(p);
    if (accept(p, TK_package)) {
        char buf[256];
        size_t n = 0;
        for (;;) {
            const char *id = ident(p);
            size_t l = strlen(id);
            if (n + l + 2 < sizeof buf) { if (n) buf[n++] = '/'; memcpy(buf + n, id, l); n += l; }
            if (!accept(p, TK_DOT)) break;
        }
        cu->package = nm(buf, n);
        expect(p, TK_SEMI);
    }
    Import **itail = &cu->imports;
    while (K == TK_import) {
        next(p);
        Import *im = jm_alloc(sizeof(Import));
        im->is_static = accept(p, TK_static);
        char buf[256];
        size_t n = 0;
        const char *last = NULL;
        for (;;) {
            if (K == TK_STAR) { next(p); im->on_demand = 1; break; }
            const char *id = ident(p);
            size_t l = strlen(id);
            if (last) {
                size_t ll = strlen(last);
                if (n + ll + 2 < sizeof buf) { if (n) buf[n++] = '/'; memcpy(buf + n, last, ll); n += ll; }
            }
            last = id;
            (void)l;
            if (!accept(p, TK_DOT)) break;
        }
        if (im->on_demand) {
            /* buf holds all parts except the last ident (= 'last') */
            if (last) {
                size_t ll = strlen(last);
                if (n + ll + 2 < sizeof buf) { if (n) buf[n++] = '/'; memcpy(buf + n, last, ll); n += ll; }
            }
            im->name = nm(buf, n);
            im->member = nmc("*");
        } else if (im->is_static) {
            im->name = nm(buf, n);
            im->member = last;
        } else {
            size_t ll = strlen(last);
            if (n + ll + 2 < sizeof buf) { if (n) buf[n++] = '/'; memcpy(buf + n, last, ll); n += ll; }
            im->name = nm(buf, n);
        }
        expect(p, TK_SEMI);
        *itail = im;
        itail = &im->next;
    }
    Node **ctail = &cu->classes;
    while (K != TK_EOF) {
        if (accept(p, TK_SEMI)) continue;
        uint32_t pos = TOK.pos;
        uint16_t mods = modifiers(p);
        if (K != TK_class && K != TK_interface && K != TK_enum && K != TK_AT && !is_ident(p, "record"))
            jc_error(TOK.pos, "class, interface, enum or record expected");
        Node *cd = class_decl(p, mods, pos);
        *ctail = cd;
        ctail = &cd->next;
    }
    return cu;
}

Node *parse_body(SrcFile *f, Span sp) {
    P pp = {0}, *p = &pp;
    p->f = f;
    p->in_body = true;
    jc_cur_file = f;
    lex_init(&p->L, f->text, sp.end, sp.start, POS_LINE(sp.pos), POS_COL(sp.pos));
    return block(p);
}

Node *parse_expr_span(SrcFile *f, Span sp) {
    P pp = {0}, *p = &pp;
    p->f = f;
    p->in_body = true;
    jc_cur_file = f;
    lex_init(&p->L, f->text, sp.end, sp.start, POS_LINE(sp.pos), POS_COL(sp.pos));
    Node *e = K == TK_LBRACE ? array_init(p) : expr(p);
    if (K != TK_EOF) jc_error(TOK.pos, "unexpected '%s'", tok_name(K));
    return e;
}

Node *parse_args_span(SrcFile *f, Span sp) {
    P pp = {0}, *p = &pp;
    p->f = f;
    p->in_body = true;
    jc_cur_file = f;
    lex_init(&p->L, f->text, sp.end, sp.start, POS_LINE(sp.pos), POS_COL(sp.pos));
    return args(p);
}

/* incremental body parsing: one top-level statement at a time */
struct BodyParser { P p; uint32_t end_pos; bool done; };

BodyParser *body_begin(SrcFile *f, Span sp) {
    BodyParser *bp = palloc(sizeof(BodyParser));
    P *p = &bp->p;
    p->f = f;
    p->in_body = true;
    jc_cur_file = f;
    lex_init(&p->L, f->text, sp.end, sp.start, POS_LINE(sp.pos), POS_COL(sp.pos));
    expect(p, TK_LBRACE);
    return bp;
}

Node *body_next(BodyParser *bp) {
    P *p = &bp->p;
    if (bp->done) return NULL;
    if (K == TK_RBRACE) { bp->end_pos = TOK.pos; bp->done = true; next(p); return NULL; }
    if (K == TK_EOF) jc_error(TOK.pos, "reached end of file while parsing");
    return statement(p);
}

uint32_t body_end_pos(BodyParser *bp) { return bp->end_pos; }
