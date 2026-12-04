/*
 * jc - a small Java compiler for PicoJVM.
 *
 * Compiles the .java files of one folder into .class files. Designed for a
 * few hundred KB of RAM: declarations of all files are kept, method bodies
 * are parsed, attributed and generated one at a time (each in its own memory
 * pool that is released afterwards). Library classes are read lazily from
 * class files (the runtime image in flash, or .class files in the folder).
 *
 * Output class files use version 49 (no stack map frames needed), or 52 when
 * a class contains invokedynamic (lambdas).
 */
#ifndef JC_H
#define JC_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <setjmp.h>

/* ------------------------------------------------------------ memory */

/* All compiler memory comes from one region given by the host program. */
void  jm_init(void *base, size_t size);
void *jm_alloc(size_t n);                 /* zeroed; aborts compile on OOM */
void *jm_realloc(void *p, size_t n);
void  jm_free(void *p);
size_t jm_used(void);
size_t jm_peak(void);

/* Pools: bump allocation in chunks, released together. */
typedef struct Pool Pool;
Pool *pool_new(void);
void *pool_alloc(Pool *p, size_t n);      /* zeroed */
void  pool_free(Pool *p);

/* Current allocation target for AST/types created while compiling a body. */
extern Pool *jc_pool;
extern Pool *jc_method_pool;            /* locals of the current method (outlive statement pools) */
void *palloc(size_t n);                   /* from jc_pool, or permanent if NULL */

/* Interned names (NUL terminated; equal names are equal pointers). */
const char *nm(const char *s, size_t len);
const char *nmc(const char *s);
const char *nmf(const char *fmt, ...);

/* growable byte buffer */
typedef struct { uint8_t *d; uint32_t n, cap; } Buf;
void buf_put(Buf *b, const void *p, uint32_t n);
void buf_u1(Buf *b, int v);
void buf_u2(Buf *b, int v);
void buf_u4(Buf *b, uint32_t v);
void buf_free(Buf *b);

/* ------------------------------------------------------------ errors */

typedef struct SrcFile {
    const char *path;      /* full path */
    const char *name;      /* file name */
    char       *text;      /* source (kept while compiling) */
    uint32_t    len;
} SrcFile;

typedef struct {
    char     msg[160];
    char     file[128];
    int      line, col;
} JcError;

extern JcError jc_err;
extern jmp_buf jc_abort;
extern SrcFile *jc_cur_file;
void jc_error(uint32_t pos, const char *fmt, ...) __attribute__((noreturn));
void jc_fatal(const char *fmt, ...) __attribute__((noreturn));

#define POS(line, col) (((uint32_t)(line) << 10) | ((col) > 1023 ? 1023 : (uint32_t)(col)))
#define POS_LINE(p) ((int)((p) >> 10))
#define POS_COL(p) ((int)((p) & 1023))

/* ------------------------------------------------------------ lexer */

enum {
    TK_EOF, TK_IDENT, TK_INT, TK_LONG, TK_FLOAT, TK_DOUBLE, TK_CHAR, TK_STRING,
    /* keywords */
    TK_abstract, TK_assert, TK_boolean, TK_break, TK_byte, TK_case, TK_catch, TK_char,
    TK_class, TK_const, TK_continue, TK_default, TK_do, TK_double, TK_else, TK_enum,
    TK_extends, TK_final, TK_finally, TK_float, TK_for, TK_goto, TK_if, TK_implements,
    TK_import, TK_instanceof, TK_int, TK_interface, TK_long, TK_native, TK_new,
    TK_package, TK_private, TK_protected, TK_public, TK_return, TK_short, TK_static,
    TK_strictfp, TK_super, TK_switch, TK_synchronized, TK_this, TK_throw, TK_throws,
    TK_transient, TK_try, TK_void, TK_volatile, TK_while, TK_true, TK_false, TK_null,
    TK_LAST_KW = TK_null,
    /* operators / separators */
    TK_LPAREN, TK_RPAREN, TK_LBRACE, TK_RBRACE, TK_LBRACK, TK_RBRACK, TK_SEMI, TK_COMMA,
    TK_DOT, TK_ELLIPSIS, TK_AT, TK_COLONCOLON, TK_ASSIGN, TK_GT, TK_LT, TK_NOT, TK_TILDE,
    TK_QUES, TK_COLON, TK_ARROW, TK_EQ, TK_LE, TK_GE, TK_NE, TK_ANDAND, TK_OROR, TK_INC,
    TK_DEC, TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_AMP, TK_BAR, TK_CARET, TK_PERCENT,
    TK_SHL, TK_SHR, TK_USHR,
    TK_PLUSEQ, TK_MINUSEQ, TK_STAREQ, TK_SLASHEQ, TK_AMPEQ, TK_BAREQ, TK_CARETEQ,
    TK_PERCENTEQ, TK_SHLEQ, TK_SHREQ, TK_USHREQ,
    TK_COUNT
};

