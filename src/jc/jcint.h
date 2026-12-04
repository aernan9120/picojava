/* jc internals shared by attr.c, gen.c and jc.c */
#ifndef JCINT_H
#define JCINT_H

#include "jc.h"

struct Func;

typedef struct Local {
    const char *name;
    JType *type;
    struct Func *owner;
    int    slot;                   /* assigned by the code generator */
    uint32_t pos;
    uint8_t  is_final;
    uint8_t  has_const;            /* final local with constant initialiser */
    int64_t  cival;
    struct Local *next;            /* scope chain */
} Local;

typedef struct Capture {
    Local *l;
    struct Capture *next;
} Capture;

/* a method or lambda body being compiled */
typedef struct Func {
    struct Func *parent;           /* lexically enclosing function */
    JClass  *cls;
    JMethod *m;                    /* NULL for lambdas */
    Node    *lambda;
    uint8_t  is_static;            /* no 'this' available */
    uint8_t  is_ctor;
    uint8_t  captures_this;        /* lambda uses 'this' */
    uint8_t  boundary;             /* method of a local/anonymous class */
    JType   *ret;                  /* return type (NULL: lambda, infer) */
    JType   *inferred_ret;
    Capture *caps;                 /* lambda: captured locals in order */
    int      ncaps;
    int      lambda_id;
    const char *lambda_name;
    struct Func *lambda_queue_next;
} Func;

typedef struct LClass {
    const char *name;
    JClass *cls;
    struct LClass *next;
} LClass;

typedef struct Scope {
    struct Scope *parent;
    Func   *func;
    Local  *locals;
    LClass *lclasses;
} Scope;

/* N_NAME / N_FIELD resolution kinds (Node.op after attribution) */
enum {
    R_NONE, R_LOCAL, R_CAPFIELD,   /* local; captured local read via this.val$x */
    R_FIELD, R_STATIC, R_TYPE, R_PACKAGE, R_LENGTH
};

/* lambda / method reference info (Node.sym of N_LAMBDA after attribution) */
typedef struct LambdaInfo {
    Func    *func;
    JMethod *sam;                  /* functional interface method */
    JType   *iface;                /* functional interface type */
    JType  **ptypes;               /* lambda parameter types */
    JType   *rtype;                /* lambda body return type (erased SAM return if void) */
    Local   *params;
    Local   *bound_recv;           /* method ref with evaluated receiver */
    Node    *bound_expr;
} LambdaInfo;

/* attribution context (attr.c) */
extern Scope   *a_scope;
extern Func    *a_func;
extern JClass  *a_class;
extern CompUnit *a_unit;

/* attr.c */
JType *attr_type(Node *t);                         /* resolve a type node */
JType *attr_expr(Node *e, JType *expected);
void   attr_stmt(Node *s);
void   attr_method_body(Func *f, Node *body, Node *params);
typedef struct AttrSave { Func *f; Scope *s; } AttrSave;
AttrSave attr_body_begin(Func *f, Node *params);
void   attr_body_stmt(Func *f, Node *s, bool first);
void   attr_body_end(AttrSave sv);
extern int jc_lambda_count;
Local *attr_declare_local(const char *name, JType *t, uint32_t pos);
void   attr_push_scope(void);
void   attr_pop_scope(void);
bool   attr_const(Node *e, int64_t *iv, double *dv, const char **sv, uint32_t *sl, JType **ty);
JType *attr_resolve_class_name(const char *name, uint32_t pos, bool soft);
JMethod *attr_find_ctor(JClass *c, Node *args, uint32_t pos, JType **inst);
bool   attr_assign_ok(JType *to, JType *from, Node *e);
void   field_const(JField *f);
JType *lambda_param_type(JType *t);

/* jc.c (driver) */
void   enter_class_members(JClass *c);
JClass *declare_class(Node *cd, JClass *outer, CompUnit *u, const char *name);
void   compile_class(JClass *c);
void   compile_local_class(Node *cd, const char *name);   /* during attribution */
JClass *source_member_class(JClass *outer, const char *simple);

/* gen.c */
typedef struct ClassGen ClassGen;
ClassGen *cg_begin(JClass *c);
void      cg_end(ClassGen *g, const char *out_dir);
void      gen_method(ClassGen *g, JMethod *m, Func *f, Node *body, Node *params);
typedef struct MG MG;
MG       *gen_begin(ClassGen *g, JMethod *m, Func *f, Node *params);
void      gen_prologue(MG *mg, Node *first);     /* constructors: first = explicit this/super call or NULL */
void      gen_body_stmt(MG *mg, Node *s);
void      gen_finish(MG *mg, uint32_t endpos);
void      gen_field(ClassGen *g, JField *f);
void      gen_lambdas(ClassGen *g);
void      gen_queue_lambda(ClassGen *g, Func *f);
int       cg_count_written(void);

/* modes for generated constructor bodies */
extern Node *g_field_inits;        /* driver supplied: instance initialisers for <init> */

bool is_string(JType *t);
bool is_object(JType *t);
JType *unary_promote(JType *t);
JType *binary_promote(JType *a, JType *b);

#endif
