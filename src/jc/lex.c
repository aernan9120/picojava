/*
 * Java lexer. Works on an in-memory source; can start at any offset (method
 * bodies are re-lexed on demand). String literals are produced as modified
 * UTF-8 (the class file encoding).
 */
#include "jc.h"
#include <string.h>
#include <stdlib.h>

static const char *const kw_names[] = {
    "abstract", "assert", "boolean", "break", "byte", "case", "catch", "char",
    "class", "const", "continue", "default", "do", "double", "else", "enum",
    "extends", "final", "finally", "float", "for", "goto", "if", "implements",
    "import", "instanceof", "int", "interface", "long", "native", "new",
    "package", "private", "protected", "public", "return", "short", "static",
    "strictfp", "super", "switch", "synchronized", "this", "throw", "throws",
    "transient", "try", "void", "volatile", "while", "true", "false", "null",
};

static const char *const op_names[] = {
    "(", ")", "{", "}", "[", "]", ";", ",", ".", "...", "@", "::", "=", ">", "<", "!", "~",
    "?", ":", "->", "==", "<=", ">=", "!=", "&&", "||", "++", "--", "+", "-", "*", "/", "&",
    "|", "^", "%", "<<", ">>", ">>>", "+=", "-=", "*=", "/=", "&=", "|=", "^=", "%=", "<<=",
    ">>=", ">>>=",
};

const char *tok_name(int k) {
    switch (k) {
    case TK_EOF: return "end of file";
    case TK_IDENT: return "identifier";
    case TK_INT: case TK_LONG: case TK_FLOAT: case TK_DOUBLE: return "number";
    case TK_CHAR: return "character literal";
    case TK_STRING: return "string literal";
    }
    if (k >= TK_abstract && k <= TK_LAST_KW) return kw_names[k - TK_abstract];
    if (k >= TK_LPAREN && k < TK_COUNT) return op_names[k - TK_LPAREN];
    return "?";
}

void lex_init(Lexer *L, const char *src, uint32_t len, uint32_t off, int line, int col) {
    memset(L, 0, sizeof *L);
    L->src = src;
    L->len = len;
    L->off = off;
    L->line = line;
    L->col = col;
    lex_next(L);
}

static inline int peekc(Lexer *L, uint32_t k) { return L->off + k < L->len ? (uint8_t)L->src[L->off + k] : -1; }
static inline int getc_(Lexer *L) {
    if (L->off >= L->len) return -1;
    int c = (uint8_t)L->src[L->off++];
    if (c == '\n') { L->line++; L->col = 1; }
    else if ((c & 0xC0) != 0x80) L->col++;
    return c;
}

static void skip_ws(Lexer *L) {
    for (;;) {
        int c = peekc(L, 0);
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') { getc_(L); continue; }
        if (c == '/' && peekc(L, 1) == '/') {
            while ((c = peekc(L, 0)) >= 0 && c != '\n') getc_(L);
            continue;
        }
        if (c == '/' && peekc(L, 1) == '*') {
            uint32_t p = POS(L->line, L->col);
            getc_(L); getc_(L);
            for (;;) {
                c = getc_(L);
                if (c < 0) jc_error(p, "unclosed comment");
                if (c == '*' && peekc(L, 0) == '/') { getc_(L); break; }
            }
            continue;
        }
        break;
    }
}

static bool is_id_start(int c) { return c == '_' || c == '$' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80; }
static bool is_id_part(int c) { return is_id_start(c) || (c >= '0' && c <= '9'); }