typedef struct {
    int      kind;
    uint32_t pos;
    uint32_t off;          /* byte offset of token start */
    const char *name;      /* identifiers (interned) */
    int64_t  ival;
    double   dval;
    const char *str;       /* string literal (modified UTF-8 bytes, may contain NULs) */
    uint32_t slen;
} Token;

typedef struct {
    const char *src;
    uint32_t len, off;
    int line, col;
    Token tok;             /* current token */
    uint32_t prev_end;     /* end offset of previous token */
    uint32_t prev_pos;     /* line/col just after the previous token */
} Lexer;

void lex_init(Lexer *L, const char *src, uint32_t len, uint32_t off, int line, int col);
void lex_next(Lexer *L);
const char *tok_name(int kind);

/* ------------------------------------------------------------ types */

enum {
    TY_VOID, TY_BOOLEAN, TY_BYTE, TY_CHAR, TY_SHORT, TY_INT, TY_LONG, TY_FLOAT, TY_DOUBLE,
    TY_CLASS, TY_ARRAY, TY_TVAR, TY_NULL, TY_ERROR
};

struct JClass;
typedef struct JType {
    uint8_t tag;
    uint8_t nargs;
    struct JClass *cls;            /* TY_CLASS */
    struct JType *elem;            /* TY_ARRAY element; TY_TVAR bound */
    struct JType **args;           /* TY_CLASS type arguments (NULL = raw) */
    const char *name;              /* TY_TVAR */
} JType;

typedef struct TParam {
    const char *name;
    JType *bound;                  /* erasure bound (Object if none) */
} TParam;

typedef struct JField {
    struct JClass *owner;
    const char *name;
    const char *desc;
    uint16_t access;
    uint8_t  has_const, const_done;
    JType   *type;
    int64_t  cival;                /* constant value (int/long/char/bool) */
    double   cdval;
    const char *csval; uint32_t cslen; /* String constant */
    struct Node *decl;             /* source field declaration */
    struct JField *next;
} JField;

typedef struct JMethod {
    struct JClass *owner;
    const char *name;
    const char *desc;
    uint16_t access;
    uint8_t  nparams, varargs;
    uint8_t  ntparams;
    JType   *ret;
    JType  **params;
    TParam  *tparams;
    struct Node *decl;             /* source method declaration */
    struct JMethod *next;
} JMethod;

#define ACC_PUBLIC 0x0001
#define ACC_PRIVATE 0x0002
#define ACC_PROTECTED 0x0004
#define ACC_STATIC 0x0008
#define ACC_FINAL 0x0010
#define ACC_SYNCHRONIZED 0x0020
#define ACC_SUPER 0x0020
#define ACC_VOLATILE 0x0040
#define ACC_BRIDGE 0x0040
#define ACC_TRANSIENT 0x0080
#define ACC_VARARGS 0x0080
#define ACC_NATIVE 0x0100
#define ACC_INTERFACE 0x0200
#define ACC_ABSTRACT 0x0400
#define ACC_STRICT 0x0800
#define ACC_SYNTHETIC 0x1000
#define ACC_ANNOTATION 0x2000
#define ACC_ENUM 0x4000
#define MOD_DEFAULT 0x8000          /* 'default' interface method (source only) */

typedef struct JClass {
    const char *name;              /* internal name, e.g. java/util/List */
    const char *simple;            /* simple name */
    uint16_t access;
    uint8_t  is_source, resolved, members_done, is_local;
    uint8_t  ntparams, nifaces;
    TParam  *tparams;
    JType   *super;                /* generic superclass (NULL for Object / interfaces' super = Object) */
    JType  **ifaces;
    struct JClass *outer;          /* lexically enclosing class (source) */
    /* class file data (library classes) */
    const uint8_t *data;
    uint32_t len;
    const uint32_t *cpoff;
    /* members (source classes; library members are materialised on demand) */
    JField  *fields;
    JMethod *methods;
    struct Node *decl;             /* ClassDecl node (source) */
    SrcFile *file;
    struct JClass *hnext;          /* class table chain */
    /* code generation state */
    int      anon_count, lambda_count;
    uint8_t  has_outer_this;       /* inner class: field this$0 */
    uint8_t  needs_indy;
    struct Local *captures;        /* local/anonymous classes: captured outer locals */
    int      ncaptures;
    struct ClassGen *gen;          /* while being generated */
    struct JClass *next_source;    /* list of source classes */
    void    *scanned;              /* library classes: member names already materialised */
    uint32_t attr_off;             /* library classes: offset of fields_count */
    struct CompUnit *unit;         /* source classes */
    JType   *raw;                  /* cached erased type */
    JMethod *sam;                  /* cached functional interface method */
    uint8_t  sam_done;
} JClass;

