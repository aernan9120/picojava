/*
 * Bytecode generation and class file writing.
 */
#include "jcint.h"
#include "../platform/platform.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define NF_GENRES 128
#define NF_SELFNEW 256

typedef struct NewInfo {
    JType **ptypes;
    Node   *caps;
    int     outer_hops;
    JClass *outer_cls;
} NewInfo;

Node *g_field_inits;

/* ------------------------------------------------------------------ opcodes */
enum {
    NOP = 0, ACONST_NULL = 1, ICONST_0 = 3, LCONST_0 = 9, FCONST_0 = 11, DCONST_0 = 14, BIPUSH = 16,
    SIPUSH = 17, LDC = 18, LDC_W = 19, LDC2_W = 20, ILOAD = 21, LLOAD = 22, FLOAD = 23, DLOAD = 24,
    ALOAD = 25, IALOAD = 46, LALOAD = 47, FALOAD = 48, DALOAD = 49, AALOAD = 50, BALOAD = 51,
    CALOAD = 52, SALOAD = 53, ISTORE = 54, LSTORE = 55, FSTORE = 56, DSTORE = 57, ASTORE = 58,
    IASTORE = 79, LASTORE = 80, FASTORE = 81, DASTORE = 82, AASTORE = 83, BASTORE = 84,
    CASTORE = 85, SASTORE = 86, POP = 87, POP2 = 88, DUP = 89, DUP_X1 = 90, DUP_X2 = 91,
    DUP2 = 92, DUP2_X1 = 93, DUP2_X2 = 94, SWAP = 95, IADD = 96, LADD = 97, FADD = 98, DADD = 99,
    ISUB = 100, IMUL = 104, IDIV = 108, IREM = 112, INEG = 116, ISHL = 120, LSHL = 121, ISHR = 122,
    LSHR = 123, IUSHR = 124, LUSHR = 125, IAND = 126, LAND = 127, IOR = 128, LOR = 129, IXOR = 130,
    LXOR = 131, IINC = 132, I2L = 133, I2F = 134, I2D = 135, L2I = 136, L2F = 137, L2D = 138,
    F2I = 139, F2L = 140, F2D = 141, D2I = 142, D2L = 143, D2F = 144, I2B = 145, I2C = 146,
    I2S = 147, LCMP = 148, FCMPL = 149, FCMPG = 150, DCMPL = 151, DCMPG = 152, IFEQ = 153,
    IFNE = 154, IFLT = 155, IFGE = 156, IFGT = 157, IFLE = 158, IF_ICMPEQ = 159, IF_ICMPNE = 160,
    IF_ICMPLT = 161, IF_ICMPGE = 162, IF_ICMPGT = 163, IF_ICMPLE = 164, IF_ACMPEQ = 165,
    IF_ACMPNE = 166, GOTO = 167, TABLESWITCH = 170, LOOKUPSWITCH = 171, IRETURN = 172,
    LRETURN = 173, FRETURN = 174, DRETURN = 175, ARETURN = 176, RETURN = 177, GETSTATIC = 178,
    PUTSTATIC = 179, GETFIELD = 180, PUTFIELD = 181, INVOKEVIRTUAL = 182, INVOKESPECIAL = 183,
    INVOKESTATIC = 184, INVOKEINTERFACE = 185, INVOKEDYNAMIC = 186, NEW = 187, NEWARRAY = 188,
    ANEWARRAY = 189, ARRAYLENGTH = 190, ATHROW = 191, CHECKCAST = 192, INSTANCEOF = 193,
    MONITORENTER = 194, MONITOREXIT = 195, MULTIANEWARRAY = 197, IFNULL = 198, IFNONNULL = 199,
    GOTO_W = 200
};

/* ------------------------------------------------------------------ constant pool */

typedef struct CPEnt { struct CPEnt *next; uint16_t idx; uint16_t klen; uint32_t hash; char key[]; } CPEnt;
#define CP_BUCKETS 128

typedef struct Bsm { Buf data; struct Bsm *next; } Bsm;

struct ClassGen {
    JClass *cls;
    Buf cp;
    int cp_count;
    CPEnt *tab[CP_BUCKETS];
    Buf fields;
    int nfields;
    Buf methods;
    int nmethods;
    Buf bsms;
    int nbsm;
    Func *lq_head, *lq_tail;     /* lambda bodies to generate */
    int lambda_n;
    bool indy;
};

static int written_count;
int cg_count_written(void) { return written_count; }

static int cp_find(ClassGen *g, const char *key, uint32_t klen, int slots, const void *bytes, uint32_t blen) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < klen; i++) { h ^= (uint8_t)key[i]; h *= 16777619u; }
    CPEnt **b = &g->tab[h & (CP_BUCKETS - 1)];
    for (CPEnt *e = *b; e; e = e->next) if (e->hash == h && e->klen == klen && !memcmp(e->key, key, klen)) return e->idx;
    if (g->cp_count + slots > 65535) jc_fatal("constant pool too large");
    if (klen > 65535) jc_fatal("constant too large");
    CPEnt *e = jm_alloc(sizeof(CPEnt) + klen);
    e->hash = h;
    e->klen = (uint16_t)klen;
    memcpy(e->key, key, klen);
    e->idx = (uint16_t)g->cp_count;
    e->next = *b;
    *b = e;
    buf_put(&g->cp, bytes, blen);
    g->cp_count += slots;
    return e->idx;
}

static int cp_utf8(ClassGen *g, const char *s, uint32_t n) {
    uint8_t tmp[600];
    uint8_t *b = n + 3 <= sizeof tmp ? tmp : jm_alloc(n + 3);
    b[0] = 1; b[1] = (uint8_t)(n >> 8); b[2] = (uint8_t)n;
    memcpy(b + 3, s, n);
    int r = cp_find(g, (const char *)b, n + 3, 1, b, n + 3);
    if (b != tmp) jm_free(b);
    return r;
}
static int cp_utf8c(ClassGen *g, const char *s) { return cp_utf8(g, s, (uint32_t)strlen(s)); }