/* ---- literal text builder (in the current pool) ---- */
typedef struct { char *d; uint32_t n, cap; } SB;
static void sb_c(SB *s, int c) {
    if (s->n + 1 > s->cap) {
        uint32_t nc = s->cap ? s->cap * 2 : 32;
        char *nd = palloc(nc);
        if (s->n) memcpy(nd, s->d, s->n);
        s->d = nd;
        s->cap = nc;
    }
    s->d[s->n++] = (char)c;
}
/* append a UTF-16 code unit as modified UTF-8 */
static void sb_u16(SB *s, unsigned u) {
    if (u != 0 && u < 0x80) sb_c(s, (int)u);
    else if (u < 0x800) { sb_c(s, 0xC0 | (u >> 6)); sb_c(s, 0x80 | (u & 0x3F)); }
    else { sb_c(s, 0xE0 | (u >> 12)); sb_c(s, 0x80 | ((u >> 6) & 0x3F)); sb_c(s, 0x80 | (u & 0x3F)); }
}
static void sb_cp(SB *s, unsigned cp) {
    if (cp >= 0x10000) {
        cp -= 0x10000;
        sb_u16(s, 0xD800 | (cp >> 10));
        sb_u16(s, 0xDC00 | (cp & 0x3FF));
    } else sb_u16(s, cp);
}