extern JType ty_void, ty_boolean, ty_byte, ty_char, ty_short, ty_int, ty_long, ty_float,
             ty_double, ty_null, ty_error;
extern JType *ty_object, *ty_string;

JClass *class_find(const char *internal_name);       /* NULL if unknown */
JClass *class_need(const char *internal_name, uint32_t pos);
void    class_resolve(JClass *c);                     /* super types, type params */
JType  *type_class(JClass *c);                        /* erased/raw class type */
JType  *type_array(JType *elem);
JType  *type_param_class(JClass *c, JType **args, int n);
JType  *type_erasure(JType *t);
bool    type_is_prim(const JType *t);
bool    type_is_numeric(const JType *t);
bool    type_is_ref(const JType *t);
bool    type_is_integral(const JType *t);
bool    type_same(const JType *a, const JType *b);
bool    type_is_subclass(JClass *a, JClass *b);
bool    type_assignable(JType *to, JType *from);       /* widening ref/prim, no boxing */
bool    class_is_interface(JClass *c);
JType  *type_as_super(JType *t, JClass *target);       /* t viewed as target<...> or NULL */
JType  *type_subst(JType *t, TParam *tp, JType **args, int n);
JType  *type_member(JType *recv, JClass *decl_owner, JType *mtype);  /* substitute receiver args */
JType  *type_box(JType *prim);
JType  *type_copy_to(JType *t, Pool *p);
JType  *type_unbox(JType *t);                         /* NULL if not a box */
const char *type_desc(JType *t);
const char *type_str(JType *t);                       /* for error messages */
int     type_slots(const JType *t);
JType  *type_from_desc(const char **p);
JType  *type_from_sig(const char **p, JClass *ctx, TParam *mtp, int nmtp);
const char *method_desc(JType *ret, JType **params, int n);

/* members */
JField  *field_find(JClass *c, const char *name);     /* searches supertypes */
JField  *field_find_own(JClass *c, const char *name);
int      methods_named(JClass *c, const char *name, JMethod **out, int max);  /* incl. supertypes */
JMethod *method_find_exact(JClass *c, const char *name, const char *desc);
JMethod *functional_method(JClass *c);                /* single abstract method or NULL */
void     class_members(JClass *c);                    /* materialise members of a library class */
void     class_abstract_members(JClass *c);           /* materialise only abstract methods */

/* constant pool access for library class data */
const char *cf_utf8(JClass *c, int idx, uint32_t *len);
const char *cf_class_name(JClass *c, int idx);

/* ------------------------------------------------------------ AST */