static int cp_ref1(ClassGen *g, int tag, int a) {
    uint8_t b[3] = {(uint8_t)tag, (uint8_t)(a >> 8), (uint8_t)a};
    return cp_find(g, (const char *)b, 3, 1, b, 3);
}
static int cp_ref2(ClassGen *g, int tag, int a, int c) {
    uint8_t b[5] = {(uint8_t)tag, (uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(c >> 8), (uint8_t)c};
    return cp_find(g, (const char *)b, 5, 1, b, 5);
}
static int cp_class(ClassGen *g, const char *name) { return cp_ref1(g, 7, cp_utf8c(g, name)); }
static int cp_string(ClassGen *g, const char *s, uint32_t n) { return cp_ref1(g, 8, cp_utf8(g, s, n)); }
static int cp_nat(ClassGen *g, const char *n, const char *d) { return cp_ref2(g, 12, cp_utf8c(g, n), cp_utf8c(g, d)); }
static int cp_field(ClassGen *g, const char *c, const char *n, const char *d) { return cp_ref2(g, 9, cp_class(g, c), cp_nat(g, n, d)); }
static int cp_method(ClassGen *g, const char *c, const char *n, const char *d, bool iface) {
    return cp_ref2(g, iface ? 11 : 10, cp_class(g, c), cp_nat(g, n, d));
}
static int cp_int(ClassGen *g, int32_t v) {
    uint8_t b[5] = {3, (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    return cp_find(g, (const char *)b, 5, 1, b, 5);
}
static int cp_float(ClassGen *g, float f) {
    uint32_t v;
    memcpy(&v, &f, 4);
    uint8_t b[5] = {4, (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    return cp_find(g, (const char *)b, 5, 1, b, 5);
}
static int cp_long(ClassGen *g, int tag, uint64_t v) {
    uint8_t b[9] = {(uint8_t)tag};
    for (int i = 0; i < 8; i++) b[1 + i] = (uint8_t)(v >> (56 - 8 * i));
    return cp_find(g, (const char *)b, 9, 2, b, 9);
}
static int cp_mhandle(ClassGen *g, int kind, int ref) {
    uint8_t b[4] = {15, (uint8_t)kind, (uint8_t)(ref >> 8), (uint8_t)ref};
    return cp_find(g, (const char *)b, 4, 1, b, 4);
}
static int cp_mtype(ClassGen *g, const char *desc) { return cp_ref1(g, 16, cp_utf8c(g, desc)); }

static int add_bsm(ClassGen *g, int mh, const int *args, int nargs) {
    /* reuse identical entries */
    uint8_t tmp[64];
    int n = 0;
    tmp[n++] = (uint8_t)(mh >> 8); tmp[n++] = (uint8_t)mh;
    tmp[n++] = (uint8_t)(nargs >> 8); tmp[n++] = (uint8_t)nargs;
    for (int i = 0; i < nargs && n < 62; i++) { tmp[n++] = (uint8_t)(args[i] >> 8); tmp[n++] = (uint8_t)args[i]; }
    uint32_t off = 0;
    for (int i = 0; i < g->nbsm; i++) {
        uint32_t len = 4 + 2u * (uint32_t)((g->bsms.d[off + 2] << 8) | g->bsms.d[off + 3]);
        if (len == (uint32_t)n && !memcmp(g->bsms.d + off, tmp, (size_t)n)) return i;
        off += len;
    }
    buf_put(&g->bsms, tmp, (uint32_t)n);
    g->indy = true;
    return g->nbsm++;
}

/* ------------------------------------------------------------------ method generator */

typedef struct Fix { int label; int at; int base; uint8_t wide; } Fix;
typedef struct Gap { int start, end; struct Gap *next; } Gap;

enum { JK_LOOP, JK_SWITCH, JK_LABEL, JK_TRY, JK_SYNC, JK_SWEXPR, JK_RES };

typedef struct JCtx {
    int kind;
    const char *label;
    int brk, cont;
    Node *finally_block;           /* JK_TRY */
    int lock_slot;                 /* JK_SYNC, JK_RES (resource slot) */
    JType *res_type;               /* JK_RES */
    Gap *gaps;
    int sw_tmp;                    /* JK_SWEXPR */
    JType *sw_type;
    struct JCtx *prev;
} JCtx;

typedef struct ExEnt { uint16_t start, end, handler, type; } ExEnt;

struct CtorExtra;
typedef struct MG {
    ClassGen *g;
    Func *f;
    Buf code;
    int sp, max_stack;
    int nlocals, max_locals;
    bool reachable;
    int *label_pc, *label_sp;
    int nlabels, cap_labels;
    Fix *fixes;
    int nfix, cap_fix;
    ExEnt *ex;
    int nex, cap_ex;
    uint16_t *lines;               /* pairs pc,line */
    int nlines, cap_lines;
    int last_line;
    JCtx *ctx;
    int this_slot;                 /* 0, or -1 if static */
    int cap_base;                  /* lambdas: first captured slot */
    JMethod *m;
    struct CtorExtra *ce;
    int syn_base;
} MG;

static void gen_expr(MG *mg, Node *e);
static void gen_stmt(MG *mg, Node *s);
static void gen_cond(MG *mg, Node *e, bool jump_if, int label);
static void gen_conv(MG *mg, JType *from, JType *to);

static void emit_raw(MG *mg, int b) { buf_u1(&mg->code, b); }
static void emit_u2(MG *mg, int v) { buf_u2(&mg->code, v); }
static int pc(MG *mg) { return (int)mg->code.n; }

static void adj(MG *mg, int d) {
    mg->sp += d;
    if (mg->sp < 0) mg->sp = 0;
    if (mg->sp > mg->max_stack) mg->max_stack = mg->sp;
}

static void op(MG *mg, int o, int d) { emit_raw(mg, o); adj(mg, d); }
static void op1(MG *mg, int o, int a, int d) { emit_raw(mg, o); emit_raw(mg, a); adj(mg, d); }
static void op2(MG *mg, int o, int a, int d) { emit_raw(mg, o); emit_u2(mg, a); adj(mg, d); }

static void dead(MG *mg) { mg->reachable = false; }

static int new_label(MG *mg) {
    if (mg->nlabels == mg->cap_labels) {
        int nc = mg->cap_labels ? mg->cap_labels * 2 : 32;
        mg->label_pc = jm_realloc(mg->label_pc, sizeof(int) * (size_t)nc);
        mg->label_sp = jm_realloc(mg->label_sp, sizeof(int) * (size_t)nc);
        mg->cap_labels = nc;
    }
    mg->label_pc[mg->nlabels] = -1;
    mg->label_sp[mg->nlabels] = -1;
    return mg->nlabels++;
}

static void place(MG *mg, int l) {
    mg->label_pc[l] = pc(mg);
    if (mg->label_sp[l] >= 0) {
        if (!mg->reachable) mg->sp = mg->label_sp[l];
        mg->reachable = true;
    }
}

static void add_fix(MG *mg, int label, int at, int base, bool wide) {
    if (mg->nfix == mg->cap_fix) {
        mg->cap_fix = mg->cap_fix ? mg->cap_fix * 2 : 64;
        mg->fixes = jm_realloc(mg->fixes, sizeof(Fix) * (size_t)mg->cap_fix);
    }
    mg->fixes[mg->nfix++] = (Fix){label, at, base, (uint8_t)wide};
    if (mg->label_sp[label] < 0) mg->label_sp[label] = mg->sp;
}

static void jump(MG *mg, int o, int label) {
    int at = pc(mg);
    int d = 0;
    if (o >= IFEQ && o <= IFLE) d = -1;
    else if (o >= IF_ICMPEQ && o <= IF_ACMPNE) d = -2;
    else if (o == IFNULL || o == IFNONNULL) d = -1;
    adj(mg, d);
    emit_raw(mg, o);
    emit_u2(mg, 0);
    add_fix(mg, label, at + 1, at, false);
    if (o == GOTO) dead(mg);
}

static int alloc_local(MG *mg, JType *t) {
    int s = mg->nlocals;
    mg->nlocals += type_slots(t) ? type_slots(t) : 1;
    if (mg->nlocals > mg->max_locals) mg->max_locals = mg->nlocals;
    return s;
}

static void line(MG *mg, uint32_t pos) {
    int l = POS_LINE(pos);
    if (l <= 0 || l == mg->last_line) return;
    mg->last_line = l;
    if (mg->nlines && mg->lines[2 * (mg->nlines - 1)] == pc(mg)) { mg->lines[2 * (mg->nlines - 1) + 1] = (uint16_t)l; return; }
    if (mg->nlines == mg->cap_lines) {
        mg->cap_lines = mg->cap_lines ? mg->cap_lines * 2 : 32;
        mg->lines = jm_realloc(mg->lines, sizeof(uint16_t) * 2 * (size_t)mg->cap_lines);
    }
    mg->lines[2 * mg->nlines] = (uint16_t)pc(mg);
    mg->lines[2 * mg->nlines + 1] = (uint16_t)l;
    mg->nlines++;
}

static void add_ex(MG *mg, int start, int end, int handler, int type) {
    if (start >= end) return;
    if (mg->nex == mg->cap_ex) {
        mg->cap_ex = mg->cap_ex ? mg->cap_ex * 2 : 16;
        mg->ex = jm_realloc(mg->ex, sizeof(ExEnt) * (size_t)mg->cap_ex);
    }
    mg->ex[mg->nex++] = (ExEnt){(uint16_t)start, (uint16_t)end, (uint16_t)handler, (uint16_t)type};
}

/* ------------------------------------------------------------------ typed instructions */

static int kind_of(JType *t) {
    switch (t->tag) {
    case TY_BOOLEAN: case TY_BYTE: case TY_CHAR: case TY_SHORT: case TY_INT: return 0;
    case TY_LONG: return 1;
    case TY_FLOAT: return 2;
    case TY_DOUBLE: return 3;
    default: return 4;
    }
}

static void load_local(MG *mg, JType *t, int slot) {
    int k = kind_of(t);
    if (slot <= 3) op(mg, 26 + k * 4 + slot, type_slots(t));
    else if (slot <= 255) op1(mg, ILOAD + k, slot, type_slots(t));
    else { emit_raw(mg, 196); op2(mg, ILOAD + k, slot, type_slots(t)); }
}

static void store_local(MG *mg, JType *t, int slot) {
    int k = kind_of(t);
    if (slot <= 3) op(mg, 59 + k * 4 + slot, -type_slots(t));
    else if (slot <= 255) op1(mg, ISTORE + k, slot, -type_slots(t));
    else { emit_raw(mg, 196); op2(mg, ISTORE + k, slot, -type_slots(t)); }
}

static int array_op(JType *elem, bool store) {
    int base = store ? IASTORE : IALOAD;
    switch (elem->tag) {
    case TY_INT: return base;
    case TY_LONG: return base + 1;
    case TY_FLOAT: return base + 2;
    case TY_DOUBLE: return base + 3;
    case TY_BOOLEAN: case TY_BYTE: return base + 5;
    case TY_CHAR: return base + 6;
    case TY_SHORT: return base + 7;
    default: return base + 4;
    }
}

static void ret_op(MG *mg, JType *t) {
    if (t->tag == TY_VOID) op(mg, RETURN, 0);
    else op(mg, IRETURN + kind_of(t), -type_slots(t));
    dead(mg);
}

static void pop_value(MG *mg, JType *t) {
    int s = type_slots(t);
    if (s == 1) op(mg, POP, -1);
    else if (s == 2) op(mg, POP2, -2);
}

static void push_int(MG *mg, int32_t v) {
    if (v >= -1 && v <= 5) op(mg, ICONST_0 + v, 1);
    else if (v >= -128 && v <= 127) op1(mg, BIPUSH, v & 0xFF, 1);
    else if (v >= -32768 && v <= 32767) op2(mg, SIPUSH, v & 0xFFFF, 1);
    else {
        int i = cp_int(mg->g, v);
        if (i < 256) op1(mg, LDC, i, 1); else op2(mg, LDC_W, i, 1);
    }
}

static void ldc(MG *mg, int idx, int slots) {
    if (slots == 2) op2(mg, LDC2_W, idx, 2);
    else if (idx < 256) op1(mg, LDC, idx, 1);
    else op2(mg, LDC_W, idx, 1);
}

static int desc_slots(const char *d, int *ret_slots) {
    int n = 0;
    const char *p = d + 1;
    while (*p != ')') {
        if (*p == 'J' || *p == 'D') { n += 2; p++; }
        else {
            n++;
            while (*p == '[') p++;
            if (*p == 'L') p = strchr(p, ';');
            p++;
        }
    }
    p++;
    *ret_slots = *p == 'V' ? 0 : (*p == 'J' || *p == 'D') ? 2 : 1;
    return n;
}

static void invoke(MG *mg, int o, const char *cls, const char *name, const char *desc, bool iface) {
    int rs;
    int as = desc_slots(desc, &rs);
    int idx = cp_method(mg->g, cls, name, desc, iface);
    int d = rs - as - (o == INVOKESTATIC ? 0 : 1);
    if (o == INVOKEINTERFACE) {
        emit_raw(mg, o);
        emit_u2(mg, idx);
        emit_raw(mg, as + 1);
        emit_raw(mg, 0);
        adj(mg, d);
    } else op2(mg, o, idx, d);
}

static const char *class_ref_name(JType *t) {
    if (t->tag == TY_ARRAY) return type_desc(t);
    if (t->tag == TY_TVAR) return class_ref_name(t->elem ? t->elem : ty_object);
    return t->cls->name;
}

static void checkcast(MG *mg, JType *t) {
    t = type_erasure(t);
    if (is_object(t)) return;
    op2(mg, CHECKCAST, cp_class(mg->g, class_ref_name(t)), 0);
}

/* ------------------------------------------------------------------ conversions */

static void prim_conv(MG *mg, int from, int to) {
    if (from == to) return;
    if (from == TY_BOOLEAN || to == TY_BOOLEAN) return;
    int f = from == TY_BYTE || from == TY_SHORT || from == TY_CHAR ? TY_INT : from;
    switch (f) {
    case TY_INT:
        switch (to) {
        case TY_LONG: op(mg, I2L, 1); break;
        case TY_FLOAT: op(mg, I2F, 0); break;
        case TY_DOUBLE: op(mg, I2D, 1); break;
        case TY_BYTE: op(mg, I2B, 0); break;
        case TY_CHAR: if (from != TY_CHAR) op(mg, I2C, 0); break;
        case TY_SHORT: if (from != TY_SHORT && from != TY_BYTE) op(mg, I2S, 0); break;
        }
        break;
    case TY_LONG:
        switch (to) {
        case TY_INT: op(mg, L2I, -1); break;
        case TY_FLOAT: op(mg, L2F, -1); break;
        case TY_DOUBLE: op(mg, L2D, 0); break;
        default: op(mg, L2I, -1); prim_conv(mg, TY_INT, to); break;
        }
        break;
    case TY_FLOAT:
        switch (to) {
        case TY_INT: op(mg, F2I, 0); break;
        case TY_LONG: op(mg, F2L, 1); break;
        case TY_DOUBLE: op(mg, F2D, 1); break;
        default: op(mg, F2I, 0); prim_conv(mg, TY_INT, to); break;
        }
        break;
    case TY_DOUBLE:
        switch (to) {
        case TY_INT: op(mg, D2I, -1); break;
        case TY_LONG: op(mg, D2L, 0); break;
        case TY_FLOAT: op(mg, D2F, -1); break;
        default: op(mg, D2I, -1); prim_conv(mg, TY_INT, to); break;
        }
        break;
    }
}

static const char *const box_cls[] = {
    [TY_BOOLEAN] = "java/lang/Boolean", [TY_BYTE] = "java/lang/Byte", [TY_CHAR] = "java/lang/Character",
    [TY_SHORT] = "java/lang/Short", [TY_INT] = "java/lang/Integer", [TY_LONG] = "java/lang/Long",
    [TY_FLOAT] = "java/lang/Float", [TY_DOUBLE] = "java/lang/Double",
};
static const char prim_ch[] = {[TY_BOOLEAN] = 'Z', [TY_BYTE] = 'B', [TY_CHAR] = 'C', [TY_SHORT] = 'S',
                               [TY_INT] = 'I', [TY_LONG] = 'J', [TY_FLOAT] = 'F', [TY_DOUBLE] = 'D'};
static const char *const unbox_name[] = {
    [TY_BOOLEAN] = "booleanValue", [TY_BYTE] = "byteValue", [TY_CHAR] = "charValue", [TY_SHORT] = "shortValue",
    [TY_INT] = "intValue", [TY_LONG] = "longValue", [TY_FLOAT] = "floatValue", [TY_DOUBLE] = "doubleValue",
};

static void box(MG *mg, int prim) {
    char d[40];
    snprintf(d, sizeof d, "(%c)L%s;", prim_ch[prim], box_cls[prim]);
    invoke(mg, INVOKESTATIC, box_cls[prim], "valueOf", nmc(d), false);
}

static void unbox(MG *mg, int prim, const char *owner) {
    char d[8];
    snprintf(d, sizeof d, "()%c", prim_ch[prim]);
    invoke(mg, INVOKEVIRTUAL, owner ? owner : box_cls[prim], unbox_name[prim], nmc(d), false);
}

static void gen_conv(MG *mg, JType *from, JType *to) {
    if (!from || !to || from->tag == TY_ERROR || to->tag == TY_ERROR) return;
    if (to->tag == TY_VOID) { pop_value(mg, from); return; }
    if (from->tag == TY_VOID) return;
    if (type_is_prim(from) && type_is_prim(to)) { prim_conv(mg, from->tag, to->tag); return; }
    if (type_is_prim(from)) {
        JType *u = type_unbox(to);
        if (u && u->tag != from->tag) { prim_conv(mg, from->tag, u->tag); box(mg, u->tag); }
        else box(mg, from->tag);
        return;
    }
    if (type_is_prim(to)) {
        JType *u = type_unbox(from);
        if (u) { unbox(mg, u->tag, box_cls[u->tag]); prim_conv(mg, u->tag, to->tag); return; }
        JType *ef = type_erasure(from);
        if (ef->tag == TY_CLASS && !strcmp(ef->cls->name, "java/lang/Number") && to->tag != TY_BOOLEAN && to->tag != TY_CHAR) {
            unbox(mg, to->tag, "java/lang/Number");
            return;
        }
        op2(mg, CHECKCAST, cp_class(mg->g, box_cls[to->tag]), 0);
        unbox(mg, to->tag, box_cls[to->tag]);
        return;
    }
    if (to->tag == TY_NULL || from->tag == TY_NULL) return;
    JType *ef = type_erasure(from), *et = type_erasure(to);
    if (!type_assignable(et, ef)) checkcast(mg, et);
}

/* ------------------------------------------------------------------ this / outer instances */

static void load_this(MG *mg) {
    if (mg->this_slot < 0) jc_fatal("internal: no 'this' in static context");
    op(mg, ALOAD + 17, 1);   /* aload_0 */
}

static void load_outer(MG *mg, int hops) {
    load_this(mg);
    JClass *c = mg->f->cls;
    for (int i = 0; i < hops; i++) {
        if (!c->outer) jc_fatal("internal: no outer class");
        op2(mg, GETFIELD, cp_field(mg->g, c->name, "this$0", nmf("L%s;", c->outer->name)), 0);
        c = c->outer;
    }
}

/* slot of a local (possibly captured into a lambda) */
static int local_slot(MG *mg, Local *l) {
    if (l->owner == mg->f) {
        if (l->slot < 0) jc_fatal("internal: local %s has no slot", l->name);
        return l->slot;
    }
    int s = mg->cap_base;
    for (Capture *c = mg->f->caps; c; c = c->next) {
        if (c->l == l) return s;
        s += type_slots(c->l->type);
    }
    jc_fatal("internal: local %s not captured", l->name);
}

/* load a local / captured local referenced by a resolved N_NAME */
static void load_name(MG *mg, Node *e) {
    Local *l = e->sym;
    if (e->op == R_CAPFIELD) {
        JClass *k = e->u.cls;
        /* 'this' of the class that holds the captured copy */
        int hops = 0;
        for (JClass *c = mg->f->cls; c && c != k; c = c->outer) hops++;
        load_outer(mg, hops);
        op2(mg, GETFIELD, cp_field(mg->g, k->name, nmf("val$%s", l->name), type_desc(l->type)), type_slots(l->type) - 1);
        return;
    }
    load_local(mg, l->type, local_slot(mg, l));
}

/* ------------------------------------------------------------------ lvalues */

typedef struct { int kind; int addr; JType *type; Node *e; } LV;   /* kind: 0 local, 1 static, 2 field, 3 array */

static LV lv_addr(MG *mg, Node *e) {
    LV lv = {0, 0, e->type, e};
    if (e->kind == N_NAME) {
        if (e->op == R_LOCAL) { lv.kind = 0; return lv; }
        if (e->op == R_STATIC) { lv.kind = 1; return lv; }
        if (e->op == R_FIELD) { load_outer(mg, (int)e->u.i); lv.kind = 2; lv.addr = 1; return lv; }
    } else if (e->kind == N_FIELD) {
        if (e->op == R_STATIC) {
            if (e->a->op != R_TYPE && e->a->kind != N_TYPE && e->a->op != R_PACKAGE) { gen_expr(mg, e->a); pop_value(mg, e->a->type); }
            lv.kind = 1;
            return lv;
        }
        gen_expr(mg, e->a);
        lv.kind = 2;
        lv.addr = 1;
        return lv;
    } else if (e->kind == N_INDEX) {
        gen_expr(mg, e->a);
        gen_expr(mg, e->b);
        gen_conv(mg, e->b->type, &ty_int);
        lv.kind = 3;
        lv.addr = 2;
        lv.type = e->a->type->elem;
        return lv;
    }
    jc_error(e->pos, "cannot assign to this expression");
}

static void lv_dup_addr(MG *mg, LV *lv) {
    if (lv->addr == 1) op(mg, DUP, 1);
    else if (lv->addr == 2) op(mg, DUP2, 2);
}

/* declared (erased) type of the storage */
static JType *lv_storage_type(LV *lv) {
    if (lv->kind == 1 || lv->kind == 2) {
        JField *f = lv->e->sym;
        const char *d = f->desc;
        return type_from_desc(&d);
    }
    if (lv->kind == 3) return lv->e->a->type->elem;
    return ((Local *)lv->e->sym)->type;
}

static void lv_load(MG *mg, LV *lv) {
    switch (lv->kind) {
    case 0: load_local(mg, lv->type, local_slot(mg, lv->e->sym)); break;
    case 1: case 2: {
        JField *f = lv->e->sym;
        int s = type_slots(lv_storage_type(lv));
        if (lv->kind == 1) op2(mg, GETSTATIC, cp_field(mg->g, f->owner->name, f->name, f->desc), s);
        else op2(mg, GETFIELD, cp_field(mg->g, f->owner->name, f->name, f->desc), s - 1);
        gen_conv(mg, lv_storage_type(lv), lv->type);
        break;
    }
    case 3: op(mg, array_op(lv->type, false), type_slots(lv->type) - 2); break;
    }
}

static void lv_store(MG *mg, LV *lv) {
    switch (lv->kind) {
    case 0: store_local(mg, lv->type, local_slot(mg, lv->e->sym)); break;
    case 1: case 2: {
        JField *f = lv->e->sym;
        int s = type_slots(lv_storage_type(lv));
        if (lv->kind == 1) op2(mg, PUTSTATIC, cp_field(mg->g, f->owner->name, f->name, f->desc), -s);
        else op2(mg, PUTFIELD, cp_field(mg->g, f->owner->name, f->name, f->desc), -s - 1);
        break;
    }
    case 3: op(mg, array_op(lv->type, true), -2 - type_slots(lv->type)); break;
    }
}

/* duplicate a value of type t below the lvalue address */
static void dup_value_x(MG *mg, LV *lv, JType *t) {
    int vs = type_slots(t);
    static const int ops[2][3] = {{DUP, DUP_X1, DUP_X2}, {DUP2, DUP2_X1, DUP2_X2}};
    op(mg, ops[vs - 1][lv->addr], vs);
}

/* ------------------------------------------------------------------ string concatenation */

static void flatten_concat(Node *e, Node **out, int *n, int max) {
    if (e->kind == N_BINARY && e->op == TK_PLUS && is_string(e->type) && !(e->flags & NF_PAREN && 0)) {
        flatten_concat(e->a, out, n, max);
        flatten_concat(e->b, out, n, max);
        return;
    }
    if (*n < max) out[(*n)++] = e;
}

static void append(MG *mg, JType *t) {
    const char *d;
    switch (t->tag) {
    case TY_BOOLEAN: d = "(Z)Ljava/lang/StringBuilder;"; break;
    case TY_CHAR: d = "(C)Ljava/lang/StringBuilder;"; break;
    case TY_BYTE: case TY_SHORT: case TY_INT: d = "(I)Ljava/lang/StringBuilder;"; break;
    case TY_LONG: d = "(J)Ljava/lang/StringBuilder;"; break;
    case TY_FLOAT: d = "(F)Ljava/lang/StringBuilder;"; break;
    case TY_DOUBLE: d = "(D)Ljava/lang/StringBuilder;"; break;
    default: d = is_string(t) ? "(Ljava/lang/String;)Ljava/lang/StringBuilder;" : "(Ljava/lang/Object;)Ljava/lang/StringBuilder;"; break;
    }
    invoke(mg, INVOKEVIRTUAL, "java/lang/StringBuilder", "append", d, false);
}

static void new_sb(MG *mg) {
    op2(mg, NEW, cp_class(mg->g, "java/lang/StringBuilder"), 1);
    op(mg, DUP, 1);
    invoke(mg, INVOKESPECIAL, "java/lang/StringBuilder", "<init>", "()V", false);
}

static void gen_concat(MG *mg, Node *e) {
    Node *parts[64];
    int n = 0;
    flatten_concat(e, parts, &n, 64);
    new_sb(mg);
    for (int i = 0; i < n; i++) {
        gen_expr(mg, parts[i]);
        append(mg, parts[i]->type);
    }
    invoke(mg, INVOKEVIRTUAL, "java/lang/StringBuilder", "toString", "()Ljava/lang/String;", false);
}

/* ------------------------------------------------------------------ arithmetic */

static int arith_op(int tok, JType *t) {
    int k = kind_of(t);
    switch (tok) {
    case TK_PLUS: case TK_PLUSEQ: case TK_INC: return IADD + k;
    case TK_MINUS: case TK_MINUSEQ: case TK_DEC: return ISUB + k;
    case TK_STAR: case TK_STAREQ: return IMUL + k;
    case TK_SLASH: case TK_SLASHEQ: return IDIV + k;
    case TK_PERCENT: case TK_PERCENTEQ: return IREM + k;
    case TK_SHL: case TK_SHLEQ: return ISHL + (k == 1);
    case TK_SHR: case TK_SHREQ: return ISHR + (k == 1);
    case TK_USHR: case TK_USHREQ: return IUSHR + (k == 1);
    case TK_AMP: case TK_AMPEQ: return IAND + (k == 1);
    case TK_BAR: case TK_BAREQ: return IOR + (k == 1);
    case TK_CARET: case TK_CARETEQ: return IXOR + (k == 1);
    }
    jc_fatal("internal: bad arithmetic operator");
}

static void arith(MG *mg, int tok, JType *t, JType *rt) {
    int o = arith_op(tok, t);
    int d = -type_slots(rt ? rt : t);
    op(mg, o, d);
}

static void push_one(MG *mg, JType *t) {
    switch (t->tag) {
    case TY_LONG: op(mg, LCONST_0 + 1, 2); break;
    case TY_FLOAT: op(mg, FCONST_0 + 1, 1); break;
    case TY_DOUBLE: op(mg, DCONST_0 + 1, 2); break;
    default: op(mg, ICONST_0 + 1, 1); break;
    }
}

static JType *unboxed_t(JType *t) { if (type_is_prim(t)) return t; JType *u = type_unbox(t); return u ? u : t; }

/* assignment and compound assignment; leaves the value if want_value */
static void gen_assign(MG *mg, Node *e, bool want_value) {
    Node *l = e->a;
    if (l->kind == N_NAME && l->op == R_LOCAL && e->op == TK_ASSIGN) {
        gen_expr(mg, e->b);
        gen_conv(mg, e->b->type, l->type);
        if (want_value) op(mg, type_slots(l->type) == 2 ? DUP2 : DUP, type_slots(l->type));
        store_local(mg, l->type, local_slot(mg, l->sym));
        return;
    }
    LV lv = lv_addr(mg, l);
    JType *st = lv.kind == 0 ? lv.type : lv_storage_type(&lv);
    if (e->op == TK_ASSIGN) {
        gen_expr(mg, e->b);
        gen_conv(mg, e->b->type, lv.type);
        if (want_value) dup_value_x(mg, &lv, lv.type);
        gen_conv(mg, lv.type, st);
        lv_store(mg, &lv);
        return;
    }
    lv_dup_addr(mg, &lv);
    lv_load(mg, &lv);
    if (e->op == TK_PLUSEQ && is_string(lv.type)) {
        /* s += x  ->  new StringBuilder(String.valueOf(s)).append(x).toString() */
        invoke(mg, INVOKESTATIC, "java/lang/String", "valueOf", "(Ljava/lang/Object;)Ljava/lang/String;", false);
        op2(mg, NEW, cp_class(mg->g, "java/lang/StringBuilder"), 1);
        op(mg, DUP_X1, 1);
        op(mg, SWAP, 0);
        invoke(mg, INVOKESPECIAL, "java/lang/StringBuilder", "<init>", "(Ljava/lang/String;)V", false);
        gen_expr(mg, e->b);
        append(mg, e->b->type);
        invoke(mg, INVOKEVIRTUAL, "java/lang/StringBuilder", "toString", "()Ljava/lang/String;", false);
    } else {
        JType *lt = unboxed_t(lv.type);
        bool shift = e->op == TK_SHLEQ || e->op == TK_SHREQ || e->op == TK_USHREQ;
        JType *ot = shift ? unary_promote(lt) : (lt->tag == TY_BOOLEAN ? &ty_boolean : binary_promote(lt, e->b->type));
        if (ot->tag == TY_BOOLEAN) ot = &ty_int;
        gen_conv(mg, lv.type, lt->tag == TY_BOOLEAN ? &ty_boolean : ot);
        gen_expr(mg, e->b);
        JType *rt = shift ? &ty_int : ot;
        gen_conv(mg, e->b->type, shift ? unary_promote(e->b->type) : (unboxed_t(e->b->type)->tag == TY_BOOLEAN ? &ty_boolean : ot));
        if (shift && unary_promote(e->b->type)->tag == TY_LONG) prim_conv(mg, TY_LONG, TY_INT);
        arith(mg, e->op, ot, rt);
        gen_conv(mg, ot, lv.type);
    }
    if (want_value) dup_value_x(mg, &lv, lv.type);
    gen_conv(mg, lv.type, st);
    lv_store(mg, &lv);
}

static void gen_incdec(MG *mg, Node *e, bool want_value) {
    Node *l = e->a;
    bool post = (e->flags & NF_POSTFIX) != 0;
    int tok = e->op;
    if (l->kind == N_NAME && l->op == R_LOCAL && l->type->tag == TY_INT) {
        int slot = local_slot(mg, l->sym);
        if (want_value && post) load_local(mg, &ty_int, slot);
        if (slot <= 255) { emit_raw(mg, IINC); emit_raw(mg, slot); emit_raw(mg, tok == TK_INC ? 1 : 0xFF); }
        else { emit_raw(mg, 196); emit_raw(mg, IINC); emit_u2(mg, slot); emit_u2(mg, tok == TK_INC ? 1 : 0xFFFF); }
        if (want_value && !post) load_local(mg, &ty_int, slot);
        return;
    }
    LV lv = lv_addr(mg, l);
    JType *st = lv.kind == 0 ? lv.type : lv_storage_type(&lv);
    lv_dup_addr(mg, &lv);
    lv_load(mg, &lv);
    if (want_value && post) dup_value_x(mg, &lv, lv.type);
    JType *ot = unary_promote(lv.type);
    gen_conv(mg, lv.type, ot);
    push_one(mg, ot);
    arith(mg, tok, ot, NULL);
    gen_conv(mg, ot, lv.type);
    if (want_value && !post) dup_value_x(mg, &lv, lv.type);
    gen_conv(mg, lv.type, st);
    lv_store(mg, &lv);
}

/* ------------------------------------------------------------------ conditions */

static bool const_bool(Node *e, bool *v) {
    int64_t iv; double dv; const char *sv; uint32_t sl; JType *t;
    if (e->kind == N_INSTANCEOF || e->kind == N_CALL || e->kind == N_ASSIGN) return false;
    if (attr_const(e, &iv, &dv, &sv, &sl, &t) && t && t->tag == TY_BOOLEAN) { *v = iv != 0; return true; }
    return false;
}

static void gen_instanceof(MG *mg, Node *e, bool jump_if, int label, bool value) {
    JType *t = e->b->type;
    gen_expr(mg, e->a);
    if (e->sym) {
        Local *l = e->sym;
        if (l->slot < 0 || l->owner != mg->f) l->slot = alloc_local(mg, l->type);
        int tmp = alloc_local(mg, ty_object);
        op(mg, DUP, 1);
        store_local(mg, ty_object, tmp);
        op2(mg, INSTANCEOF, cp_class(mg->g, class_ref_name(t)), 0);
        int no = new_label(mg), end = new_label(mg);
        jump(mg, IFEQ, no);
        load_local(mg, ty_object, tmp);
        checkcast(mg, t);
        store_local(mg, l->type, l->slot);
        if (value) { push_int(mg, 1); jump(mg, GOTO, end); place(mg, no); push_int(mg, 0); place(mg, end); return; }
        if (jump_if) { jump(mg, GOTO, label); place(mg, no); }
        else { jump(mg, GOTO, end); place(mg, no); jump(mg, GOTO, label); place(mg, end); }
        return;
    }
    op2(mg, INSTANCEOF, cp_class(mg->g, class_ref_name(t)), 0);
    if (!value) jump(mg, jump_if ? IFNE : IFEQ, label);
}

static int cmp_jump(int tok, bool negate) {
    static const int base[] = {[TK_EQ] = 0, [TK_NE] = 1, [TK_LT] = 2, [TK_GE] = 3, [TK_GT] = 4, [TK_LE] = 5};
    static const int neg[] = {1, 0, 3, 2, 5, 4};
    int b = base[tok];
    return negate ? neg[b] : b;
}

static void gen_cond(MG *mg, Node *e, bool jump_if, int label) {
    bool cv;
    if (const_bool(e, &cv)) {
        if (cv == jump_if) jump(mg, GOTO, label);
        return;
    }
    switch (e->kind) {
    case N_UNARY:
        if (e->op == TK_NOT) { gen_cond(mg, e->a, !jump_if, label); return; }
        break;
    case N_INSTANCEOF:
        gen_instanceof(mg, e, jump_if, label, false);
        return;
    case N_BINARY: {
        int o = e->op;
        if (o == TK_ANDAND || o == TK_OROR) {
            bool is_and = o == TK_ANDAND;
            if (is_and != jump_if) {
                /* (a && b) jump if false: jump if !a, jump if !b ; (a || b) jump if true: likewise */
                gen_cond(mg, e->a, jump_if, label);
                gen_cond(mg, e->b, jump_if, label);
            } else {
                int skip = new_label(mg);
                gen_cond(mg, e->a, !jump_if, skip);
                gen_cond(mg, e->b, jump_if, label);
                place(mg, skip);
            }
            return;
        }
        if (o == TK_EQ || o == TK_NE || o == TK_LT || o == TK_GT || o == TK_LE || o == TK_GE) {
            JType *a = e->a->type, *b = e->b->type;
            bool refcmp = type_is_ref(a) && type_is_ref(b) && !(o != TK_EQ && o != TK_NE);
            if (refcmp && !(type_is_prim(unboxed_t(a)) && type_is_prim(unboxed_t(b)) && (type_is_prim(a) || type_is_prim(b)))) {
                int jo;
                if (e->b->type->tag == TY_NULL || e->a->type->tag == TY_NULL) {
                    Node *x = e->b->type->tag == TY_NULL ? e->a : e->b;
                    gen_expr(mg, x);
                    bool eq = (o == TK_EQ) == jump_if;
                    jump(mg, eq ? IFNULL : IFNONNULL, label);
                    return;
                }
                gen_expr(mg, e->a);
                gen_expr(mg, e->b);
                jo = ((o == TK_EQ) == jump_if) ? IF_ACMPEQ : IF_ACMPNE;
                jump(mg, jo, label);
                return;
            }
            JType *ua = unboxed_t(a), *ub = unboxed_t(b);
            JType *pt = (ua->tag == TY_BOOLEAN) ? &ty_int : binary_promote(ua, ub);
            gen_expr(mg, e->a);
            gen_conv(mg, a, ua->tag == TY_BOOLEAN ? &ty_boolean : pt);
            gen_expr(mg, e->b);
            gen_conv(mg, b, ub->tag == TY_BOOLEAN ? &ty_boolean : pt);
            int c = cmp_jump(o, !jump_if);
            if (pt->tag == TY_INT) { jump(mg, IF_ICMPEQ + c, label); return; }
            if (pt->tag == TY_LONG) op(mg, LCMP, -3);
            else if (pt->tag == TY_FLOAT) op(mg, (o == TK_LT || o == TK_LE) ? FCMPG : FCMPL, -1);
            else op(mg, (o == TK_LT || o == TK_LE) ? DCMPG : DCMPL, -3);
            jump(mg, IFEQ + c, label);
            return;
        }
        break;
    }
    }
    gen_expr(mg, e);
    gen_conv(mg, e->type, &ty_boolean);
    jump(mg, jump_if ? IFNE : IFEQ, label);
}

static void gen_bool_value(MG *mg, Node *e) {
    int f = new_label(mg), end = new_label(mg);
    gen_cond(mg, e, false, f);
    push_int(mg, 1);
    jump(mg, GOTO, end);
    place(mg, f);
    push_int(mg, 0);
    place(mg, end);
}

/* ------------------------------------------------------------------ calls */

static void gen_args(MG *mg, Node *args, JType **formals, JMethod *m, bool varargs) {
    int i = 0;
    Node *a = args;
    int fixed = varargs ? m->nparams - 1 : m->nparams;
    for (; a && i < fixed; a = a->next, i++) {
        gen_expr(mg, a);
        gen_conv(mg, a->type, formals ? formals[i] : m->params[i]);
        /* erased declared parameter: may need nothing more */
    }
    if (varargs) {
        int n = 0;
        for (Node *x = a; x; x = x->next) n++;
        JType *at = m->params[m->nparams - 1];
        JType *et = type_erasure(at->elem);
        push_int(mg, n);
        if (type_is_prim(et)) {
            static const int codes[] = {[TY_BOOLEAN] = 4, [TY_CHAR] = 5, [TY_FLOAT] = 6, [TY_DOUBLE] = 7,
                                        [TY_BYTE] = 8, [TY_SHORT] = 9, [TY_INT] = 10, [TY_LONG] = 11};
            op1(mg, NEWARRAY, codes[et->tag], 0);
        } else op2(mg, ANEWARRAY, cp_class(mg->g, class_ref_name(et)), 0);
        int k = 0;
        for (; a; a = a->next, i++, k++) {
            op(mg, DUP, 1);
            push_int(mg, k);
            gen_expr(mg, a);
            gen_conv(mg, a->type, formals ? formals[i] : et);
            gen_conv(mg, formals ? formals[i] : et, et);
            op(mg, array_op(et, true), -2 - type_slots(et));
        }
    }
}

static JType *desc_ret(const char *d) {
    const char *p = strchr(d, ')') + 1;
    return type_from_desc(&p);
}

static void gen_call(MG *mg, Node *e) {
    JMethod *m = e->sym;
    bool is_static = (m->access & ACC_STATIC) != 0;
    bool is_super = e->a && e->a->kind == N_SUPER;
    JType *qual = NULL;
    if (is_static) {
        if (e->a && e->a->op != R_TYPE && e->a->op != R_PACKAGE && e->a->kind != N_TYPE && e->a->kind != N_THIS) {
            gen_expr(mg, e->a);
            pop_value(mg, e->a->type);
        }
    } else if (is_super) {
        load_this(mg);
        qual = e->a->type;
    } else {
        gen_expr(mg, e->a);
        qual = e->a->type;
    }
    gen_args(mg, e->b, e->u.p, m, (e->flags & NF_VARARGS) != 0);
    const char *owner = m->owner->name;
    bool iface = class_is_interface(m->owner);
    int o;
    if (is_static) o = INVOKESTATIC;
    else if (is_super || (m->access & ACC_PRIVATE)) o = INVOKESPECIAL;
    else {
        /* qualifying type: the receiver's static type (unless the method comes from Object) */
        if (owner != ty_object->cls->name && qual) {
            JType *q = type_erasure(qual);
            if (q->tag == TY_CLASS) { owner = q->cls->name; iface = class_is_interface(q->cls); }
        }
        o = iface ? INVOKEINTERFACE : INVOKEVIRTUAL;
    }
    if (is_super && e->a->a) { owner = m->owner->name; iface = class_is_interface(m->owner); }
    invoke(mg, o, owner, m->name, m->desc, iface && o != INVOKEVIRTUAL);
    JType *dr = desc_ret(m->desc);
    if (dr->tag != TY_VOID) gen_conv(mg, dr, e->type);
}

/* ------------------------------------------------------------------ object creation */

static void load_captures_self(MG *mg, JClass *k) {
    /* inside class k itself: copy captured values from our own fields */
    Local **caps = (Local **)k->captures;
    int hops = 0;
    for (JClass *c = mg->f->cls; c && c != k; c = c->outer) hops++;
    for (int i = 0; i < k->ncaptures; i++) {
        load_outer(mg, hops);
        op2(mg, GETFIELD, cp_field(mg->g, k->name, nmf("val$%s", caps[i]->name), type_desc(caps[i]->type)), type_slots(caps[i]->type) - 1);
    }
}

const char *anon_ctor_desc(JClass *ac);
const char *ctor_desc(JClass *c, JMethod *m);

static void gen_new(MG *mg, Node *e) {
    NewInfo *ni = e->u.p;
    JType *t = e->type;
    JClass *c = t->cls;
    if (e->c) c = e->sym;   /* anonymous class */
    op2(mg, NEW, cp_class(mg->g, c->name), 1);
    op(mg, DUP, 1);
    if (e->d) {
        gen_expr(mg, e->d);
        op(mg, DUP, 1);
        invoke(mg, INVOKEVIRTUAL, "java/lang/Object", "getClass", "()Ljava/lang/Class;", false);
        op(mg, POP, -1);
    } else if (ni->outer_hops >= 0) load_outer(mg, ni->outer_hops);
    if (e->flags & NF_SELFNEW) load_captures_self(mg, c);
    else for (Node *x = ni->caps; x; x = x->next) gen_expr(mg, x);
    const char *desc;
    if (e->c) {
        JMethod *sm = e->c->u.p;
        if (sm) gen_args(mg, e->b, ni->ptypes, sm, (e->c->flags & NF_VARARGS) != 0);
        desc = anon_ctor_desc(c);
    } else {
        JMethod *m = e->sym;
        gen_args(mg, e->b, ni->ptypes, m, (e->flags & NF_VARARGS) != 0);
        desc = c->is_source ? ctor_desc(c, m) : m->desc;
    }
    int rs;
    int as = desc_slots(desc, &rs);
    op2(mg, INVOKESPECIAL, cp_method(mg->g, c->name, "<init>", desc, false), -as - 1);
}

static void gen_newarray(MG *mg, Node *e) {
    JType *t = e->type;
    if (e->c) {
        /* initializer */
        Node *init = e->c;
        int n = node_count(init->a);
        JType *et = t->elem;
        push_int(mg, n);
        if (type_is_prim(et)) {
            static const int codes[] = {[TY_BOOLEAN] = 4, [TY_CHAR] = 5, [TY_FLOAT] = 6, [TY_DOUBLE] = 7,
                                        [TY_BYTE] = 8, [TY_SHORT] = 9, [TY_INT] = 10, [TY_LONG] = 11};
            op1(mg, NEWARRAY, codes[et->tag], 0);
        } else op2(mg, ANEWARRAY, cp_class(mg->g, class_ref_name(type_erasure(et))), 0);
        int i = 0;
        for (Node *x = init->a; x; x = x->next, i++) {
            op(mg, DUP, 1);
            push_int(mg, i);
            gen_expr(mg, x);
            gen_conv(mg, x->type, et);
            op(mg, array_op(et, true), -2 - type_slots(et));
        }
        return;
    }
    int nd = node_count(e->b);
    for (Node *d = e->b; d; d = d->next) { gen_expr(mg, d); gen_conv(mg, d->type, &ty_int); }
    if (nd == 1) {
        JType *et = t->elem;
        if (type_is_prim(et)) {
            static const int codes[] = {[TY_BOOLEAN] = 4, [TY_CHAR] = 5, [TY_FLOAT] = 6, [TY_DOUBLE] = 7,
                                        [TY_BYTE] = 8, [TY_SHORT] = 9, [TY_INT] = 10, [TY_LONG] = 11};
            op1(mg, NEWARRAY, codes[et->tag], 0);
        } else op2(mg, ANEWARRAY, cp_class(mg->g, class_ref_name(type_erasure(et))), 0);
    } else {
        emit_raw(mg, MULTIANEWARRAY);
        emit_u2(mg, cp_class(mg->g, type_desc(type_erasure(t))));
        emit_raw(mg, nd);
        adj(mg, 1 - nd);
    }
}

/* ------------------------------------------------------------------ lambdas */

static const char *lambda_impl_desc(LambdaInfo *li, Func *f) {
    char buf[600];
    size_t n = 0;
    buf[n++] = '(';
    for (Capture *c = f->caps; c; c = c->next) {
        const char *d = type_desc(type_erasure(c->l->type));
        size_t l = strlen(d);
        if (n + l < sizeof buf - 64) { memcpy(buf + n, d, l); n += l; }
    }
    int np = li->sam->nparams;
    for (int i = 0; i < np; i++) {
        const char *d = type_desc(type_erasure(li->ptypes[i]));
        size_t l = strlen(d);
        if (n + l < sizeof buf - 64) { memcpy(buf + n, d, l); n += l; }
    }
    buf[n++] = ')';
    JType *r = li->sam->ret->tag == TY_VOID ? &ty_void : type_erasure(li->rtype);
    const char *d = type_desc(r);
    size_t l = strlen(d);
    memcpy(buf + n, d, l);
    n += l;
    return nm(buf, n);
}

static const char *lambda_inst_desc(LambdaInfo *li) {
    char buf[600];
    size_t n = 0;
    buf[n++] = '(';
    for (int i = 0; i < li->sam->nparams; i++) {
        JType *p = type_erasure(li->ptypes[i]);
        const char *d = type_desc(p);
        size_t l = strlen(d);
        if (n + l < sizeof buf - 64) { memcpy(buf + n, d, l); n += l; }
    }
    buf[n++] = ')';
    JType *r = li->sam->ret->tag == TY_VOID ? &ty_void : type_erasure(li->rtype);
    /* the SAM's return may be primitive while the lambda's is boxed: use the SAM's */
    const char *sd = strchr(li->sam->desc, ')') + 1;
    if (*sd != 'L' && *sd != '[') { r = NULL; }
    const char *d = r ? type_desc(r) : sd;
    size_t l = strlen(d);
    memcpy(buf + n, d, l);
    n += l;
    return nm(buf, n);
}

static void gen_lambda(MG *mg, Node *e) {
    LambdaInfo *li = e->sym;
    Func *f = li->func;
    ClassGen *g = mg->g;
    /* bound method reference receiver: evaluate now */
    if (li->bound_recv) {
        Local *l = li->bound_recv;
        l->slot = alloc_local(mg, l->type);
        gen_expr(mg, li->bound_expr);
        op(mg, DUP, 1);
        invoke(mg, INVOKEVIRTUAL, "java/lang/Object", "getClass", "()Ljava/lang/Class;", false);
        op(mg, POP, -1);
        store_local(mg, l->type, l->slot);
    }
    if (!f->lambda_name) {
        const char *encl = "static";
        for (Func *p = f->parent; p; p = p->parent)
            if (p->m) { encl = p->m->name[0] == '<' ? (p->m->name[1] == 'c' ? "static" : "new") : p->m->name; break; }
        f->lambda_name = nmf("lambda$%s$%d", encl, g->lambda_n++);
        gen_queue_lambda(g, f);
    }
    const char *impl_desc = lambda_impl_desc(li, f);
    /* captured values */
    char idesc[600];
    size_t n = 0;
    idesc[n++] = '(';
    if (f->captures_this) {
        load_this(mg);
        n += (size_t)snprintf(idesc + n, sizeof idesc - n, "L%s;", f->cls->name);
    }
    for (Capture *c = f->caps; c; c = c->next) {
        load_local(mg, c->l->type, local_slot(mg, c->l));
        n += (size_t)snprintf(idesc + n, sizeof idesc - n, "%s", type_desc(type_erasure(c->l->type)));
    }
    n += (size_t)snprintf(idesc + n, sizeof idesc - n, ")L%s;", li->iface->cls->name);
    int mf = cp_mhandle(g, 6, cp_method(g, "java/lang/invoke/LambdaMetafactory", "metafactory",
        "(Ljava/lang/invoke/MethodHandles$Lookup;Ljava/lang/String;Ljava/lang/invoke/MethodType;"
        "Ljava/lang/invoke/MethodType;Ljava/lang/invoke/MethodHandle;Ljava/lang/invoke/MethodType;)"
        "Ljava/lang/invoke/CallSite;", false));
    int args[3];
    args[0] = cp_mtype(g, li->sam->desc);
    int impl = cp_method(g, f->cls->name, f->lambda_name, impl_desc, class_is_interface(f->cls));
    args[1] = cp_mhandle(g, f->captures_this ? 7 : 6, impl);
    args[2] = cp_mtype(g, lambda_inst_desc(li));
    int b = add_bsm(g, mf, args, 3);
    const char *d = nm(idesc, n);
    int nat = cp_nat(g, li->sam->name, d);
    uint8_t ib[5] = {18, (uint8_t)(b >> 8), (uint8_t)b, (uint8_t)(nat >> 8), (uint8_t)nat};
    int idx = cp_find(g, (const char *)ib, 5, 1, ib, 5);
    int rs;
    int as = desc_slots(d, &rs);
    emit_raw(mg, INVOKEDYNAMIC);
    emit_u2(mg, idx);
    emit_u2(mg, 0);
    adj(mg, 1 - as);
}

void gen_queue_lambda(ClassGen *g, Func *f) {
    f->lambda_queue_next = NULL;
    if (g->lq_tail) g->lq_tail->lambda_queue_next = f; else g->lq_head = f;
    g->lq_tail = f;
}

/* ------------------------------------------------------------------ switch */

typedef struct { int64_t key; int label; } SwKey;

static int cmp_key(const void *a, const void *b) {
    int64_t x = ((const SwKey *)a)->key, y = ((const SwKey *)b)->key;
    return x < y ? -1 : x > y;
}

static void gen_switch(MG *mg, Node *s, bool is_expr) {
    int kind = s->op;
    int ncases = node_count(s->b);
    int *labels = palloc(sizeof(int) * (size_t)(ncases ? ncases : 1));
    int end = new_label(mg);
    int deflt = -1;
    int i = 0;
    for (Node *c = s->b; c; c = c->next, i++) {
        labels[i] = new_label(mg);
        if (!c->a) deflt = labels[i];
        for (Node *l = c->a; l; l = l->next) if (l->kind == N_EMPTY) deflt = labels[i];
    }
    JCtx ctx = {0};
    ctx.kind = is_expr ? JK_SWEXPR : JK_SWITCH;
    ctx.brk = end;
    ctx.prev = mg->ctx;
    if (is_expr) { ctx.sw_type = s->type; ctx.sw_tmp = alloc_local(mg, s->type); }
    int nolabel = new_label(mg);   /* no case matched */
    gen_expr(mg, s->a);
    if (kind == 0) {
        gen_conv(mg, s->a->type, &ty_int);
        int nk = 0;
        for (Node *c = s->b; c; c = c->next) for (Node *l = c->a; l; l = l->next) if (l->kind == N_LITERAL && l->op == TY_INT) nk++;
        SwKey *keys = palloc(sizeof(SwKey) * (size_t)(nk ? nk : 1));
        nk = 0;
        i = 0;
        for (Node *c = s->b; c; c = c->next, i++)
            for (Node *l = c->a; l; l = l->next)
                if (l->kind == N_LITERAL && l->op == TY_INT) { keys[nk].key = (int32_t)l->u.i; keys[nk].label = labels[i]; nk++; }
        qsort(keys, (size_t)nk, sizeof(SwKey), cmp_key);
        int at = pc(mg);
        adj(mg, -1);
        int64_t lo = nk ? keys[0].key : 0, hi = nk ? keys[nk - 1].key : -1;
        bool table = nk && (hi - lo + 1) <= 2 * nk + 4;
        emit_raw(mg, table ? TABLESWITCH : LOOKUPSWITCH);
        while (pc(mg) % 4) emit_raw(mg, 0);
        int dl = deflt >= 0 ? deflt : nolabel;
        add_fix(mg, dl, pc(mg), at, true);
        buf_u4(&mg->code, 0);
        if (table) {
            buf_u4(&mg->code, (uint32_t)(int32_t)lo);
            buf_u4(&mg->code, (uint32_t)(int32_t)hi);
            int k = 0;
            for (int64_t v = lo; v <= hi; v++) {
                int lab = dl;
                if (keys[k].key == v) { lab = keys[k].label; k++; }
                add_fix(mg, lab, pc(mg), at, true);
                buf_u4(&mg->code, 0);
            }
        } else {
            buf_u4(&mg->code, (uint32_t)nk);
            for (int k = 0; k < nk; k++) {
                buf_u4(&mg->code, (uint32_t)(int32_t)keys[k].key);
                add_fix(mg, keys[k].label, pc(mg), at, true);
                buf_u4(&mg->code, 0);
            }
        }
        dead(mg);
    } else {
        int tmp = alloc_local(mg, ty_object);
        store_local(mg, ty_object, tmp);
        bool has_null = false;
        for (Node *c = s->b; c; c = c->next) for (Node *l = c->a; l; l = l->next) if (l->kind == N_LITERAL && l->op == TY_NULL) has_null = true;
        if (!has_null) {
            load_local(mg, ty_object, tmp);
            invoke(mg, INVOKEVIRTUAL, "java/lang/Object", "hashCode", "()I", false);
            op(mg, POP, -1);
        }
        i = 0;
        for (Node *c = s->b; c; c = c->next, i++) {
            for (Node *l = c->a; l; l = l->next) {
                if (l->kind == N_EMPTY) continue;
                load_local(mg, ty_object, tmp);
                if (l->kind == N_LITERAL && l->op == TY_NULL) { jump(mg, IFNULL, labels[i]); continue; }
                if (kind == 1) {
                    ldc(mg, cp_string(mg->g, l->u.str.s, l->u.str.n), 1);
                    invoke(mg, INVOKEVIRTUAL, "java/lang/Object", "equals", "(Ljava/lang/Object;)Z", false);
                    jump(mg, IFNE, labels[i]);
                } else {
                    JField *f = l->sym;
                    op2(mg, GETSTATIC, cp_field(mg->g, f->owner->name, f->name, f->desc), 1);
                    jump(mg, IF_ACMPEQ, labels[i]);
                }
            }
        }
        jump(mg, GOTO, deflt >= 0 ? deflt : nolabel);
    }
    mg->ctx = &ctx;
    i = 0;
    for (Node *c = s->b; c; c = c->next, i++) {
        place(mg, labels[i]);
        if (c->flags & NF_ARROW) {
            gen_stmt(mg, c->b);
            if (mg->reachable) jump(mg, GOTO, end);
        } else {
            for (Node *x = c->b; x; x = x->next) gen_stmt(mg, x);
        }
    }
    mg->ctx = ctx.prev;
    if (mg->reachable) jump(mg, GOTO, end);
    place(mg, nolabel);
    if (mg->label_sp[nolabel] >= 0 || deflt < 0) {
        if (is_expr) {
            /* exhaustive enum switch without default: unreachable unless the enum changed */
            op2(mg, NEW, cp_class(mg->g, "java/lang/RuntimeException"), 1);
            op(mg, DUP, 1);
            invoke(mg, INVOKESPECIAL, "java/lang/RuntimeException", "<init>", "()V", false);
            op(mg, ATHROW, -1);
            dead(mg);
        } else if (mg->label_sp[nolabel] >= 0) {
            jump(mg, GOTO, end);
        }
    }
    place(mg, end);
    if (is_expr) load_local(mg, s->type, ctx.sw_tmp);
}

/* ------------------------------------------------------------------ expressions */

static void gen_expr(MG *mg, Node *e) {
    switch (e->kind) {
    case N_LITERAL:
        switch (e->op) {
        case TY_INT: case TY_CHAR: case TY_BOOLEAN: push_int(mg, (int32_t)e->u.i); break;
        case TY_LONG:
            if (e->u.i == 0 || e->u.i == 1) op(mg, LCONST_0 + (int)e->u.i, 2);
            else ldc(mg, cp_long(mg->g, 5, (uint64_t)e->u.i), 2);
            break;
        case TY_FLOAT: {
            float f = (float)e->u.d;
            if (f == 0.0f && !__builtin_signbit(f)) op(mg, FCONST_0, 1);
            else if (f == 1.0f) op(mg, FCONST_0 + 1, 1);
            else if (f == 2.0f) op(mg, FCONST_0 + 2, 1);
            else ldc(mg, cp_float(mg->g, f), 1);
            break;
        }
        case TY_DOUBLE: {
            double d = e->u.d;
            if (d == 0.0 && !__builtin_signbit(d)) op(mg, DCONST_0, 2);
            else if (d == 1.0) op(mg, DCONST_0 + 1, 2);
            else { uint64_t b; memcpy(&b, &d, 8); ldc(mg, cp_long(mg->g, 6, b), 2); }
            break;
        }
        case TY_NULL: op(mg, ACONST_NULL, 1); break;
        default: ldc(mg, cp_string(mg->g, e->u.str.s, e->u.str.n), 1); break;
        }
        return;
    case N_NAME:
        switch (e->op) {
        case R_LOCAL: case R_CAPFIELD: load_name(mg, e); return;
        case R_STATIC: case R_FIELD: {
            LV lv = lv_addr(mg, e);
            lv_load(mg, &lv);
            return;
        }
        }
        jc_fatal("internal: unresolved name %s", e->name);
    case N_FIELD:
        if (e->op == R_LENGTH) { gen_expr(mg, e->a); op(mg, ARRAYLENGTH, 0); return; }
        {
            LV lv = lv_addr(mg, e);
            lv_load(mg, &lv);
        }
        return;
    case N_CALL: gen_call(mg, e); return;
    case N_NEW: gen_new(mg, e); return;
    case N_NEWARRAY: gen_newarray(mg, e); return;
    case N_INDEX: {
        gen_expr(mg, e->a);
        gen_expr(mg, e->b);
        gen_conv(mg, e->b->type, &ty_int);
        JType *et = e->a->type->elem;
        op(mg, array_op(et, false), type_slots(et) - 2);
        if (type_is_ref(et)) gen_conv(mg, type_erasure(et), e->type);
        return;
    }
    case N_UNARY:
        switch (e->op) {
        case TK_INC: case TK_DEC: gen_incdec(mg, e, true); return;
        case TK_NOT: gen_bool_value(mg, e); return;
        case TK_PLUS: gen_expr(mg, e->a); gen_conv(mg, e->a->type, e->type); return;
        case TK_MINUS: gen_expr(mg, e->a); gen_conv(mg, e->a->type, e->type); op(mg, INEG + kind_of(e->type), 0); return;
        case TK_TILDE:
            gen_expr(mg, e->a);
            gen_conv(mg, e->a->type, e->type);
            if (e->type->tag == TY_LONG) { ldc(mg, cp_long(mg->g, 5, (uint64_t)-1), 2); op(mg, LXOR, -2); }
            else { push_int(mg, -1); op(mg, IXOR, -1); }
            return;
        }
        break;
    case N_BINARY: {
        int o = e->op;
        if (o == TK_PLUS && is_string(e->type)) { gen_concat(mg, e); return; }
        if (e->type->tag == TY_BOOLEAN && !(o == TK_AMP || o == TK_BAR || o == TK_CARET)) { gen_bool_value(mg, e); return; }
        if (e->type->tag == TY_BOOLEAN) {
            gen_expr(mg, e->a); gen_conv(mg, e->a->type, &ty_boolean);
            gen_expr(mg, e->b); gen_conv(mg, e->b->type, &ty_boolean);
            op(mg, arith_op(o, &ty_int), -1);
            return;
        }
        bool shift = o == TK_SHL || o == TK_SHR || o == TK_USHR;
        gen_expr(mg, e->a);
        gen_conv(mg, e->a->type, e->type);
        gen_expr(mg, e->b);
        if (shift) { gen_conv(mg, e->b->type, unary_promote(e->b->type)); if (unary_promote(e->b->type)->tag == TY_LONG) prim_conv(mg, TY_LONG, TY_INT); }
        else gen_conv(mg, e->b->type, e->type);
        arith(mg, o, e->type, shift ? &ty_int : NULL);
        return;
    }
    case N_ASSIGN: gen_assign(mg, e, true); return;
    case N_COND: {
        int f = new_label(mg), end = new_label(mg);
        gen_cond(mg, e->a, false, f);
        gen_expr(mg, e->b);
        gen_conv(mg, e->b->type, e->type);
        jump(mg, GOTO, end);
        place(mg, f);
        gen_expr(mg, e->c);
        gen_conv(mg, e->c->type, e->type);
        place(mg, end);
        return;
    }
    case N_CAST: {
        gen_expr(mg, e->b);
        JType *from = e->b->type, *to = e->type;
        if (type_is_ref(from) && type_is_ref(to)) {
            JType *ef = type_erasure(from), *et = type_erasure(to);
            if (!type_assignable(et, ef) || (e->b->flags & NF_GENRES)) checkcast(mg, et);
            return;
        }
        gen_conv(mg, from, to);
        return;
    }
    case N_INSTANCEOF:
        if (e->sym) { gen_instanceof(mg, e, false, -1, true); return; }
        gen_expr(mg, e->a);
        op2(mg, INSTANCEOF, cp_class(mg->g, class_ref_name(e->b->type)), 0);
        return;
    case N_THIS:
        load_outer(mg, (int)e->u.i);
        return;
    case N_CLASSLIT: {
        JType *t = e->a->type;
        if (type_is_prim(t) || t->tag == TY_VOID) {
            const char *bc = t->tag == TY_VOID ? "java/lang/Void" : box_cls[t->tag];
            op2(mg, GETSTATIC, cp_field(mg->g, bc, "TYPE", "Ljava/lang/Class;"), 1);
        } else ldc(mg, cp_class(mg->g, class_ref_name(type_erasure(t))), 1);
        return;
    }
    case N_LAMBDA: gen_lambda(mg, e); return;
    case N_SWITCHEXPR: gen_switch(mg, e, true); return;
    }
    jc_error(e->pos, "internal: cannot generate expression");
}

/* ------------------------------------------------------------------ statements */

static void gen_finally_code(MG *mg, JCtx *c) {
    if (c->kind == JK_TRY) {
        int saved_line = mg->last_line;
        gen_stmt(mg, c->finally_block);
        mg->last_line = saved_line;
    } else if (c->kind == JK_SYNC) {
        load_local(mg, ty_object, c->lock_slot);
        op(mg, MONITOREXIT, -1);
    } else if (c->kind == JK_RES) {
        int skip = new_label(mg);
        load_local(mg, ty_object, c->lock_slot);
        jump(mg, IFNULL, skip);
        load_local(mg, ty_object, c->lock_slot);
        JType *t = c->res_type;
        JClass *rc = t->tag == TY_CLASS ? t->cls : class_need("java/lang/AutoCloseable", 0);
        JMethod *cm = method_find_exact(rc, nmc("close"), nmc("()V"));
        if (!cm) { rc = class_need("java/lang/AutoCloseable", 0); }
        invoke(mg, class_is_interface(rc) ? INVOKEINTERFACE : INVOKEVIRTUAL, rc->name, "close", "()V", class_is_interface(rc));
        place(mg, skip);
    }
}

static void add_gap(JCtx *c, int s, int e) {
    Gap *g = palloc(sizeof(Gap));
    g->start = s;
    g->end = e;
    g->next = c->gaps;
    c->gaps = g;
}

/* run finally blocks / monitor exits between the current context and 'target' (exclusive) */
static void unwind_to(MG *mg, JCtx *target) {
    JCtx *saved = mg->ctx;
    for (JCtx *c = mg->ctx; c && c != target; c = c->prev) {
        if ((c->kind == JK_TRY && c->finally_block) || c->kind == JK_SYNC || c->kind == JK_RES) {
            int s = pc(mg);
            mg->ctx = c->prev;
            gen_finally_code(mg, c);
            mg->ctx = saved;
            int e = pc(mg);
            /* exclude from c and every protected region nested inside it */
            for (JCtx *k = saved; ; k = k->prev) {
                if (k->kind == JK_TRY || k->kind == JK_SYNC || k->kind == JK_RES) add_gap(k, s, e);
                if (k == c) break;
            }
        }
    }
    mg->ctx = saved;
}

static void protect(MG *mg, JCtx *c, int start, int end, int handler, int type) {
    /* split [start,end) around gaps */
    int s = start;
    for (;;) {
        int best = -1, best_end = -1;
        for (Gap *g = c->gaps; g; g = g->next)
            if (g->start >= s && g->start < end && (best < 0 || g->start < best)) { best = g->start; best_end = g->end; }
        if (best < 0) { add_ex(mg, s, end, handler, type); return; }
        add_ex(mg, s, best, handler, type);
        s = best_end;
    }
}

static void gen_try_body(MG *mg, Node *s, Node *res);

static void gen_try(MG *mg, Node *s) {
    JCtx ctx = {0};
    ctx.kind = JK_TRY;
    ctx.finally_block = s->c;
    ctx.prev = mg->ctx;
    int start = pc(mg);
    int end_label = new_label(mg);
    mg->ctx = &ctx;
    if (s->d) gen_try_body(mg, s, s->d);
    else gen_stmt(mg, s->a);
    int body_end = pc(mg);
    if (mg->reachable) {
        if (s->c) {
            mg->ctx = ctx.prev;
            int gs = pc(mg);
            gen_stmt(mg, s->c);
            add_gap(&ctx, gs, pc(mg));
            mg->ctx = &ctx;
        }
        if (mg->reachable) jump(mg, GOTO, end_label);
    }
    int catches_start = pc(mg);
    /* catch clauses protect only the body */
    for (Node *c = s->b; c; c = c->next) {
        int h = pc(mg);
        mg->reachable = true;
        mg->sp = 1;
        if (mg->sp > mg->max_stack) mg->max_stack = mg->sp;
        for (Node *t = c->a; t; t = t->next)
            protect(mg, &ctx, start, body_end, h, cp_class(mg->g, t->type->cls->name));
        Local *l = c->sym;
        l->slot = alloc_local(mg, l->type);
        store_local(mg, l->type, l->slot);
        line(mg, c->pos);
        gen_stmt(mg, c->b);
        if (mg->reachable) {
            if (s->c) {
                mg->ctx = ctx.prev;
                int gs = pc(mg);
                gen_stmt(mg, s->c);
                add_gap(&ctx, gs, pc(mg));
                mg->ctx = &ctx;
            }
            if (mg->reachable) jump(mg, GOTO, end_label);
        }
    }
    int catches_end = pc(mg);
    mg->ctx = ctx.prev;
    if (s->c) {
        /* catch-all: run finally and rethrow */
        int h = pc(mg);
        mg->reachable = true;
        mg->sp = 1;
        if (mg->sp > mg->max_stack) mg->max_stack = mg->sp;
        protect(mg, &ctx, start, body_end, h, 0);
        protect(mg, &ctx, catches_start, catches_end, h, 0);
        int tmp = alloc_local(mg, ty_object);
        store_local(mg, ty_object, tmp);
        gen_stmt(mg, s->c);
        if (mg->reachable) {
            load_local(mg, ty_object, tmp);
            op(mg, ATHROW, -1);
            dead(mg);
        }
    }
    place(mg, end_label);
}

/* try-with-resources: each resource closes in a finally around the rest */
static void gen_try_body(MG *mg, Node *s, Node *res) {
    if (!res) { gen_stmt(mg, s->a); return; }
    int slot;
    JType *rt;
    if (res->kind == N_LOCALVAR) {
        gen_stmt(mg, res);
        Local *l = res->b->sym;
        slot = l->slot;
        rt = l->type;
    } else {
        gen_expr(mg, res->a);
        rt = res->a->type;
        slot = alloc_local(mg, ty_object);
        store_local(mg, ty_object, slot);
    }
    JCtx ctx = {0};
    ctx.kind = JK_RES;
    ctx.lock_slot = slot;
    ctx.res_type = rt;
    ctx.prev = mg->ctx;
    int start = pc(mg);
    mg->ctx = &ctx;
    gen_try_body(mg, s, res->next);
    int body_end = pc(mg);
    mg->ctx = ctx.prev;
    int end = new_label(mg);
    if (mg->reachable) {
        int gs = pc(mg);
        gen_finally_code(mg, &ctx);
        add_gap(&ctx, gs, pc(mg));
        jump(mg, GOTO, end);
    }
    int h = pc(mg);
    mg->reachable = true;
    mg->sp = 1;
    if (mg->sp > mg->max_stack) mg->max_stack = mg->sp;
    protect(mg, &ctx, start, body_end, h, 0);
    int tmp = alloc_local(mg, ty_object);
    store_local(mg, ty_object, tmp);
    gen_finally_code(mg, &ctx);
    load_local(mg, ty_object, tmp);
    op(mg, ATHROW, -1);
    dead(mg);
    place(mg, end);
}

static JCtx *find_target(MG *mg, Node *s, bool is_continue) {
    for (JCtx *c = mg->ctx; c; c = c->prev) {
        if (s->name) {
            if (c->label == s->name) {
                if (is_continue && c->kind != JK_LOOP) jc_error(s->pos, "not a loop label: %s", s->name);
                return c;
            }
            continue;
        }
        if (c->kind == JK_LOOP) return c;
        if (c->kind == JK_SWITCH && !is_continue) return c;
        if (c->kind == JK_SWEXPR) jc_error(s->pos, "attempting to %s out of a switch expression", is_continue ? "continue" : "break");
    }
    if (s->name) jc_error(s->pos, "undefined label: %s", s->name);
    jc_error(s->pos, "%s outside of loop", is_continue ? "continue" : "break");
}

static const char *pending_label;

static void gen_loop_start_l(MG *mg, JCtx *ctx, int brk, int cont, const char *label) {
    memset(ctx, 0, sizeof *ctx);
    ctx->kind = JK_LOOP;
    ctx->brk = brk;
    ctx->cont = cont;
    ctx->label = label;
    ctx->prev = mg->ctx;
    mg->ctx = ctx;
}

static void gen_stmt(MG *mg, Node *s) {
    if (s->kind != N_BLOCK && s->kind != N_LABELED) line(mg, s->pos);
    const char *label = pending_label;
    pending_label = NULL;
#define gen_loop_start(mg, ctx, b, c) gen_loop_start_l(mg, ctx, b, c, label)
    switch (s->kind) {
    case N_BLOCK: {
        int saved = mg->nlocals;
        for (Node *x = s->a; x; x = x->next) gen_stmt(mg, x);
        mg->nlocals = saved;
        return;
    }
    case N_LOCALVAR:
        for (Node *d = s->b; d; d = d->next) {
            Local *l = d->sym;
            l->slot = alloc_local(mg, l->type);
            if (d->a) {
                gen_expr(mg, d->a);
                gen_conv(mg, d->a->type, l->type);
                store_local(mg, l->type, l->slot);
            }
        }
        return;
    case N_EXPRSTMT: {
        Node *e = s->a;
        if (e->kind == N_ASSIGN) { gen_assign(mg, e, false); return; }
        if (e->kind == N_UNARY && (e->op == TK_INC || e->op == TK_DEC)) { gen_incdec(mg, e, false); return; }
        gen_expr(mg, e);
        pop_value(mg, e->type);
        return;
    }
    case N_IF: {
        int f = new_label(mg), end = new_label(mg);
        gen_cond(mg, s->a, false, f);
        gen_stmt(mg, s->b);
        if (s->c) {
            if (mg->reachable) jump(mg, GOTO, end);
            place(mg, f);
            if (mg->label_sp[f] >= 0) mg->reachable = true;
            gen_stmt(mg, s->c);
        } else place(mg, f);
        place(mg, end);
        return;
    }
    case N_WHILE: {
        int top = new_label(mg), end = new_label(mg);
        JCtx ctx;
        place(mg, top);
        gen_loop_start(mg, &ctx, end, top);
        gen_cond(mg, s->a, false, end);
        gen_stmt(mg, s->b);
        if (mg->reachable) jump(mg, GOTO, top);
        mg->ctx = ctx.prev;
        place(mg, end);
        return;
    }
    case N_DOWHILE: {
        int top = new_label(mg), cont = new_label(mg), end = new_label(mg);
        JCtx ctx;
        place(mg, top);
        mg->label_sp[top] = mg->sp;
        gen_loop_start(mg, &ctx, end, cont);
        gen_stmt(mg, s->b);
        place(mg, cont);
        if (mg->reachable) gen_cond(mg, s->a, true, top);
        mg->ctx = ctx.prev;
        place(mg, end);
        return;
    }
    case N_FOR: {
        int saved = mg->nlocals;
        for (Node *x = s->a; x; x = x->next) gen_stmt(mg, x);
        int top = new_label(mg), cont = new_label(mg), end = new_label(mg);
        JCtx ctx;
        place(mg, top);
        mg->label_sp[top] = mg->sp;
        gen_loop_start(mg, &ctx, end, cont);
        if (s->b) gen_cond(mg, s->b, false, end);
        gen_stmt(mg, s->d);
        place(mg, cont);
        if (mg->reachable) {
            for (Node *x = s->c; x; x = x->next) gen_stmt(mg, x);
            jump(mg, GOTO, top);
        }
        mg->ctx = ctx.prev;
        place(mg, end);
        mg->nlocals = saved;
        return;
    }
    case N_FOREACH: {
        int saved = mg->nlocals;
        Local *v = s->a->b->sym;
        int top = new_label(mg), cont = new_label(mg), end = new_label(mg);
        JCtx ctx;
        if (s->op == 1) {
            JType *at = s->b->type;
            int arr = alloc_local(mg, at), len = alloc_local(mg, &ty_int), idx = alloc_local(mg, &ty_int);
            gen_expr(mg, s->b);
            op(mg, DUP, 1);
            store_local(mg, at, arr);
            op(mg, ARRAYLENGTH, 0);
            store_local(mg, &ty_int, len);
            push_int(mg, 0);
            store_local(mg, &ty_int, idx);
            place(mg, top);
            mg->label_sp[top] = mg->sp;
            load_local(mg, &ty_int, idx);
            load_local(mg, &ty_int, len);
            jump(mg, IF_ICMPGE, end);
            load_local(mg, at, arr);
            load_local(mg, &ty_int, idx);
            op(mg, array_op(at->elem, false), type_slots(at->elem) - 2);
            v->slot = alloc_local(mg, v->type);
            gen_conv(mg, at->elem, v->type);
            store_local(mg, v->type, v->slot);
            gen_loop_start(mg, &ctx, end, cont);
            gen_stmt(mg, s->d);
            place(mg, cont);
            if (mg->reachable) {
                emit_raw(mg, IINC); emit_raw(mg, idx); emit_raw(mg, 1);
                jump(mg, GOTO, top);
            }
        } else {
            int it = alloc_local(mg, ty_object);
            gen_expr(mg, s->b);
            invoke(mg, INVOKEINTERFACE, "java/lang/Iterable", "iterator", "()Ljava/util/Iterator;", true);
            store_local(mg, ty_object, it);
            place(mg, top);
            mg->label_sp[top] = mg->sp;
            load_local(mg, ty_object, it);
            invoke(mg, INVOKEINTERFACE, "java/util/Iterator", "hasNext", "()Z", true);
            jump(mg, IFEQ, end);
            load_local(mg, ty_object, it);
            invoke(mg, INVOKEINTERFACE, "java/util/Iterator", "next", "()Ljava/lang/Object;", true);
            v->slot = alloc_local(mg, v->type);
            JType *et = s->type;
            if (type_is_prim(v->type)) gen_conv(mg, ty_object, v->type);
            else { checkcast(mg, type_erasure(et)); gen_conv(mg, et, v->type); }
            store_local(mg, v->type, v->slot);
            gen_loop_start(mg, &ctx, end, cont);
            gen_stmt(mg, s->d);
            place(mg, cont);
            if (mg->reachable) jump(mg, GOTO, top);
        }
        mg->ctx = ctx.prev;
        place(mg, end);
        mg->nlocals = saved;
        return;
    }
    case N_RETURN: {
        Func *f = mg->f;
        JType *rt;
        if (f->lambda) {
            LambdaInfo *li = f->lambda->sym;
            rt = li->sam->ret->tag == TY_VOID ? &ty_void : type_erasure(li->rtype);
        } else rt = f->is_ctor ? &ty_void : f->ret;
        bool has_fin = false;
        for (JCtx *c = mg->ctx; c; c = c->prev)
            if ((c->kind == JK_TRY && c->finally_block) || c->kind == JK_SYNC || c->kind == JK_RES) has_fin = true;
        if (s->a) {
            gen_expr(mg, s->a);
            gen_conv(mg, s->a->type, rt);
            if (has_fin) {
                int tmp = alloc_local(mg, rt);
                store_local(mg, rt, tmp);
                unwind_to(mg, NULL);
                load_local(mg, rt, tmp);
            }
        } else if (has_fin) unwind_to(mg, NULL);
        ret_op(mg, rt);
        return;
    }
    case N_BREAK: {
        JCtx *t = find_target(mg, s, false);
        unwind_to(mg, t);
        jump(mg, GOTO, t->brk);
        return;
    }
    case N_CONTINUE: {
        JCtx *t = find_target(mg, s, true);
        unwind_to(mg, t);
        jump(mg, GOTO, t->cont);
        return;
    }
    case N_YIELD: {
        JCtx *t = mg->ctx;
        while (t && t->kind != JK_SWEXPR) t = t->prev;
        if (!t) jc_error(s->pos, "yield outside of switch expression");
        gen_expr(mg, s->a);
        gen_conv(mg, s->a->type, t->sw_type);
        store_local(mg, t->sw_type, t->sw_tmp);
        unwind_to(mg, t);
        jump(mg, GOTO, t->brk);
        return;
    }
    case N_THROW:
        gen_expr(mg, s->a);
        op(mg, ATHROW, -1);
        dead(mg);
        return;
    case N_TRY: gen_try(mg, s); return;
    case N_SWITCH: {
        JCtx *saved = mg->ctx;
        (void)saved;
        if (label) {
            /* labeled switch: break label targets the switch end */
            JCtx lc = {0};
            lc.kind = JK_LABEL;
            lc.label = label;
            lc.brk = new_label(mg);
            lc.prev = mg->ctx;
            mg->ctx = &lc;
            gen_switch(mg, s, false);
            mg->ctx = lc.prev;
            place(mg, lc.brk);
            return;
        }
        gen_switch(mg, s, false);
        return;
    }
    case N_LABELED: {
        Node *x = s->a;
        if (x->kind == N_WHILE || x->kind == N_DOWHILE || x->kind == N_FOR || x->kind == N_FOREACH) {
            pending_label = s->name;
            gen_stmt(mg, x);
            return;
        }
        JCtx lc = {0};
        lc.kind = JK_LABEL;
        lc.label = s->name;
        lc.brk = new_label(mg);
        lc.prev = mg->ctx;
        mg->ctx = &lc;
        gen_stmt(mg, x);
        mg->ctx = lc.prev;
        place(mg, lc.brk);
        return;
    }
    case N_SYNC: {
        gen_expr(mg, s->a);
        op(mg, DUP, 1);
        int lock = alloc_local(mg, ty_object);
        store_local(mg, ty_object, lock);
        op(mg, MONITORENTER, -1);
        JCtx ctx = {0};
        ctx.kind = JK_SYNC;
        ctx.lock_slot = lock;
        ctx.prev = mg->ctx;
        int start = pc(mg);
        mg->ctx = &ctx;
        gen_stmt(mg, s->b);
        int body_end = pc(mg);
        mg->ctx = ctx.prev;
        int end = new_label(mg);
        if (mg->reachable) {
            load_local(mg, ty_object, lock);
            op(mg, MONITOREXIT, -1);
            jump(mg, GOTO, end);
        }
        int h = pc(mg);
        mg->reachable = true;
        mg->sp = 1;
        if (mg->sp > mg->max_stack) mg->max_stack = mg->sp;
        protect(mg, &ctx, start, body_end, h, 0);
        int tmp = alloc_local(mg, ty_object);
        store_local(mg, ty_object, tmp);
        load_local(mg, ty_object, lock);
        op(mg, MONITOREXIT, -1);
        load_local(mg, ty_object, tmp);
        op(mg, ATHROW, -1);
        dead(mg);
        place(mg, end);
        return;
    }
    case N_ASSERT:            /* assertions are disabled (as on a standard JVM by default) */
    case N_EMPTY:
    case N_LOCALCLASS:
        return;
    default:
        jc_error(s->pos, "internal: cannot generate statement");
    }
}

/* ------------------------------------------------------------------ methods */

static void mg_init(MG *mg, ClassGen *g, Func *f) {
    memset(mg, 0, sizeof *mg);
    mg->g = g;
    mg->f = f;
    mg->reachable = true;
    mg->this_slot = f->is_static ? -1 : 0;
}

static void mg_free(MG *mg) {
    buf_free(&mg->code);
    jm_free(mg->label_pc);
    jm_free(mg->label_sp);
    jm_free(mg->fixes);
    jm_free(mg->ex);
    jm_free(mg->lines);
}

/* finish code, append method_info */
static void mg_emit(MG *mg, uint16_t access, const char *name, const char *desc) {
    ClassGen *g = mg->g;
    /* patch jumps */
    for (int i = 0; i < mg->nfix; i++) {
        Fix *f = &mg->fixes[i];
        int target = mg->label_pc[f->label];
        if (target < 0) jc_fatal("internal: unplaced label");
        int off = target - f->base;
        if (f->wide) {
            mg->code.d[f->at] = (uint8_t)(off >> 24);
            mg->code.d[f->at + 1] = (uint8_t)(off >> 16);
            mg->code.d[f->at + 2] = (uint8_t)(off >> 8);
            mg->code.d[f->at + 3] = (uint8_t)off;
        } else {
            if (off < -32768 || off > 32767) jc_fatal("method %s is too large (jump out of range)", name);
            mg->code.d[f->at] = (uint8_t)(off >> 8);
            mg->code.d[f->at + 1] = (uint8_t)off;
        }
    }
    if (mg->code.n > 65535) jc_fatal("code too large in method %s", name);
    buf_u2(&g->methods, access);
    buf_u2(&g->methods, cp_utf8c(g, name));
    buf_u2(&g->methods, cp_utf8c(g, desc));
    bool has_code = !(access & (ACC_ABSTRACT | ACC_NATIVE));
    buf_u2(&g->methods, has_code ? 1 : 0);
    if (has_code) {
        uint32_t lnt_len = mg->nlines ? 2 + 4u * (uint32_t)mg->nlines : 0;
        uint32_t len = 2 + 2 + 4 + mg->code.n + 2 + 8u * (uint32_t)mg->nex + 2 + (lnt_len ? 6 + lnt_len : 0);
        buf_u2(&g->methods, cp_utf8c(g, "Code"));
        buf_u4(&g->methods, len);
        buf_u2(&g->methods, mg->max_stack + 2);
        buf_u2(&g->methods, mg->max_locals);
        buf_u4(&g->methods, mg->code.n);
        buf_put(&g->methods, mg->code.d, mg->code.n);
        buf_u2(&g->methods, mg->nex);
        for (int i = 0; i < mg->nex; i++) {
            buf_u2(&g->methods, mg->ex[i].start);
            buf_u2(&g->methods, mg->ex[i].end);
            buf_u2(&g->methods, mg->ex[i].handler);
            buf_u2(&g->methods, mg->ex[i].type);
        }
        buf_u2(&g->methods, lnt_len ? 1 : 0);
        if (lnt_len) {
            buf_u2(&g->methods, cp_utf8c(g, "LineNumberTable"));
            buf_u4(&g->methods, lnt_len);
            buf_u2(&g->methods, mg->nlines);
            for (int i = 0; i < mg->nlines; i++) {
                buf_u2(&g->methods, mg->lines[2 * i]);
                buf_u2(&g->methods, mg->lines[2 * i + 1]);
            }
        }
    }
    g->nmethods++;
}

/* generic body: statements, then implicit return */
static void finish_body(MG *mg, JType *rt, uint32_t endpos) {
    if (mg->reachable) {
        if (rt->tag != TY_VOID) jc_error(endpos, "missing return statement");
        line(mg, endpos);
        ret_op(mg, rt);
    }
}

struct CtorExtra {
    int nsyn;                      /* synthetic leading parameters */
    JType *syn[40];
    const char *syn_names[40];     /* field to store into (this$0, val$x), or NULL */
    int super_kind;                /* 0 normal, 1 enum (pass name/ordinal), 2 anonymous (pass params) */
    JMethod *anon_super;
    JType **anon_super_formals;
    uint32_t endpos;
};
typedef struct CtorExtra CtorExtra;

CtorExtra *g_ctor_extra;

static void gen_field_inits(MG *mg) {
    for (Node *x = g_field_inits; x; x = x->next) gen_stmt(mg, x);
}

MG *gen_begin(ClassGen *g, JMethod *m, Func *f, Node *params) {
    MG *mg = jm_alloc(sizeof(MG));
    mg_init(mg, g, f);
    mg->m = m;
    if (!f->is_static) mg->nlocals = 1;
    CtorExtra *ce = f->is_ctor ? g_ctor_extra : NULL;
    mg->ce = ce;
    mg->syn_base = mg->nlocals;
    if (ce) for (int i = 0; i < ce->nsyn; i++) alloc_local(mg, ce->syn[i]);
    for (Node *p = params; p; p = p->next) {
        Local *l = p->sym;
        l->slot = alloc_local(mg, l->type);
    }
    mg->max_locals = mg->nlocals;
    return mg;
}

/* constructor prologue: outer/captured fields, this(...) or super(...), field initialisers.
 * first = the explicit constructor call statement (or NULL). */
void gen_prologue(MG *mgp, Node *first) {
    MG *mg = mgp;
    Func *f = mg->f;
    ClassGen *g = mg->g;
    CtorExtra *ce = mg->ce;
    int syn_base = mg->syn_base;
    bool explicit_this = first && first->a->op == TK_this;
    bool explicit_super = first && first->a->op == TK_super;
    if (!explicit_this && ce) {
        int s = syn_base;
        for (int i = 0; i < ce->nsyn; i++) {
            if (ce->syn_names[i]) {
                load_this(mg);
                load_local(mg, ce->syn[i], s);
                op2(mg, PUTFIELD, cp_field(g, f->cls->name, ce->syn_names[i], type_desc(ce->syn[i])), -1 - type_slots(ce->syn[i]));
            }
            s += type_slots(ce->syn[i]);
        }
    }
    if (first) {
        Node *ec = first->a;
        line(mg, first->pos);
        load_this(mg);
        JMethod *cm = ec->sym;
        if (explicit_this && ce) {
            int s = syn_base;
            for (int i = 0; i < ce->nsyn; i++) { load_local(mg, ce->syn[i], s); s += type_slots(ce->syn[i]); }
        }
        if (explicit_super && cm->owner->is_source && cm->owner->has_outer_this) load_outer(mg, 1);
        gen_args(mg, ec->b, ec->u.p, cm, (ec->flags & NF_VARARGS) != 0);
        const char *desc = cm->owner->is_source ? ctor_desc(cm->owner, cm) : cm->desc;
        int rs;
        int as = desc_slots(desc, &rs);
        op2(mg, INVOKESPECIAL, cp_method(g, cm->owner->name, "<init>", desc, false), -as - 1);
        if (explicit_this) return;
    } else {
        load_this(mg);
        JClass *sup = f->cls->super ? f->cls->super->cls : NULL;
        uint32_t epos = ce ? ce->endpos : 0;
        if (ce && ce->super_kind == 1) {
            load_local(mg, ty_string, 1);
            load_local(mg, &ty_int, 2);
            op2(mg, INVOKESPECIAL, cp_method(g, "java/lang/Enum", "<init>", "(Ljava/lang/String;I)V", false), -3);
        } else if (ce && ce->super_kind == 2 && ce->anon_super) {
            JMethod *sm = ce->anon_super;
            int s = syn_base;
            for (int i = 0; i < ce->nsyn; i++) if (ce->syn_names[i]) s += type_slots(ce->syn[i]);
            const char *sd = sm->owner->is_source ? ctor_desc(sm->owner, sm) : sm->desc;
            const char *p = strchr(sd, '(') + 1;
            while (*p != ')') {
                JType *pt = type_from_desc(&p);
                load_local(mg, pt, s);
                s += type_slots(pt);
            }
            int rs;
            int as = desc_slots(sd, &rs);
            op2(mg, INVOKESPECIAL, cp_method(g, sup->name, "<init>", sd, false), -as - 1);
        } else {
            JMethod *dm = sup ? method_find_exact(sup, nmc("<init>"), nmc("()V")) : NULL;
            const char *sd = "()V";
            if (sup && sup->is_source) {
                JMethod *cands[8];
                int nc = methods_named(sup, nmc("<init>"), cands, 8);
                dm = NULL;
                for (int i = 0; i < nc; i++) if (cands[i]->nparams == 0) dm = cands[i];
                if (!dm) jc_error(epos, "constructor %s in class %s cannot be applied to given types (no default constructor)", sup->simple, sup->simple);
                sd = ctor_desc(sup, dm);
                if (sup->has_outer_this) load_outer(mg, 1);
            } else if (sup && !dm) {
                jc_error(epos, "no default constructor available in %s", sup->simple);
            }
            int rs;
            int as = desc_slots(sd, &rs);
            op2(mg, INVOKESPECIAL, cp_method(g, sup ? sup->name : "java/lang/Object", "<init>", sd, false), -as - 1);
        }
    }
    gen_field_inits(mg);
}

void gen_body_stmt(MG *mg, Node *s) { gen_stmt(mg, s); }

void gen_finish(MG *mg, uint32_t endpos) {
    Func *f = mg->f;
    JMethod *m = mg->m;
    JType *rt = f->is_ctor ? &ty_void : (f->ret ? f->ret : &ty_void);
    finish_body(mg, rt, endpos);
    uint16_t acc = m->access & (ACC_PUBLIC | ACC_PRIVATE | ACC_PROTECTED | ACC_STATIC | ACC_FINAL |
                                ACC_SYNCHRONIZED | ACC_NATIVE | ACC_ABSTRACT | ACC_VARARGS | ACC_SYNTHETIC | ACC_BRIDGE);
    const char *desc = f->is_ctor ? ctor_desc(f->cls, m) : m->desc;
    mg_emit(mg, acc, m->name, desc);
    mg_free(mg);
    jm_free(mg);
}

void gen_method(ClassGen *g, JMethod *m, Func *f, Node *body, Node *params) {
    MG *mg = gen_begin(g, m, f, params);
    if (body && body->pos) line(mg, body->pos);
    Node *first = body ? body->a : NULL;
    if (f->is_ctor) {
        bool expl = first && first->kind == N_EXPRSTMT && first->a->kind == N_EXPLICIT_CTOR;
        gen_prologue(mg, expl ? first : NULL);
        if (expl) first = first->next;
    }
    for (Node *x = first; x; x = x->next) gen_stmt(mg, x);
    gen_finish(mg, body ? (uint32_t)body->u.i : (mg->ce ? mg->ce->endpos : 0));
}

/* <clinit> or other body supplied as a list of statements */
void gen_static_init(ClassGen *g, Func *f, Node *stmts, void (*prefix)(void *mg, void *arg), void *arg) {
    MG mg;
    mg_init(&mg, g, f);
    if (prefix) prefix(&mg, arg);
    for (Node *x = stmts; x; x = x->next) gen_stmt(&mg, x);
    if (mg.reachable) ret_op(&mg, &ty_void);
    mg_emit(&mg, ACC_STATIC, "<clinit>", "()V");
    mg_free(&mg);
}

void gen_abstract(ClassGen *g, JMethod *m) {
    uint16_t acc = m->access & (ACC_PUBLIC | ACC_PRIVATE | ACC_PROTECTED | ACC_STATIC | ACC_ABSTRACT | ACC_NATIVE | ACC_VARARGS);
    buf_u2(&g->methods, acc);
    buf_u2(&g->methods, cp_utf8c(g, m->name));
    buf_u2(&g->methods, cp_utf8c(g, m->desc));
    buf_u2(&g->methods, 0);
    g->nmethods++;
}

/* lambda synthetic methods */
void gen_lambdas(ClassGen *g) {
    while (g->lq_head) {
        Func *f = g->lq_head;
        g->lq_head = f->lambda_queue_next;
        if (!g->lq_head) g->lq_tail = NULL;
        Node *e = f->lambda;
        LambdaInfo *li = e->sym;
        MG mg;
        mg_init(&mg, g, f);
        mg.this_slot = f->captures_this ? 0 : -1;
        f->is_static = !f->captures_this;
        mg.nlocals = f->captures_this ? 1 : 0;
        mg.cap_base = mg.nlocals;
        for (Capture *c = f->caps; c; c = c->next) alloc_local(&mg, c->l->type);
        for (Node *p = e->a; p; p = p->next) {
            Local *l = p->sym;
            l->slot = alloc_local(&mg, type_erasure(l->type));
        }
        line(&mg, e->b->pos);
        JType *rt = li->sam->ret->tag == TY_VOID ? &ty_void : type_erasure(li->rtype);
        if (e->flags & NF_EXPRBODY) {
            Node *b = e->b;
            if (rt->tag == TY_VOID) {
                if (b->kind == N_ASSIGN) gen_assign(&mg, b, false);
                else if (b->kind == N_UNARY && (b->op == TK_INC || b->op == TK_DEC)) gen_incdec(&mg, b, false);
                else { gen_expr(&mg, b); pop_value(&mg, b->type); }
                ret_op(&mg, &ty_void);
            } else {
                gen_expr(&mg, b);
                gen_conv(&mg, b->type, li->rtype);
                gen_conv(&mg, li->rtype, rt);
                ret_op(&mg, rt);
            }
        } else {
            gen_stmt(&mg, e->b);
            if (mg.reachable) {
                if (rt->tag != TY_VOID) jc_error(e->pos, "missing return statement in lambda body");
                ret_op(&mg, &ty_void);
            }
        }
        uint16_t acc = ACC_PRIVATE | ACC_SYNTHETIC | (f->captures_this ? 0 : ACC_STATIC);
        mg_emit(&mg, acc, f->lambda_name, lambda_impl_desc(li, f));
        mg_free(&mg);
    }
}

/* ------------------------------------------------------------------ fields, classes */

void gen_field(ClassGen *g, JField *f) {
    buf_u2(&g->fields, f->access & (ACC_PUBLIC | ACC_PRIVATE | ACC_PROTECTED | ACC_STATIC | ACC_FINAL |
                                    ACC_VOLATILE | ACC_TRANSIENT | ACC_ENUM | ACC_SYNTHETIC));
    buf_u2(&g->fields, cp_utf8c(g, f->name));
    buf_u2(&g->fields, cp_utf8c(g, f->desc));
    buf_u2(&g->fields, 0);
    g->nfields++;
}

void gen_synthetic_field(ClassGen *g, const char *name, const char *desc, int access) {
    buf_u2(&g->fields, access);
    buf_u2(&g->fields, cp_utf8c(g, name));
    buf_u2(&g->fields, cp_utf8c(g, desc));
    buf_u2(&g->fields, 0);
    g->nfields++;
}

ClassGen *cg_begin(JClass *c) {
    ClassGen *g = jm_alloc(sizeof(ClassGen));
    g->cls = c;
    g->cp_count = 1;
    c->gen = g;
    return g;
}

static void mkdirs(const char *path) {
    char buf[300];
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') { *p = 0; plat_fs_mkdir(buf); *p = '/'; }
    }
}

void cg_end(ClassGen *g, const char *out_dir) {
    JClass *c = g->cls;
    Buf out = {0};
    int this_idx = cp_class(g, c->name);
    int super_idx = c->super ? cp_class(g, c->super->cls->name) : (class_is_interface(c) ? cp_class(g, "java/lang/Object") : 0);
    int *ifs = jm_alloc(sizeof(int) * (size_t)(c->nifaces + 1));
    for (int i = 0; i < c->nifaces; i++) ifs[i] = cp_class(g, c->ifaces[i]->cls->name);
    int sf_name = cp_utf8c(g, "SourceFile");
    int sf_val = cp_utf8c(g, c->file ? c->file->name : "Unknown.java");
    int bsm_name = g->nbsm ? cp_utf8c(g, "BootstrapMethods") : 0;
    buf_u4(&out, 0xCAFEBABE);
    buf_u2(&out, 0);
    buf_u2(&out, g->indy ? 52 : 49);
    buf_u2(&out, g->cp_count);
    buf_put(&out, g->cp.d, g->cp.n);
    uint16_t acc = c->access & (ACC_PUBLIC | ACC_FINAL | ACC_INTERFACE | ACC_ABSTRACT | ACC_ENUM | ACC_SYNTHETIC | ACC_ANNOTATION);
    if (c->access & ACC_PROTECTED) acc |= ACC_PUBLIC;
    if (!(acc & ACC_INTERFACE)) acc |= ACC_SUPER;
    buf_u2(&out, acc);
    buf_u2(&out, this_idx);
    buf_u2(&out, super_idx);
    buf_u2(&out, c->nifaces);
    for (int i = 0; i < c->nifaces; i++) buf_u2(&out, ifs[i]);
    buf_u2(&out, g->nfields);
    buf_put(&out, g->fields.d, g->fields.n);
    buf_u2(&out, g->nmethods);
    buf_put(&out, g->methods.d, g->methods.n);
    buf_u2(&out, g->nbsm ? 2 : 1);
    buf_u2(&out, sf_name);
    buf_u4(&out, 2);
    buf_u2(&out, sf_val);
    if (g->nbsm) {
        buf_u2(&out, bsm_name);
        buf_u4(&out, 2 + g->bsms.n);
        buf_u2(&out, g->nbsm);
        buf_put(&out, g->bsms.d, g->bsms.n);
    }
    char path[300];
    snprintf(path, sizeof path, "%s/%s.class", out_dir, c->name);
    if (strchr(c->name, '/')) mkdirs(path);
    int h = plat_fs_open(path, PF_WRITE | PF_CREATE | PF_TRUNC);
    if (h < 0) jc_fatal("cannot write %s", path);
    int32_t w = plat_fs_write(h, out.d, out.n);
    plat_fs_close(h);
    if (w != (int32_t)out.n) jc_fatal("error writing %s", path);
    written_count++;
    buf_free(&out);
    buf_free(&g->cp);
    buf_free(&g->fields);
    buf_free(&g->methods);
    buf_free(&g->bsms);
    for (int i = 0; i < CP_BUCKETS; i++) {
        CPEnt *e = g->tab[i];
        while (e) { CPEnt *n = e->next; jm_free(e); e = n; }
    }
    jm_free(ifs);
    c->gen = NULL;
    jm_free(g);
}

/* helpers used by the driver for synthetic code */
void gen_emit_enum_clinit(void *mgp, void *arg);
void *gen_mg_for(ClassGen *g, Func *f);

/* ------------------------------------------------------------------ enums & records */

typedef struct EnumInit { JClass *c; Node **news; const char **names; int n; } EnumInit;

void gen_enum_methods(ClassGen *g, JClass *c) {
    Func f = {0};
    f.cls = c;
    f.is_static = 1;
    MG mg;
    const char *arr = nmf("[L%s;", c->name);
    mg_init(&mg, g, &f);
    op2(&mg, GETSTATIC, cp_field(g, c->name, "$VALUES", arr), 1);
    invoke(&mg, INVOKEVIRTUAL, arr, "clone", "()Ljava/lang/Object;", false);
    op2(&mg, CHECKCAST, cp_class(g, arr), 0);
    op(&mg, ARETURN, -1);
    mg_emit(&mg, ACC_PUBLIC | ACC_STATIC, "values", nmf("()%s", arr));
    mg_free(&mg);
    mg_init(&mg, g, &f);
    mg.max_locals = 1;
    ldc(&mg, cp_class(g, c->name), 1);
    op(&mg, ALOAD + 17, 1);
    invoke(&mg, INVOKESTATIC, "java/lang/Enum", "valueOf", "(Ljava/lang/Class;Ljava/lang/String;)Ljava/lang/Enum;", false);
    op2(&mg, CHECKCAST, cp_class(g, c->name), 0);
    op(&mg, ARETURN, -1);
    mg_emit(&mg, ACC_PUBLIC | ACC_STATIC, "valueOf", nmf("(Ljava/lang/String;)L%s;", c->name));
    mg_free(&mg);
}

void gen_enum_clinit_prefix(void *mgp, void *arg) {
    MG *mg = mgp;
    EnumInit *ei = arg;
    JClass *c = ei->c;
    const char *td = nmf("L%s;", c->name);
    for (int i = 0; i < ei->n; i++) {
        Node *nw = ei->news[i];
        JMethod *m = nw->sym;
        line(mg, nw->pos);
        op2(mg, NEW, cp_class(mg->g, c->name), 1);
        op(mg, DUP, 1);
        ldc(mg, cp_string(mg->g, ei->names[i], (uint32_t)strlen(ei->names[i])), 1);
        push_int(mg, i);
        int na = node_count(nw->b);
        bool va = m->varargs && (na != m->nparams || (na && nw->b && ({ Node *l = nw->b; while (l->next) l = l->next; l->type->tag != TY_ARRAY; })));
        gen_args(mg, nw->b, va ? NULL : nw->u.p, m, va);
        const char *d = ctor_desc(c, m);
        int rs;
        int as = desc_slots(d, &rs);
        op2(mg, INVOKESPECIAL, cp_method(mg->g, c->name, "<init>", d, false), -as - 1);
        op2(mg, PUTSTATIC, cp_field(mg->g, c->name, ei->names[i], td), -1);
    }
    push_int(mg, ei->n);
    op2(mg, ANEWARRAY, cp_class(mg->g, c->name), 0);
    for (int i = 0; i < ei->n; i++) {
        op(mg, DUP, 1);
        push_int(mg, i);
        op2(mg, GETSTATIC, cp_field(mg->g, c->name, ei->names[i], td), 1);
        op(mg, AASTORE, -3);
    }
    op2(mg, PUTSTATIC, cp_field(mg->g, c->name, "$VALUES", nmf("[L%s;", c->name)), -1);
}

void gen_record_methods(ClassGen *g, JClass *c, JField **fields, int n, bool ts, bool hc, bool eq) {
    if (!ts && !hc && !eq) return;
    int bm = cp_mhandle(g, 6, cp_method(g, "java/lang/runtime/ObjectMethods", "bootstrap",
        "(Ljava/lang/invoke/MethodHandles$Lookup;Ljava/lang/String;Ljava/lang/invoke/TypeDescriptor;"
        "Ljava/lang/Class;Ljava/lang/String;[Ljava/lang/invoke/MethodHandle;)Ljava/lang/Object;", false));
    int args[66];
    int na = 0;
    args[na++] = cp_class(g, c->name);
    char names[400];
    size_t nn = 0;
    names[0] = 0;
    for (int i = 0; i < n; i++) nn += (size_t)snprintf(names + nn, sizeof names - nn, "%s%s", i ? ";" : "", fields[i]->name);
    args[na++] = cp_string(g, names, (uint32_t)nn);
    for (int i = 0; i < n && na < 66; i++) args[na++] = cp_mhandle(g, 1, cp_field(g, c->name, fields[i]->name, fields[i]->desc));
    int b = add_bsm(g, bm, args, na);
    Func f = {0};
    f.cls = c;
    struct { bool on; const char *name, *mdesc, *idesc; int ret; int nargs; } ms[3] = {
        {ts, "toString", "()Ljava/lang/String;", NULL, ARETURN, 1},
        {hc, "hashCode", "()I", NULL, IRETURN, 1},
        {eq, "equals", "(Ljava/lang/Object;)Z", NULL, IRETURN, 2},
    };
    ms[0].idesc = nmf("(L%s;)Ljava/lang/String;", c->name);
    ms[1].idesc = nmf("(L%s;)I", c->name);
    ms[2].idesc = nmf("(L%s;Ljava/lang/Object;)Z", c->name);
    for (int k = 0; k < 3; k++) {
        if (!ms[k].on) continue;
        MG mg;
        mg_init(&mg, g, &f);
        mg.max_locals = ms[k].nargs;
        op(&mg, ALOAD + 17, 1);
        if (ms[k].nargs == 2) op(&mg, ALOAD + 18, 1);
        int nat = cp_nat(g, ms[k].name, ms[k].idesc);
        uint8_t ib[5] = {18, (uint8_t)(b >> 8), (uint8_t)b, (uint8_t)(nat >> 8), (uint8_t)nat};
        int idx = cp_find(g, (const char *)ib, 5, 1, ib, 5);
        emit_raw(&mg, INVOKEDYNAMIC);
        emit_u2(&mg, idx);
        emit_u2(&mg, 0);
        adj(&mg, 1 - ms[k].nargs);
        op(&mg, ms[k].ret, -1);
        mg_emit(&mg, ACC_PUBLIC | ACC_FINAL, ms[k].name, ms[k].mdesc);
        mg_free(&mg);
    }
}

/* bridge: erased signature of an overridden generic method forwarding to the real one */
void gen_bridge_method(ClassGen *g, JClass *c, JMethod *target, const char *bdesc) {
    Func f = {0};
    f.cls = c;
    MG mg;
    mg_init(&mg, g, &f);
    mg.nlocals = 1;
    load_this(&mg);
    const char *p = bdesc + 1;
    const char *tp = target->desc + 1;
    while (*p != ')') {
        JType *bt = type_from_desc(&p);
        JType *tt = type_from_desc(&tp);
        int slot = alloc_local(&mg, bt);
        load_local(&mg, bt, slot);
        if (type_is_ref(tt) && !type_same(type_erasure(bt), type_erasure(tt))) checkcast(&mg, tt);
    }
    invoke(&mg, class_is_interface(c) ? INVOKEINTERFACE : INVOKEVIRTUAL, c->name, target->name, target->desc, class_is_interface(c));
    JType *rt = desc_ret(bdesc);
    ret_op(&mg, rt);
    mg_emit(&mg, ACC_PUBLIC | ACC_SYNTHETIC | ACC_BRIDGE, target->name, bdesc);
    mg_free(&mg);
}