static int hexv(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* read one (possibly escaped) character of a char/string literal; returns code point */
static unsigned lit_char(Lexer *L, uint32_t p) {
    int c = getc_(L);
    if (c < 0 || c == '\n') jc_error(p, "unclosed literal");
    if (c == '\\') {
        int e = getc_(L);
        switch (e) {
        case 'b': return 8;
        case 't': return 9;
        case 'n': return 10;
        case 'f': return 12;
        case 'r': return 13;
        case 's': return ' ';
        case '"': return '"';
        case '\'': return '\'';
        case '\\': return '\\';
        case 'u': {
            while (peekc(L, 0) == 'u') getc_(L);
            unsigned v = 0;
            for (int i = 0; i < 4; i++) {
                int h = hexv(getc_(L));
                if (h < 0) jc_error(p, "bad \\u escape");
                v = v * 16 + (unsigned)h;
            }
            return v;
        }
        default:
            if (e >= '0' && e <= '7') {
                unsigned v = (unsigned)(e - '0');
                int max = e <= '3' ? 2 : 1;
                for (int i = 0; i < max && peekc(L, 0) >= '0' && peekc(L, 0) <= '7'; i++) v = v * 8 + (unsigned)(getc_(L) - '0');
                return v;
            }
            jc_error(p, "illegal escape character");
        }
    }
    if (c < 0x80) return (unsigned)c;
    /* decode UTF-8 */
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    unsigned v = (unsigned)c & (0x3F >> n);
    for (int i = 0; i < n; i++) v = (v << 6) | ((unsigned)getc_(L) & 0x3F);
    return v;
}

static void lex_text_block(Lexer *L, uint32_t p) {
    /* opening """ already consumed; skip to end of line */
    while (peekc(L, 0) == ' ' || peekc(L, 0) == '\t') getc_(L);
    if (peekc(L, 0) == '\r') getc_(L);
    if (getc_(L) != '\n') jc_error(p, "text block must start on a new line");
    /* collect raw lines first */
    uint32_t start = L->off, end;
    for (;;) {
        int c = peekc(L, 0);
        if (c < 0) jc_error(p, "unclosed text block");
        if (c == '"' && peekc(L, 1) == '"' && peekc(L, 2) == '"') { end = L->off; getc_(L); getc_(L); getc_(L); break; }
        if (c == '\\') getc_(L);
        getc_(L);
    }
    /* minimal indentation over non-blank lines (and the closing line) */
    int minind = 1 << 30;
    uint32_t i = start;
    while (i <= end) {
        uint32_t ls = i;
        int ind = 0;
        while (i < end && (L->src[i] == ' ' || L->src[i] == '\t')) { i++; ind++; }
        bool blank = (i >= end || L->src[i] == '\n' || L->src[i] == '\r');
        if (!blank || i >= end) { if (ind < minind) minind = ind; }
        while (i < end && L->src[i] != '\n') i++;
        i++;
        (void)ls;
    }
    if (minind == 1 << 30) minind = 0;
    SB sb = {0};
    i = start;
    while (i < end) {
        /* strip indentation */
        int k = 0;
        while (k < minind && i < end && (L->src[i] == ' ' || L->src[i] == '\t')) { i++; k++; }
        uint32_t le = i;
        while (le < end && L->src[le] != '\n') le++;
        uint32_t te = le;
        while (te > i && (L->src[te - 1] == ' ' || L->src[te - 1] == '\t' || L->src[te - 1] == '\r')) te--;
        /* process escapes in [i, te) */
        Lexer sub = *L;
        sub.src = L->src;
        sub.off = i;
        while (sub.off < te) {
            if (sub.src[sub.off] == '\\' && sub.off + 1 < te && sub.src[sub.off + 1] == '\n') { sub.off += 2; continue; }
            sb_cp(&sb, lit_char(&sub, p));
        }
        if (le < end) {
            if (!(te > i && L->src[te - 1] == '\\')) sb_c(&sb, '\n');
        }
        i = le + 1;
    }
    L->tok.kind = TK_STRING;
    L->tok.str = sb.d ? sb.d : "";
    L->tok.slen = sb.n;
}

static void lex_number(Lexer *L, uint32_t p) {
    char buf[80];
    int n = 0;
    int c0 = peekc(L, 0);
    int radix = 10;
    if (c0 == '0' && (peekc(L, 1) == 'x' || peekc(L, 1) == 'X')) { radix = 16; getc_(L); getc_(L); }
    else if (c0 == '0' && (peekc(L, 1) == 'b' || peekc(L, 1) == 'B')) { radix = 2; getc_(L); getc_(L); }
    bool is_float = false;
    for (;;) {
        int c = peekc(L, 0);
        if (c == '_') { getc_(L); continue; }
        bool ok;
        if (radix == 16) ok = hexv(c) >= 0;
        else if (radix == 2) ok = c == '0' || c == '1';
        else {
            ok = (c >= '0' && c <= '9');
            if (c == '.' && peekc(L, 1) >= '0' && peekc(L, 1) <= '9') { ok = true; is_float = true; }
            else if (c == '.' && !is_float && !(is_id_start(peekc(L, 1)) || peekc(L, 1) == '.')) { ok = true; is_float = true; }
            else if ((c == 'e' || c == 'E')) {
                ok = true; is_float = true;
                if (n < 78) buf[n++] = (char)getc_(L);
                c = peekc(L, 0);
                if (c == '+' || c == '-') { if (n < 78) buf[n++] = (char)getc_(L); }
                continue;
            }
        }
        if (!ok) break;
        if (n < 78) buf[n++] = (char)getc_(L);
    }
    buf[n] = 0;
    int c = peekc(L, 0);
    if (c == 'f' || c == 'F') { getc_(L); L->tok.kind = TK_FLOAT; L->tok.dval = (float)strtod(buf, NULL); return; }
    if (c == 'd' || c == 'D') { getc_(L); L->tok.kind = TK_DOUBLE; L->tok.dval = strtod(buf, NULL); return; }
    if (is_float) { L->tok.kind = TK_DOUBLE; L->tok.dval = strtod(buf, NULL); return; }
    bool is_long = (c == 'l' || c == 'L');
    if (is_long) getc_(L);
    if (radix == 10 && n > 1 && buf[0] == '0') radix = 8;
    uint64_t v = 0;
    for (int i = 0; i < n; i++) {
        int d = hexv(buf[i]);
        if (d < 0 || d >= radix) jc_error(p, "malformed number");
        uint64_t nv = v * (uint64_t)radix + (uint64_t)d;
        if (radix == 10 && nv / (uint64_t)radix != v) jc_error(p, "number too large");
        v = nv;
    }
    if (is_long) {
        L->tok.kind = TK_LONG;
        L->tok.ival = (int64_t)v;
    } else {
        if (radix == 10 ? v > 2147483648ULL : v > 0xFFFFFFFFULL) jc_error(p, "integer number too large");
        L->tok.kind = TK_INT;
        L->tok.ival = radix == 10 ? (int64_t)v : (int64_t)(int32_t)(uint32_t)v;
    }
}

void lex_next(Lexer *L) {
    L->prev_end = L->off;
    L->prev_pos = POS(L->line, L->col);
    skip_ws(L);
    Token *t = &L->tok;
    t->pos = POS(L->line, L->col);
    t->off = L->off;
    t->name = NULL;
    int c = peekc(L, 0);
    if (c < 0) { t->kind = TK_EOF; return; }
    if (is_id_start(c)) {
        uint32_t s = L->off;
        while (is_id_part(peekc(L, 0))) getc_(L);
        uint32_t n = L->off - s;
        const char *w = L->src + s;
        /* keyword? */
        if (n >= 2 && n <= 12 && w[0] >= 'a' && w[0] <= 'w') {
            for (int k = 0; k < (int)(sizeof kw_names / sizeof *kw_names); k++)
                if (strlen(kw_names[k]) == n && memcmp(kw_names[k], w, n) == 0) { t->kind = TK_abstract + k; return; }
        }
        t->kind = TK_IDENT;
        t->name = nm(w, n);
        return;
    }
    if ((c >= '0' && c <= '9') || (c == '.' && peekc(L, 1) >= '0' && peekc(L, 1) <= '9')) { lex_number(L, t->pos); return; }
    if (c == '"') {
        if (peekc(L, 1) == '"' && peekc(L, 2) == '"') { getc_(L); getc_(L); getc_(L); lex_text_block(L, t->pos); return; }
        getc_(L);
        SB sb = {0};
        while (peekc(L, 0) != '"') {
            if (peekc(L, 0) < 0 || peekc(L, 0) == '\n') jc_error(t->pos, "unclosed string literal");
            sb_cp(&sb, lit_char(L, t->pos));
        }
        getc_(L);
        t->kind = TK_STRING;
        t->str = sb.d ? sb.d : "";
        t->slen = sb.n;
        return;
    }
    if (c == '\'') {
        getc_(L);
        unsigned v = lit_char(L, t->pos);
        if (getc_(L) != '\'') jc_error(t->pos, "unclosed character literal");
        t->kind = TK_CHAR;
        t->ival = (int64_t)(v & 0xFFFF);
        return;
    }
    /* operators: longest match */
    static const struct { const char *s; int k; } ops[] = {
        {">>>=", TK_USHREQ}, {"<<=", TK_SHLEQ}, {">>=", TK_SHREQ}, {">>>", TK_USHR}, {"...", TK_ELLIPSIS},
        {"::", TK_COLONCOLON}, {"->", TK_ARROW}, {"==", TK_EQ}, {"<=", TK_LE}, {">=", TK_GE}, {"!=", TK_NE},
        {"&&", TK_ANDAND}, {"||", TK_OROR}, {"++", TK_INC}, {"--", TK_DEC}, {"<<", TK_SHL}, {">>", TK_SHR},
        {"+=", TK_PLUSEQ}, {"-=", TK_MINUSEQ}, {"*=", TK_STAREQ}, {"/=", TK_SLASHEQ}, {"&=", TK_AMPEQ},
        {"|=", TK_BAREQ}, {"^=", TK_CARETEQ}, {"%=", TK_PERCENTEQ},
        {"(", TK_LPAREN}, {")", TK_RPAREN}, {"{", TK_LBRACE}, {"}", TK_RBRACE}, {"[", TK_LBRACK},
        {"]", TK_RBRACK}, {";", TK_SEMI}, {",", TK_COMMA}, {".", TK_DOT}, {"@", TK_AT}, {"=", TK_ASSIGN},
        {">", TK_GT}, {"<", TK_LT}, {"!", TK_NOT}, {"~", TK_TILDE}, {"?", TK_QUES}, {":", TK_COLON},
        {"+", TK_PLUS}, {"-", TK_MINUS}, {"*", TK_STAR}, {"/", TK_SLASH}, {"&", TK_AMP}, {"|", TK_BAR},
        {"^", TK_CARET}, {"%", TK_PERCENT},
    };
    for (size_t i = 0; i < sizeof ops / sizeof *ops; i++) {
        size_t n = strlen(ops[i].s);
        if (L->off + n <= L->len && memcmp(L->src + L->off, ops[i].s, n) == 0) {
            for (size_t k = 0; k < n; k++) getc_(L);
            t->kind = ops[i].k;
            return;
        }
    }
    jc_error(t->pos, "illegal character '%c'", c);
}