enum {
    /* types */
    N_TYPE,          /* name = simple or qualified name; a = type args; u.i = dims; b = (unused) */
    N_PRIMTYPE,      /* op = TY_*; u.i = dims */
    N_VAR_TYPE,      /* 'var' */
    /* expressions */
    N_LITERAL,       /* op = TY_* (TY_CLASS for String, TY_NULL) */
    N_NAME,          /* simple identifier: name */
    N_FIELD,         /* a.name */
    N_CALL,          /* a = receiver (or NULL), name, b = args, c = explicit type args */
    N_NEW,           /* a = type, b = args, c = anonymous class body (ClassDecl), d = outer instance */
    N_NEWARRAY,      /* a = elem type, b = dim exprs, u.i = extra dims, c = initializer */
    N_ARRAYINIT,     /* a = elements list */
    N_INDEX,         /* a[b] */
    N_UNARY,         /* op = TK_*, a; flags: postfix */
    N_BINARY,        /* op, a, b */
    N_ASSIGN,        /* op = TK_ASSIGN or compound, a, b */
    N_COND,          /* a ? b : c */
    N_CAST,          /* a = type, b = expr */
    N_INSTANCEOF,    /* a = expr, b = type, name = pattern variable (or NULL) */
    N_THIS,          /* a = qualifier type (Outer.this) */
    N_SUPER,         /* super (only as receiver); a = qualifier */
    N_CLASSLIT,      /* a = type */
    N_LAMBDA,        /* a = params (N_PARAM list), b = body (expr or block) */
    N_METHODREF,     /* a = receiver expr or type, name (or "<init>") */
    N_SWITCHEXPR,    /* a = selector, b = cases */
    /* statements */
    N_BLOCK,         /* a = statements */
    N_LOCALVAR,      /* a = type, b = declarators (N_VARDECL list) */
    N_VARDECL,       /* name, a = init, u.i = extra dims */
    N_EXPRSTMT,      /* a */
    N_IF,            /* a cond, b then, c else */
    N_WHILE,         /* a cond, b body */
    N_DOWHILE,       /* a cond, b body */
    N_FOR,           /* a init list, b cond, c update list, d body */
    N_FOREACH,       /* a = var (N_LOCALVAR), b = iterable, d = body */
    N_RETURN,        /* a */
    N_BREAK,         /* name = label */
    N_CONTINUE,      /* name = label */
    N_THROW,         /* a */
    N_TRY,           /* a = block, b = catches (N_CATCH), c = finally, d = resources */
    N_CATCH,         /* a = types list, name, b = block */
    N_SWITCH,        /* a = selector, b = cases */
    N_CASE,          /* a = labels (NULL = default), b = statements; flags: arrow */
    N_LABELED,       /* name, a = statement */
    N_SYNC,          /* a = lock, b = block */
    N_ASSERT,        /* a cond, b message */
    N_YIELD,         /* a */
    N_LOCALCLASS,    /* u.cls = ClassDecl */
    N_EMPTY,
    N_EXPLICIT_CTOR, /* this(...) / super(...): op = TK_this/TK_super, b = args, a = outer */
    /* declarations */
    N_CLASSDECL,     /* name, mods, op = kind (TK_class/TK_interface/TK_enum/TK_record),
                        a = type params, b = extends (class) / list (interface), c = implements,
                        d = members */
    N_FIELDDECL,     /* mods, a = type, b = declarators */
    N_METHODDECL,    /* mods, name ("<init>" for ctors), a = return type, b = params, c = type params,
                        u.span = body (or 0 if none) */
    N_PARAM,         /* name, a = type, flags = varargs */
    N_TPARAM,        /* name, a = bound */
    N_INITBLOCK,     /* mods (static), u.span = body */
    N_ENUMCONST,     /* name, u.span = args span, c = class body */
    N_SPAN           /* unparsed source span */
};

typedef struct Span { uint32_t start, end; uint32_t pos; } Span;

#define NF_POSTFIX 1
#define NF_ARROW   2
#define NF_VARARGS 4
#define NF_PAREN   8      /* parenthesised expression */
#define NF_EXPRBODY 16    /* lambda with expression body */
#define NF_STATIC_CTX 32
#define NF_DIAMOND 64

typedef struct Node {
    uint8_t  kind, op;
    uint16_t flags;
    uint16_t mods;
    uint32_t pos;
    struct Node *a, *b, *c, *d;
    struct Node *next;
    const char *name;
    JType *type;                   /* attributed type */
    void  *sym;                    /* resolved symbol */
    union {
        int64_t i;
        double  d;
        struct { const char *s; uint32_t n; } str;
        Span    span;
        JClass *cls;
        void   *p;
    } u;
} Node;

Node *node_new(int kind, uint32_t pos);
int   node_count(Node *list);

/* parser */
typedef struct Import {
    const char *name;     /* internal name (class) or package prefix (on demand) */
    const char *member;   /* static import member or "*" */
    uint8_t is_static, on_demand;
    struct Import *next;
} Import;

typedef struct CompUnit {
    SrcFile *file;
    const char *package;  /* internal form "a/b" or NULL */
    Import  *imports;
    Node    *classes;
    struct CompUnit *next;
} CompUnit;

CompUnit *parse_unit(SrcFile *f);                      /* declarations; method bodies as spans */
Node *parse_body(SrcFile *f, Span sp);                  /* method / init block body -> N_BLOCK */
Node *parse_expr_span(SrcFile *f, Span sp);             /* field initialiser */
Node *parse_args_span(SrcFile *f, Span sp);             /* enum constant arguments */
typedef struct BodyParser BodyParser;
BodyParser *body_begin(SrcFile *f, Span sp);            /* statement-at-a-time body parsing */
Node *body_next(BodyParser *bp);                        /* NULL at the closing brace */
uint32_t body_end_pos(BodyParser *bp);

/* ------------------------------------------------------------ driver */

typedef struct {
    const char *dir;              /* folder holding the sources (absolute) */
    const char *out_dir;          /* where to write classes (default = dir) */
    int  verbose;
    /* results */
    int  classes_written;
    char main_class[128];         /* first class with main(String[]) in the primary file */
} JcOptions;

/* Compile all .java files in opt->dir. primary = file whose main class is reported.
 * Returns 0 on success; on error jc_err is filled in. */
int jc_compile(JcOptions *opt, const char *primary);

/* hooks provided by the embedding program */
const uint8_t *jc_find_library_class(const char *name, uint32_t *len, const uint32_t **cpoff);

#endif
