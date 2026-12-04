/*
 * PicoJVM IDE: a small Java editor with syntax colouring, plus compile & run
 * through the on-device compiler (src/jc).
 *
 * Screen (53x26 on the PicoCalc):
 *   row 0          F1-F5 key legend
 *   rows 1..N      text with line numbers
 *   row ROWS-2     F6-F10 key legend (Shift+F1..F5)
 *   row ROWS-1     status / prompts / compiler messages
 *
 * Memory: the editor and the compiler share the (idle) Java heap block:
 *   [ text buffer | undo log | clipboard | compiler work area ]
 * Running a program reuses all of it, so the file is saved before running
 * and reloaded afterwards.
 */
#include "ide.h"
#include "../platform/platform.h"
#include "../jc/jc.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

#define F(n) ((n) == 10 ? 0x90 : 0x80 + (n))

/* colours: indices into the IDE's own palette (Code.org Java Lab's dark
 * theme, a One Dark variant), sent as 24-bit colour escapes */
enum {
    C_BG = 0, C_RED, C_GREEN, C_ORANGE, C_BLUE, C_PURPLE, C_CYAN, C_GRAY,
    C_DGRAY, C_CORAL, C_BGREEN, C_YELLOW, C_BBLUE, C_COMMENT, C_SELBG, C_WHITE
};
static const uint32_t pal_rgb[16] = {
    0x282c34, 0xbe5046, 0x98c379, 0xd19a66, 0x3b5f9e, 0xc678dd, 0x56b6c2, 0xabb2bf,
    0x5c6370, 0xe06c75, 0x98c379, 0xe5c07b, 0x61afef, 0x7f848e, 0x4b5263, 0xffffff,
};
#define A(fg, bg) ((uint8_t)((fg) | ((bg) << 4)))

static const uint8_t AT_TEXT = A(C_GRAY, C_BG);            /* punctuation */
static const uint8_t AT_KW = A(C_PURPLE, C_BG);            /* class new import void if for return ... */
static const uint8_t AT_MOD = A(C_YELLOW, C_BG);           /* public private static final ... */
static const uint8_t AT_TYPE = A(C_YELLOW, C_BG);          /* int double boolean ... */
static const uint8_t AT_STR = A(C_GREEN, C_BG);            /* "strings" 'c' */
static const uint8_t AT_NUM = A(C_ORANGE, C_BG);           /* 1.5 42 0xFF true false null */
static const uint8_t AT_COMMENT = A(C_COMMENT, C_BG);
static const uint8_t AT_CLASS = A(C_YELLOW, C_BG);         /* String Scanner (as types) */
static const uint8_t AT_NAME = A(C_CORAL, C_BG);           /* variables, declared names */
static const uint8_t AT_METHOD = A(C_BBLUE, C_BG);         /* method calls */
static const uint8_t AT_MEMBER = A(C_CYAN, C_BG);          /* .field .package */
static const uint8_t AT_OP = A(C_CYAN, C_BG);              /* = + - * / < > ! & | ? : */
static const uint8_t AT_ANNOT = A(C_YELLOW, C_BG);
static const uint8_t AT_GUTTER = A(C_DGRAY, C_BG);
static const uint8_t AT_GUTTER_CUR = A(C_GRAY, C_BG);
static const uint8_t AT_BAR = A(C_WHITE, C_DGRAY);         /* key legend rows */
static const uint8_t AT_BARSEP = A(C_GRAY, C_DGRAY);
static const uint8_t AT_STATUS = A(C_WHITE, C_DGRAY);
static const uint8_t AT_ERR = A(C_WHITE, C_RED);
static const uint8_t AT_OK = A(C_BG, C_BGREEN);

#define MAXCOLS 64
#define MAXROWS 40
#define GUTTER 4

static int COLS, ROWS, TROWS, TCOLS;
static const IdeHooks *hooks;

/* ------------------------------------------------------------------ screen */

typedef struct { uint8_t ch, at; } Cell;
static Cell (*scr)[MAXCOLS], (*shown)[MAXCOLS];   /* in the IDE memory block */
static bool shown_valid;
static int cur_row, cur_col;   /* cursor position on screen */
static char obuf[512];
static int on;

static void oflush(void) { if (on) plat_console_write(obuf, (size_t)on); on = 0; }
static void oput(const char *s, int n) {
    if (on + n > (int)sizeof obuf) oflush();
    memcpy(obuf + on, s, (size_t)n);
    on += n;
}
static void oputs(const char *s) { oput(s, (int)strlen(s)); }

static void put(int r, int c, int ch, uint8_t at) {
    if (r < 0 || r >= ROWS || c < 0 || c >= COLS) return;
    scr[r][c].ch = (uint8_t)ch;
    scr[r][c].at = at;
}
static void puts_at(int r, int c, const char *s, uint8_t at) { while (*s && c < COLS) put(r, c++, (uint8_t)*s++, at); }
static void fill_row(int r, uint8_t at) { for (int c = 0; c < COLS; c++) put(r, c, ' ', at); }

static void attr_seq(uint8_t at) {
    char b[48];
    uint32_t f = pal_rgb[at & 15], g = pal_rgb[at >> 4];
    int n = snprintf(b, sizeof b, "\033[38;2;%u;%u;%u;48;2;%u;%u;%um", (unsigned)(f >> 16), (unsigned)(f >> 8 & 255),
                     (unsigned)(f & 255), (unsigned)(g >> 16), (unsigned)(g >> 8 & 255), (unsigned)(g & 255));
    oput(b, n);
}

static void present(void) {
    int last_at = -1;
    oputs("\033[?25l");
    for (int r = 0; r < ROWS; r++) {
        int c = 0;
        while (c < COLS) {
            if (shown_valid && scr[r][c].ch == shown[r][c].ch && scr[r][c].at == shown[r][c].at) { c++; continue; }
            char b[16];
            oput(b, snprintf(b, sizeof b, "\033[%d;%dH", r + 1, c + 1));
            while (c < COLS && !(shown_valid && scr[r][c].ch == shown[r][c].ch && scr[r][c].at == shown[r][c].at)) {
                if (scr[r][c].at != last_at) { attr_seq(scr[r][c].at); last_at = scr[r][c].at; }
                char ch = (char)scr[r][c].ch;
                oput(&ch, 1);
                shown[r][c] = scr[r][c];
                c++;
            }
        }
    }
    shown_valid = true;
    char b[24];
    oputs("\033[0m");
    oput(b, snprintf(b, sizeof b, "\033[%d;%dH\033[?25h", cur_row + 1, cur_col + 1));
    oflush();
    plat_console_flush();
}

static void invalidate(void) {
    shown_valid = false;
    oputs("\033[0m\033[2J");
    oflush();
}

/* ------------------------------------------------------------------ keys */

static int get_key(void) {
    for (;;) {
        if (plat_break_pressed()) return 'c' | KEV_CTRL;
        int ev = plat_key_event();
        if (ev < 0) { plat_idle(10000); continue; }
        if (ev & KEV_RELEASE) continue;
        int k = ev & 0xff;
        if (k == PK_SHIFT_L || k == PK_SHIFT_R || k == PK_CTRL || k == PK_ALT || k == PK_CAPS || k == PK_SYM) continue;
        if ((ev & KEV_SHIFT) && k >= F(1) && k <= F(5)) ev = (ev & ~(0xff | KEV_SHIFT)) | (k == F(5) ? F(10) : k + 5);
        return ev;
    }
}

/* ------------------------------------------------------------------ text buffer (gap buffer) */

static char *buf;
static uint32_t cap, gs, ge;          /* gap [gs, ge) */
static uint32_t cur;                  /* cursor offset */
static int64_t sel = -1;              /* selection anchor or -1 */
static uint32_t top;                  /* offset of first visible line */
static int hscroll;
static int want_col = -1;
static bool modified;
static char path[256];                /* current file ("" = untitled) */
static char msg[128];
static uint8_t msg_at;

/* undo log and clipboard */
static uint8_t *undo;
static uint32_t undo_cap, undo_len;
static char *clip;
static uint32_t clip_cap, clip_len;
static uint8_t *work;                 /* compiler area */
static uint8_t *line_attrs;           /* 1024 bytes */
static size_t work_size;
static uint8_t *big_work;              /* text+undo+screens+work: for big compiles */
static size_t big_size;

static inline uint32_t tlen(void) { return cap - (ge - gs); }
static inline char at_(uint32_t i) { return i < gs ? buf[i] : buf[i + (ge - gs)]; }

static void move_gap(uint32_t pos) {
    if (pos < gs) {
        uint32_t n = gs - pos;
        memmove(buf + ge - n, buf + pos, n);
        gs -= n; ge -= n;
    } else if (pos > gs) {
        uint32_t n = pos - gs;
        memmove(buf + gs, buf + ge, n);
        gs += n; ge += n;
    }
}

/* undo records: [kind:1][pos:4][len:4][bytes...][total:4] ; kind 1 = insert, 2 = delete */
static void undo_push(int kind, uint32_t pos, const char *s, uint32_t n) {
    uint32_t need = 13 + n;
    if (need > undo_cap) { undo_len = 0; return; }
    /* merge consecutive single-character inserts */
    if (kind == 1 && n == 1 && s[0] != '\n' && undo_len >= 13) {
        uint32_t total;
        memcpy(&total, undo + undo_len - 4, 4);
        uint8_t *r = undo + undo_len - total;
        uint32_t rp, rl;
        memcpy(&rp, r + 1, 4);
        memcpy(&rl, r + 5, 4);
        if (r[0] == 1 && rp + rl == pos && rl < 64 && undo_len + 1 <= undo_cap) {
            /* append one byte: shift the trailer */
            undo[undo_len - 4] = (uint8_t)s[0];
            rl++;
            memcpy(r + 5, &rl, 4);
            total++;
            memcpy(undo + undo_len - 3, &total, 4);
            undo_len++;
            return;
        }
    }
    while (undo_len + need > undo_cap) {
        /* drop the oldest record */
        uint32_t first_total;
        uint32_t fl;
        memcpy(&fl, undo + 5, 4);
        first_total = 13 + fl;
        memmove(undo, undo + first_total, undo_len - first_total);
        undo_len -= first_total;
    }
    uint8_t *r = undo + undo_len;
    r[0] = (uint8_t)kind;
    memcpy(r + 1, &pos, 4);
    memcpy(r + 5, &n, 4);
    memcpy(r + 9, s, n);
    memcpy(r + 9 + n, &need, 4);
    undo_len += need;
}

static bool insert_raw(uint32_t pos, const char *s, uint32_t n, bool rec) {
    if (n > ge - gs) {
        snprintf(msg, sizeof msg, "File too large for the editor buffer");
        msg_at = AT_ERR;
        return false;
    }
    if (rec) undo_push(1, pos, s, n);
    move_gap(pos);
    memcpy(buf + gs, s, n);
    gs += n;
    modified = true;
    return true;
}

static void delete_raw(uint32_t pos, uint32_t n, bool rec) {
    if (pos + n > tlen()) n = tlen() - pos;
    if (!n) return;
    if (rec) {
        char tmp[256];
        if (n <= sizeof tmp) {
            for (uint32_t i = 0; i < n; i++) tmp[i] = at_(pos + i);
            undo_push(2, pos, tmp, n);
        } else {
            /* large deletions: record in chunks so they can be undone */
            for (uint32_t done = 0; done < n; ) {
                uint32_t k = n - done < sizeof tmp ? n - done : sizeof tmp;
                for (uint32_t i = 0; i < k; i++) tmp[i] = at_(pos + done + i);
                undo_push(2, pos, tmp, k);   /* undone in reverse order: positions stay valid */
                done += k;
            }
            /* chunks were recorded as if each deletion happened at pos in order */
        }
    }
    move_gap(pos);
    ge += n;
    modified = true;
}

static void do_undo(void) {
    if (!undo_len) { snprintf(msg, sizeof msg, "Nothing to undo"); msg_at = AT_STATUS; return; }
    uint32_t total;
    memcpy(&total, undo + undo_len - 4, 4);
    uint8_t *r = undo + undo_len - total;
    uint32_t pos, n;
    memcpy(&pos, r + 1, 4);
    memcpy(&n, r + 5, 4);
    if (r[0] == 1) { delete_raw(pos, n, false); cur = pos; }
    else { insert_raw(pos, (const char *)r + 9, n, false); cur = pos + n; }
    undo_len -= total;
    sel = -1;
}

/* ------------------------------------------------------------------ lines */

static uint32_t line_start(uint32_t p) { while (p > 0 && at_(p - 1) != '\n') p--; return p; }
static uint32_t line_end(uint32_t p) { uint32_t n = tlen(); while (p < n && at_(p) != '\n') p++; return p; }
static uint32_t next_line(uint32_t p) { uint32_t e = line_end(p); return e < tlen() ? e + 1 : e; }
static uint32_t prev_line(uint32_t p) { uint32_t s = line_start(p); return s ? line_start(s - 1) : 0; }
static int line_of(uint32_t p) { int l = 1; for (uint32_t i = 0; i < p; i++) if (at_(i) == '\n') l++; return l; }
static uint32_t offset_of_line(int line) {
    uint32_t p = 0, n = tlen();
    for (int l = 1; l < line && p < n; p++) if (at_(p) == '\n') l++;
    return p;
}
static int nlines(void) { return line_of(tlen()); }

/* ------------------------------------------------------------------ syntax colouring */

static const char *const kw_purple[] = {"if", "else", "for", "while", "do", "switch", "case", "default", "break",
    "continue", "return", "try", "catch", "finally", "throw", "throws", "yield", "assert", "void", "class",
    "interface", "enum", "record", "extends", "implements", "new", "import", "package", "this", "super",
    "instanceof", "permits", NULL};
static const char *const kw_mod[] = {"public", "private", "protected", "static", "final", "abstract",
    "synchronized", "native", "transient", "volatile", "strictfp", "sealed", NULL};
static const char *const kw_type[] = {"boolean", "byte", "char", "short", "int", "long", "float", "double",
    "var", NULL};
static const char *const kw_lit[] = {"true", "false", "null", NULL};
/* after these a name followed by '(' is a call, not a declaration */
static const char *const kw_stmt[] = {"return", "throw", "else", "case", "yield", "assert", "do", NULL};
static const char *const kw_decl[] = {"class", "interface", "enum", "record", NULL};

static bool in_list(const char *const *l, const char *w, int n) {
    for (; *l; l++) if ((int)strlen(*l) == n && !memcmp(*l, w, (size_t)n)) return true;
    return false;
}

enum { HS_NONE, HS_COMMENT, HS_TEXTBLOCK };

/* colour one line; returns state at end of line */
static int colour_line(uint32_t s, uint32_t e, int state, uint8_t *attrs) {
    uint32_t i = s;
    char w[24];
    while (i < e) {
        char c = at_(i);
        if (state == HS_COMMENT) {
            attrs[i - s] = AT_COMMENT;
            if (c == '*' && i + 1 < e && at_(i + 1) == '/') { attrs[i + 1 - s] = AT_COMMENT; i += 2; state = HS_NONE; continue; }
            i++;
            continue;
        }
        if (state == HS_TEXTBLOCK) {
            attrs[i - s] = AT_STR;
            if (c == '"' && i + 2 < e && at_(i + 1) == '"' && at_(i + 2) == '"') {
                attrs[i + 1 - s] = attrs[i + 2 - s] = AT_STR;
                i += 3;
                state = HS_NONE;
                continue;
            }
            if (c == '\\' && i + 1 < e) { attrs[i + 1 - s] = AT_STR; i += 2; continue; }
            i++;
            continue;
        }
        if (c == '/' && i + 1 < e && at_(i + 1) == '/') { while (i < e) attrs[i++ - s] = AT_COMMENT; break; }
        if (c == '/' && i + 1 < e && at_(i + 1) == '*') { attrs[i - s] = attrs[i + 1 - s] = AT_COMMENT; i += 2; state = HS_COMMENT; continue; }
        if (c == '"' && i + 2 < e && at_(i + 1) == '"' && at_(i + 2) == '"') {
            for (int k = 0; k < 3; k++) attrs[i + k - s] = AT_STR;
            i += 3;
            state = HS_TEXTBLOCK;
            continue;
        }
        if (c == '"' || c == '\'') {
            char q = c;
            attrs[i++ - s] = AT_STR;
            while (i < e) {
                char d = at_(i);
                attrs[i++ - s] = AT_STR;
                if (d == '\\' && i < e) { attrs[i++ - s] = AT_STR; continue; }
                if (d == q) break;
            }
            continue;
        }
        if ((c >= '0' && c <= '9') || (c == '.' && i + 1 < e && at_(i + 1) >= '0' && at_(i + 1) <= '9')) {
            while (i < e) {
                char d = at_(i);
                if ((d >= '0' && d <= '9') || (d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') || d == '.' || d == '_' ||
                    ((d == '+' || d == '-') && (at_(i - 1) == 'e' || at_(i - 1) == 'E')))
                    attrs[i++ - s] = AT_NUM;
                else break;
            }
            continue;
        }
        if (c == '@' || c == '_' || c == '$' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            uint32_t ws = i;
            if (c == '@') i++;
            while (i < e) {
                char d = at_(i);
                if (d == '_' || d == '$' || (d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') || (d >= '0' && d <= '9')) i++;
                else break;
            }
            int n = (int)(i - ws);
            for (int k = 0; k < n && k < (int)sizeof w; k++) w[k] = at_(ws + (uint32_t)k);
            bool fits = n < (int)sizeof w;
            uint8_t at;
            if (c == '@') at = AT_ANNOT;
            else if (fits && in_list(kw_purple, w, n)) at = AT_KW;
            else if (fits && in_list(kw_mod, w, n)) at = AT_MOD;
            else if (fits && in_list(kw_type, w, n)) at = AT_TYPE;
            else if (fits && in_list(kw_lit, w, n)) at = AT_NUM;
            else {
                /* look at the neighbours on this line */
                uint32_t j = i;
                while (j < e && at_(j) == ' ') j++;
                char nx = j < e ? at_(j) : 0;
                uint32_t k = ws;
                while (k > s && at_(k - 1) == ' ') k--;
                char pv = k > s ? at_(k - 1) : 0;
                char pw[24];
                int pn = 0;
                if (pv == '_' || pv == '$' || (pv >= 'a' && pv <= 'z') || (pv >= 'A' && pv <= 'Z') || (pv >= '0' && pv <= '9')) {
                    uint32_t q = k;
                    while (q > s) {
                        char d = at_(q - 1);
                        if (d == '_' || d == '$' || (d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') || (d >= '0' && d <= '9')) q--;
                        else break;
                    }
                    pn = (int)(k - q);
                    if (pn >= (int)sizeof pw) pn = 0;
                    for (int t = 0; t < pn; t++) pw[t] = at_(q + (uint32_t)t);
                }
                bool upper = c >= 'A' && c <= 'Z';
                if (pn && in_list(kw_decl, pw, pn)) at = AT_NAME;              /* class Foo */
                else if (nx == '(') {
                    if (pn == 3 && !memcmp(pw, "new", 3)) at = AT_CLASS;       /* new Scanner( */
                    else if (pv == '.') at = AT_METHOD;                         /* x.foo( */
                    else if ((pn && !in_list(kw_stmt, pw, pn)) || pv == ']' || pv == '>') at = AT_NAME;  /* int foo( */
                    else at = AT_METHOD;                                        /* foo( */
                } else if (pv == '.') at = upper ? AT_CLASS : AT_MEMBER;        /* java.util.Scanner, System.in */
                else if (upper && nx != '.') at = AT_CLASS;                     /* String x */
                else at = AT_NAME;                                              /* x, System. */
            }
            for (uint32_t k = ws; k < i; k++) attrs[k - s] = at;
            continue;
        }
        attrs[i++ - s] = strchr("=+-*/%<>!&|^~?:", c) ? AT_OP : AT_TEXT;
    }
    return state;
}

static int state_at(uint32_t p) {
    /* scan from the start of the file for multi-line comments / text blocks */
    int state = HS_NONE;
    uint32_t i = 0;
    while (i < p) {
        char c = at_(i);
        if (state == HS_COMMENT) { if (c == '*' && i + 1 < p && at_(i + 1) == '/') { state = HS_NONE; i += 2; continue; } i++; continue; }
        if (state == HS_TEXTBLOCK) {
            if (c == '\\') { i += 2; continue; }
            if (c == '"' && i + 2 < p && at_(i + 1) == '"' && at_(i + 2) == '"') { state = HS_NONE; i += 3; continue; }
            i++;
            continue;
        }
        if (c == '/' && i + 1 < p && at_(i + 1) == '/') { while (i < p && at_(i) != '\n') i++; continue; }
        if (c == '/' && i + 1 < p && at_(i + 1) == '*') { state = HS_COMMENT; i += 2; continue; }
        if (c == '"' && i + 2 < p && at_(i + 1) == '"' && at_(i + 2) == '"') { state = HS_TEXTBLOCK; i += 3; continue; }
        if (c == '"' || c == '\'') {
            char q = c;
            i++;
            while (i < p && at_(i) != '\n') { char d = at_(i++); if (d == '\\') { i++; continue; } if (d == q) break; }
            continue;
        }
        i++;
    }
    return state;
}

/* ------------------------------------------------------------------ drawing */

/* a centred hint row: items separated by " | " */
static void hint_row(int r, const char *const *items, int n) {
    fill_row(r, AT_BAR);
    int w = 0;
    for (int i = 0; i < n; i++) w += (int)strlen(items[i]) + (i ? 3 : 0);
    int c = w < COLS ? (COLS - w) / 2 : 0;
    for (int i = 0; i < n; i++) {
        if (i) { puts_at(r, c, " | ", AT_BARSEP); c += 3; }
        puts_at(r, c, items[i], AT_BAR);
        c += (int)strlen(items[i]);
    }
}

/* the F-key row (the rest are listed in help, F9) */
static void legend(int r) {
    static const char *const keys[] = {"F1 Open", "F2 Save", "F3 New", "F9 Help", "F5 Run"};
    hint_row(r, keys, 5);
}

static const char *base_name(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }

static void draw(void) {
    legend(ROWS - 2);
    /* keep the cursor visible */
    uint32_t cls = line_start(cur);
    if (cls < top) top = cls;
    else {
        int n = 0;
        for (uint32_t p = top; p < cls; p = next_line(p)) {
            if (++n >= TROWS) {
                top = next_line(top);
                n--;
            }
        }
    }
    int ccol = (int)(cur - cls);
    if (ccol < hscroll) hscroll = ccol;
    if (ccol >= hscroll + TCOLS) hscroll = ccol - TCOLS + 1;
    int line = line_of(top);
    int state = state_at(top);
    uint32_t p = top;
    uint32_t s0 = sel >= 0 ? (uint32_t)(sel < cur ? sel : cur) : 0, s1 = sel >= 0 ? (uint32_t)(sel < cur ? cur : sel) : 0;
    static uint8_t *attrs;
    if (!attrs) attrs = line_attrs;
    for (int r = 0; r < TROWS; r++) {
        int row = r;
        fill_row(row, AT_TEXT);
        if (p > tlen() || (r > 0 && p == tlen() && (tlen() == 0 || at_(tlen() - 1) != '\n'))) {
            put(row, 0, '~', AT_GUTTER);
            continue;
        }
        uint32_t e = line_end(p);
        char num[8];
        snprintf(num, sizeof num, "%3d", line % 1000);
        puts_at(row, 0, num, p == cls ? AT_GUTTER_CUR : AT_GUTTER);
        uint32_t len = e - p;
        uint32_t clen = len < 1024 ? len : 1024;
        state = colour_line(p, p + clen, state, attrs);
        if (len > clen) { /* very long line: colour the rest plainly */ }
        for (int c = 0; c < TCOLS; c++) {
            uint32_t idx = (uint32_t)(hscroll + c);
            if (idx >= len) break;
            uint8_t at = idx < clen ? attrs[idx] : AT_TEXT;
            uint32_t off = p + idx;
            if (sel >= 0 && off >= s0 && off < s1) at = (uint8_t)((at & 15) | (C_SELBG << 4));
            char ch = at_(off);
            put(row, GUTTER + c, (uint8_t)ch < 32 ? ' ' : ch, at);
        }
        if (hscroll > 0) put(row, GUTTER - 1, '<', AT_GUTTER);
        if ((int)len > hscroll + TCOLS) put(row, COLS - 1, '>', AT_GUTTER);
        if (p == cls) { cur_row = row; cur_col = GUTTER + ccol - hscroll; }
        line++;
        p = e < tlen() ? e + 1 : tlen() + 1;
    }
    /* status */
    int st = ROWS - 1;
    if (msg[0]) {
        fill_row(st, msg_at);
        int ml = (int)strlen(msg);
        if (ml > COLS) {
            /* long message: use the legend row above as well, breaking at a space */
            int cut = COLS;
            while (cut > COLS / 2 && msg[cut] != ' ') cut--;
            if (msg[cut] != ' ') cut = COLS;
            fill_row(st - 1, msg_at);
            char first[MAXCOLS + 1];
            memcpy(first, msg, (size_t)cut);
            first[cut] = 0;
            puts_at(st - 1, 0, first, msg_at);
            puts_at(st, 0, msg + cut + (msg[cut] == ' '), msg_at);
        } else puts_at(st, 0, msg, msg_at);
    } else {
        fill_row(st, AT_STATUS);
        char b[96];
        snprintf(b, sizeof b, "%s%s", path[0] ? base_name(path) : "(untitled)", modified ? "*" : "");
        puts_at(st, 0, b, AT_STATUS);
        snprintf(b, sizeof b, "Ln %d Col %d", line_of(cur), ccol + 1);
        puts_at(st, COLS - (int)strlen(b) - 1, b, AT_STATUS);
    }
    present();
}

static void set_msg(uint8_t at, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_at = at;
}

/* one-line prompt on the status row; returns false if cancelled */
static bool prompt(const char *label, char *out, size_t max) {
    size_t n = strlen(out);
    for (;;) {
        int st = ROWS - 1;
        fill_row(st, AT_STATUS);
        puts_at(st, 0, label, AT_STATUS);
        int lc = (int)strlen(label);
        int avail = COLS - lc - 1;
        int startc = (int)n > avail ? (int)n - avail : 0;
        puts_at(st, lc, out + startc, A(C_WHITE, C_BG));
        for (int c = lc + (int)n - startc; c < COLS; c++) put(st, c, ' ', A(C_WHITE, C_BG));
        cur_row = st;
        cur_col = lc + (int)n - startc;
        present();
        int ev = get_key();
        int k = ev & 0xff;
        if (k == PK_ENTER) return true;
        if (k == PK_ESC) return false;
        if (k == PK_BACKSPACE) { if (n) out[--n] = 0; continue; }
        if (!(ev & KEV_CTRL) && k >= 32 && k < 127 && n + 1 < max) { out[n++] = (char)k; out[n] = 0; }
    }
}

/* yes / no / cancel question; returns 'y', 'n' or 0 */
static int ask(const char *q) {
    int st = ROWS - 1;
    fill_row(st, AT_ERR);
    puts_at(st, 0, q, AT_ERR);
    cur_row = st;
    cur_col = (int)strlen(q) < COLS ? (int)strlen(q) : COLS - 1;
    present();
    for (;;) {
        int k = get_key() & 0xff;
        if (k == 'y' || k == 'Y') return 'y';
        if (k == 'n' || k == 'N') return 'n';
        if (k == PK_ESC) return 0;
    }
}

/* ------------------------------------------------------------------ files */

/* the last file (and cursor) is kept in /java/.ide_last for the next boot */
#define LAST_FILE "/java/.ide_last"
static void remember_file(void) {
    if (!path[0]) return;
    char b[300];
    int n = snprintf(b, sizeof b, "%s\n%u\n", path, (unsigned)cur);
    int h = plat_fs_open(LAST_FILE, PF_WRITE | PF_CREATE | PF_TRUNC);
    if (h < 0) return;
    plat_fs_write(h, b, (uint32_t)n);
    plat_fs_close(h);
}

static bool recall_file(char *p, size_t n, uint32_t *at) {
    char b[300];
    int h = plat_fs_open(LAST_FILE, PF_READ);
    if (h < 0) return false;
    int32_t r = plat_fs_read(h, b, sizeof b - 1);
    plat_fs_close(h);
    if (r <= 0) return false;
    b[r] = 0;
    char *nl = strchr(b, '\n');
    if (!nl || nl == b) return false;
    *nl = 0;
    snprintf(p, n, "%s", b);
    *at = (uint32_t)strtoul(nl + 1, NULL, 10);
    return true;
}

static bool load_file(const char *p) {
    int h = plat_fs_open(p, PF_READ);
    if (h < 0) { set_msg(AT_ERR, "Cannot open %s", base_name(p)); return false; }
    int64_t sz = plat_fs_size(h);
    if (sz < 0 || (uint64_t)sz + 1024 > cap) { plat_fs_close(h); set_msg(AT_ERR, "File too large (%ld bytes)", (long)sz); return false; }
    /* read into the end of the buffer, then copy converting CRLF and tabs */
    gs = 0;
    ge = cap;
    char tmp[256];
    int32_t r;
    uint32_t col = 0;
    while ((r = plat_fs_read(h, tmp, sizeof tmp)) > 0) {
        for (int i = 0; i < r; i++) {
            char c = tmp[i];
            if (c == '\r') continue;
            if (c == '\t') {
                do { if (gs < ge) buf[gs++] = ' '; col++; } while (col % 4);
                continue;
            }
            if (gs >= ge) break;
            buf[gs++] = c;
            col = c == '\n' ? 0 : col + 1;
        }
    }
    plat_fs_close(h);
    snprintf(path, sizeof path, "%s", p);
    cur = 0;
    top = 0;
    hscroll = 0;
    sel = -1;
    undo_len = 0;
    modified = false;
    move_gap(0);
    remember_file();
    return true;
}

static bool save_file(void) {
    if (!path[0]) return false;
    int h = plat_fs_open(path, PF_WRITE | PF_CREATE | PF_TRUNC);
    if (h < 0) { set_msg(AT_ERR, "Cannot write %s", base_name(path)); return false; }
    bool ok = plat_fs_write(h, buf, gs) == (int32_t)gs && plat_fs_write(h, buf + ge, cap - ge) == (int32_t)(cap - ge);
    plat_fs_close(h);
    if (!ok) { set_msg(AT_ERR, "Write error (card full?)"); return false; }
    modified = false;
    set_msg(AT_OK, "Saved %s (%u bytes)", base_name(path), (unsigned)tlen());
    remember_file();
    return true;
}

static void dir_of(const char *p, char *out, size_t n) {
    snprintf(out, n, "%s", p);
    char *s = strrchr(out, '/');
    if (s && s != out) *s = 0; else snprintf(out, n, "/");
}

static bool save_as(void) {
    char name[128];
    char dir[256];
    if (path[0]) dir_of(path, dir, sizeof dir); else snprintf(dir, sizeof dir, "/java");
    snprintf(name, sizeof name, "%s/%s", strcmp(dir, "/") ? dir : "", path[0] ? base_name(path) : "Main.java");
    if (!prompt("Save as: ", name, sizeof name)) return false;
    if (name[0] != '/') { char t[256]; snprintf(t, sizeof t, "/%s", name); snprintf(name, sizeof name, "%s", t); }
    snprintf(path, sizeof path, "%s", name);
    return save_file();
}

static bool save_or_ask(void) { return path[0] ? save_file() : save_as(); }

/* unsaved changes: save / discard / cancel; returns false on cancel */
static bool confirm_discard(void) {
    if (!modified) return true;
    int a = ask("Save changes? (Y/N, Esc=cancel)");
    if (a == 'y') return save_or_ask();
    return a == 'n';
}

static void new_template(const char *cls) {
    char t[512];
    int n = snprintf(t, sizeof t,
                     "public class %s {\n    public static void main(String[] args) {\n        \n    }\n}\n", cls);
    gs = 0; ge = cap;
    insert_raw(0, t, (uint32_t)n, false);
    cur = (uint32_t)(strstr(t, "        \n") - t) + 8;
    top = 0; hscroll = 0; sel = -1; undo_len = 0;
    modified = true;
}

static bool java_ident(const char *n) {
    if (!*n || (*n >= '0' && *n <= '9')) return false;
    for (; *n; n++)
        if (!(*n == '_' || *n == '$' || (*n >= 'a' && *n <= 'z') || (*n >= 'A' && *n <= 'Z') || (*n >= '0' && *n <= '9')))
            return false;
    return true;
}

/* create every missing folder of an absolute path ("/java/games") */
static bool make_dirs(const char *d) {
    char t[256];
    snprintf(t, sizeof t, "%s", d);
    for (char *p = t + 1;; p++) {
        if (*p == '/' || !*p) {
            char c = *p;
            *p = 0;
            PlatDirEntry st;
            if (plat_fs_stat(t, &st) != 0 && plat_fs_mkdir(t) != 0) return false;
            if (plat_fs_stat(t, &st) != 0 || !st.is_dir) return false;
            if (!c) return true;
            *p = c;
        }
    }
}

/* "Name", "sub/Name" or "/abs/dir/Name" (".java" optional) relative to dir:
 * creates the folders and a class from the template, or opens it if it exists */
static void new_class_at(const char *dir, const char *spec) {
    char full[256];
    if (spec[0] == '/') snprintf(full, sizeof full, "%s", spec);
    else snprintf(full, sizeof full, "%s/%s", strcmp(dir, "/") ? dir : "", spec);
    size_t l = strlen(full);
    if (l > 5 && !strcmp(full + l - 5, ".java")) full[l - 5] = 0;
    char *sl = strrchr(full, '/');
    const char *name = sl + 1;
    if (!java_ident(name)) { set_msg(AT_ERR, "Not a valid class name: %s", name); return; }
    char d[256];
    snprintf(d, sizeof d, "%.*s", (int)(sl - full), full);
    if (!d[0]) snprintf(d, sizeof d, "/");
    if (strcmp(d, "/") && !make_dirs(d)) { set_msg(AT_ERR, "Cannot create folder %s", d); return; }
    char np[256];
    snprintf(np, sizeof np, "%s.java", full);
    PlatDirEntry st;
    if (plat_fs_stat(np, &st) == 0) { load_file(np); set_msg(AT_STATUS, "Opened existing %s.java", name); return; }
    snprintf(path, sizeof path, "%s", np);
    new_template(name);
    if (save_file()) set_msg(AT_OK, "Created %s", np);
}

/* ------------------------------------------------------------------ file picker */

typedef struct { char name[64]; bool dir; } PEnt;

static int pent_cmp(const void *a, const void *b) {
    const PEnt *x = a, *y = b;
    if (x->dir != y->dir) return x->dir ? -1 : 1;
    return strcasecmp(x->name, y->name);
}

/* pick a .java file: returns 1 and fills out; 2 if a new class was created
 * (already loaded); 0 on cancel. F2 makes a folder, F3 a class. */
static int pick_file(char *out, size_t n) {
    char dir[256];
    if (path[0]) dir_of(path, dir, sizeof dir);
    else {
        PlatDirEntry st;
        snprintf(dir, sizeof dir, plat_fs_stat("/java", &st) == 0 && st.is_dir ? "/java" : "/");
    }
    /* the listing lives in the compiler work area (idle while picking) */
    PEnt *ents = (PEnt *)work;
    int maxe = (int)(work_size / sizeof(PEnt));
    if (maxe > 400) maxe = 400;
    int sel_i = 0, scroll = 0;
    for (;;) {
        int ne = 0;
        if (strcmp(dir, "/")) { snprintf(ents[ne].name, sizeof ents[ne].name, ".."); ents[ne].dir = true; ne++; }
        int d = plat_fs_opendir(dir);
        PlatDirEntry e;
        while (d >= 0 && ne < maxe && plat_fs_readdir(d, &e) == 1) {
            size_t l = strlen(e.name);
            if (e.name[0] == '.') continue;
            if (!e.is_dir && (l < 6 || strcasecmp(e.name + l - 5, ".java"))) continue;
            snprintf(ents[ne].name, sizeof ents[ne].name, "%s", e.name);
            ents[ne].dir = e.is_dir;
            ne++;
        }
        if (d >= 0) plat_fs_closedir(d);
        int start = strcmp(dir, "/") ? 1 : 0;
        qsort(ents + start, (size_t)(ne - start), sizeof(PEnt), pent_cmp);
        for (;;) {
            if (sel_i >= ne) sel_i = ne ? ne - 1 : 0;
            int rows = ROWS - 3;
            if (sel_i < scroll) scroll = sel_i;
            if (sel_i >= scroll + rows) scroll = sel_i - rows + 1;
            for (int r = 0; r < rows; r++) {
                int i = scroll + r;
                fill_row(r, AT_TEXT);
                if (i >= ne) continue;
                uint8_t at = i == sel_i ? A(C_WHITE, C_SELBG) : (ents[i].dir ? A(C_BBLUE, C_BG) : AT_TEXT);
                if (i == sel_i) for (int c = 0; c < COLS; c++) put(r, c, ' ', at);
                char b[80];
                snprintf(b, sizeof b, " %s%s", ents[i].name, ents[i].dir ? "/" : "");
                puts_at(r, 0, b, at);
            }
            static const char *const h1[] = {"Enter: open", "Back: up", "Esc: cancel"};
            static const char *const h2[] = {"F2: new folder", "F3: new class"};
            hint_row(ROWS - 3, h1, 3);
            hint_row(ROWS - 2, h2, 2);
            fill_row(ROWS - 1, AT_STATUS);
            puts_at(ROWS - 1, 0, dir, AT_STATUS);
            if (ne <= (strcmp(dir, "/") ? 1 : 0)) puts_at(ROWS - 1, COLS - 15, "no .java files", AT_STATUS);
            cur_row = sel_i - scroll;
            cur_col = 0;
            present();
            int k = get_key() & 0xff;
            if (k == PK_ESC) return 0;
            if (k == F(2)) {
                char nm[64] = "";
                if (!prompt("New folder name: ", nm, sizeof nm) || !nm[0]) continue;
                if (strchr(nm, '/') || nm[0] == '.') continue;
                char nd[256];
                snprintf(nd, sizeof nd, "%s%s%s", dir, strcmp(dir, "/") ? "/" : "", nm);
                if (!make_dirs(nd)) { fill_row(ROWS - 1, AT_ERR); puts_at(ROWS - 1, 0, "Cannot create that folder", AT_ERR); present(); get_key(); continue; }
                snprintf(dir, sizeof dir, "%s", nd);      /* go into it */
                sel_i = scroll = 0;
                break;
            }
            if (k == F(3)) {
                char nm[64] = "";
                if (!prompt("New class name: ", nm, sizeof nm) || !nm[0]) continue;
                new_class_at(dir, nm);
                return 2;
            }
            if (k == PK_UP && sel_i > 0) sel_i--;
            else if (k == PK_DOWN && sel_i + 1 < ne) sel_i++;
            else if (k == PK_PAGE_UP) sel_i = sel_i > rows ? sel_i - rows : 0;
            else if (k == PK_PAGE_DOWN) sel_i += rows;
            else if ((k == PK_BACKSPACE || k == PK_LEFT) && strcmp(dir, "/")) {
                char *s = strrchr(dir, '/');
                if (s && s != dir) *s = 0; else snprintf(dir, sizeof dir, "/");
                sel_i = scroll = 0;
                break;
            } else if ((k == PK_ENTER || k == PK_RIGHT) && ne) {
                PEnt *pe = &ents[sel_i];
                if (pe->dir) {
                    if (!strcmp(pe->name, "..")) {
                        char *s = strrchr(dir, '/');
                        if (s && s != dir) *s = 0; else snprintf(dir, sizeof dir, "/");
                    } else {
                        size_t l = strlen(dir);
                        snprintf(dir + l, sizeof dir - l, "%s%s", strcmp(dir, "/") ? "/" : "", pe->name);
                    }
                    sel_i = scroll = 0;
                    break;
                }
                snprintf(out, n, "%s%s%s", dir, strcmp(dir, "/") ? "/" : "", pe->name);
                return 1;
            }
        }
    }
}

/* ------------------------------------------------------------------ compile & run */

static bool compile(char *main_out, size_t n) {
    if (!save_or_ask()) return false;
    char dir[256];
    dir_of(path, dir, sizeof dir);
    set_msg(AT_STATUS, "Compiling %s ...", dir);
    draw();
    jm_init(work, work_size);
    JcOptions o = {0};
    o.dir = dir;
    int rc = jc_compile(&o, base_name(path));
    bool big = false;
    if (rc && !strncmp(jc_err.msg, "out of memory", 13)) {
        /* too big for the spare RAM: borrow the editor's buffers too (the
         * file is saved) and reopen it afterwards; undo history is lost */
        uint32_t keep_cur = cur, keep_top = top;
        char keep_path[256];
        snprintf(keep_path, sizeof keep_path, "%s", path);
        set_msg(AT_STATUS, "Compiling %s (large build) ...", dir);
        draw();
        jm_init(big_work, big_size);
        memset(&o, 0, sizeof o);
        o.dir = dir;
        rc = jc_compile(&o, base_name(keep_path));
        big = true;
        invalidate();
        if (load_file(keep_path)) {
            cur = keep_cur <= tlen() ? keep_cur : tlen();
            top = keep_top <= tlen() ? line_start(keep_top) : 0;
        }
    }
    if (rc) {
        /* jump to the error (open the other file if needed) */
        if (jc_err.line > 0 && jc_err.file[0] && strcmp(jc_err.file, path)) {
            if (!modified && load_file(jc_err.file)) {}
        }
        if (jc_err.line > 0 && !strcmp(jc_err.file, path)) {
            uint32_t p = offset_of_line(jc_err.line);
            uint32_t e = line_end(p);
            uint32_t c = p + (uint32_t)(jc_err.col > 0 ? jc_err.col - 1 : 0);
            cur = c <= e ? c : e;
            sel = -1;
        }
        if (jc_err.line > 0) set_msg(AT_ERR, "%d: %s", jc_err.line, jc_err.msg);
        else set_msg(AT_ERR, "%s", jc_err.msg);
        return false;
    }
    if (main_out) snprintf(main_out, n, "%s", o.main_class);
    set_msg(AT_OK, "Build OK: %d class%s (%u KB used%s)", o.classes_written, o.classes_written == 1 ? "" : "es",
            (unsigned)(jm_peak() / 1024), big ? ", undo cleared" : "");
    return true;
}

static void run(void) {
    char mc[128];
    if (!compile(mc, sizeof mc)) return;
    if (!mc[0]) { set_msg(AT_ERR, "No main(String[] args) method in %s", base_name(path)); return; }
    char dir[256];
    dir_of(path, dir, sizeof dir);
    uint32_t keep_cur = cur, keep_top = top;
    char keep_path[256];
    snprintf(keep_path, sizeof keep_path, "%s", path);
    oputs("\033[0m\033[2J\033[H");
    oflush();
    hooks->run(dir, mc);
    /* the program used all memory: reload the file */
    invalidate();
    if (load_file(keep_path)) {
        cur = keep_cur <= tlen() ? keep_cur : tlen();
        top = keep_top <= tlen() ? line_start(keep_top) : 0;
    }
    msg[0] = 0;
}

/* ------------------------------------------------------------------ editing commands */

static void insert_text(const char *s, uint32_t n) {
    if (sel >= 0) {
        uint32_t a = (uint32_t)(sel < cur ? sel : cur), b = (uint32_t)(sel < cur ? cur : sel);
        delete_raw(a, b - a, true);
        cur = a;
        sel = -1;
    }
    if (n && insert_raw(cur, s, n, true)) cur += n;
}

static uint32_t indent_of(uint32_t ls) {
    uint32_t i = ls, n = tlen();
    while (i < n && at_(i) == ' ') i++;
    return i - ls;
}

static void newline(void) {
    uint32_t ls = line_start(cur);
    uint32_t ind = indent_of(ls);
    if (ind > cur - ls) ind = cur - ls;
    /* extra level after '{' */
    uint32_t p = cur;
    while (p > ls && at_(p - 1) == ' ') p--;
    bool open = p > ls && at_(p - 1) == '{';
    char t[128];
    uint32_t n = 0;
    t[n++] = '\n';
    for (uint32_t i = 0; i < ind && n < 120; i++) t[n++] = ' ';
    if (open) for (int i = 0; i < 4; i++) t[n++] = ' ';
    insert_text(t, n);
    /* "{|}" -> put the closing brace on its own line */
    if (open && cur < tlen() && at_(cur) == '}') {
        char u[128];
        uint32_t m = 0;
        u[m++] = '\n';
        for (uint32_t i = 0; i < ind && m < 120; i++) u[m++] = ' ';
        insert_raw(cur, u, m, true);
    }
}

static void type_char(char c) {
    if (c == '}') {
        /* dedent a closing brace typed on a blank line */
        uint32_t ls = line_start(cur);
        bool blank = true;
        for (uint32_t i = ls; i < cur; i++) if (at_(i) != ' ') blank = false;
        if (blank && cur - ls >= 4 && sel < 0) { delete_raw(cur - 4, 4, true); cur -= 4; }
    }
    insert_text(&c, 1);
}

static void copy_sel(bool cut) {
    uint32_t a, b;
    if (sel >= 0) { a = (uint32_t)(sel < cur ? sel : cur); b = (uint32_t)(sel < cur ? cur : sel); }
    else { a = line_start(cur); b = next_line(cur); }   /* no selection: whole line */
    uint32_t n = b - a;
    if (n > clip_cap) { set_msg(AT_ERR, "Selection too large to copy"); return; }
    for (uint32_t i = 0; i < n; i++) clip[i] = at_(a + i);
    clip_len = n;
    if (cut) { delete_raw(a, n, true); cur = a; }
    sel = -1;
    set_msg(AT_STATUS, "%s %u characters", cut ? "Cut" : "Copied", (unsigned)n);
}

static char find_text[64];

static bool find_next(bool from_next) {
    uint32_t n = tlen(), fl = (uint32_t)strlen(find_text);
    if (!fl) return false;
    uint32_t start = cur + (from_next ? 1 : 0);
    for (uint32_t k = 0; k < n; k++) {
        uint32_t p = (start + k) % (n ? n : 1);
        if (p + fl > n) continue;
        uint32_t j = 0;
        while (j < fl) {
            char a = at_(p + j), b = find_text[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) break;
            j++;
        }
        if (j == fl) { sel = p; cur = p + fl; return true; }
    }
    set_msg(AT_ERR, "Not found: %s", find_text);
    return false;
}

static void help(void) {
    static const char *const lines[] = {
        "PicoJVM IDE - keys",
        "",
        "F1 Open .java file      F6 (Shift+F1) Go to line",
        "F2 Save                 F7 (Shift+F2) Build only",
        "F3 New file             F8 (Shift+F3) Undo",
        "F4 Find (again: F4)     F9 (Shift+F4) This help",
        "F5 Save, build & run    F10 (Shift+F5) App launcher",
        "In the F1 file list: F2 new folder, F3 new class",
        "",
        "Arrows move, Ctrl+arrows select",
        "Home/End: line start/end, PgUp/PgDn: page",
        "Ctrl+C copy  Ctrl+X cut  Ctrl+V paste",
        "  (without a selection: the whole line)",
        "Ctrl+Z undo  Ctrl+S save  Ctrl+F find",
        "Ctrl+G go to line  Ctrl+A select all",
        "Tab inserts 4 spaces",
        "",
        "Build compiles every .java file in the",
        "file's folder, so classes in other files",
        "of the same folder can be used directly.",
        "Compiled .class files are written next to",
        "the sources and also run from the launcher.",
        "",
        "Press any key",
    };
    for (int r = 0; r < ROWS; r++) fill_row(r, AT_TEXT);
    for (int i = 0; i < (int)(sizeof lines / sizeof *lines) && i < ROWS; i++)
        puts_at(i, 0, lines[i], i == 0 ? AT_CLASS : AT_TEXT);
    cur_row = ROWS - 1;
    cur_col = 0;
    present();
    get_key();
}

static void move_vert(int dlines) {
    uint32_t ls = line_start(cur);
    if (want_col < 0) want_col = (int)(cur - ls);
    uint32_t p = ls;
    if (dlines < 0) for (int i = 0; i < -dlines; i++) p = prev_line(p);
    else for (int i = 0; i < dlines; i++) { uint32_t nx = next_line(p); if (nx == line_end(p)) break; p = nx; }
    uint32_t e = line_end(p);
    cur = p + (uint32_t)want_col <= e ? p + (uint32_t)want_col : e;
}

/* ------------------------------------------------------------------ main loop */

static bool setup_memory(void) {
    void *h, *m;
    size_t hs, ms;
    plat_memory_regions(&h, &hs, &m, &ms);
    if (!h || hs < 96 * 1024) return false;
    uint8_t *b = h;
    /* text buffer: 64KB normally, more if there is room, less on an RP2040 */
    cap = hs >= 1024 * 1024 ? 256 * 1024 : hs >= 200 * 1024 ? 64 * 1024 : 24 * 1024;
    clip = (char *)b;                   /* first: survives a big compile */
    clip_cap = 4 * 1024;
    buf = clip + clip_cap;
    undo = (uint8_t *)buf + cap;
    undo_cap = hs >= 200 * 1024 ? 6 * 1024 : 2 * 1024;
    uint8_t *p = undo + undo_cap;
    scr = (Cell (*)[MAXCOLS])p;
    p += sizeof(Cell) * MAXCOLS * MAXROWS;
    shown = (Cell (*)[MAXCOLS])p;
    p += sizeof(Cell) * MAXCOLS * MAXROWS;
    line_attrs = p;
    p += 1024;
    work = (uint8_t *)(((uintptr_t)p + 7) & ~(uintptr_t)7);
    work_size = hs - (size_t)(work - b);
    big_work = (uint8_t *)buf;
    big_size = hs - clip_cap;
    return true;
}

/* boot: reopen the last file; without one, show the file list */
static bool open_initial(void) {
    if (path[0] && load_file(path)) return true;
    PlatDirEntry st;
    if (plat_fs_stat("/java", &st) != 0) plat_fs_mkdir("/java");
    char lp[256];
    uint32_t at = 0;
    if (recall_file(lp, sizeof lp, &at) && plat_fs_stat(lp, &st) == 0 && load_file(lp)) {
        cur = at <= tlen() ? at : 0;
        return true;
    }
    path[0] = 0;
    char np[256];
    invalidate();
    if (pick_file(np, sizeof np) == 1) return load_file(np);
    return path[0] != 0;            /* F3 in the list created a class */
}

void ide_main(const IdeHooks *h) {
    hooks = h;
    COLS = plat_term_cols() < MAXCOLS ? plat_term_cols() : MAXCOLS;
    ROWS = plat_term_rows() < MAXROWS ? plat_term_rows() : MAXROWS;
    TROWS = ROWS - 2;
    TCOLS = COLS - GUTTER;
    if (!setup_memory()) {
        oputs("Not enough memory for the editor.\n");
        oflush();
        return;
    }
    uint32_t keep_cur = cur, keep_top = top;
    bool had = path[0] != 0;
    if (!plat_fs_mounted()) {
        oputs("\033[2J\033[HNo SD card.\n");
        oflush();
    }
    gs = 0; ge = cap; cur = top = 0;
    open_initial();
    if (had) { cur = keep_cur <= tlen() ? keep_cur : 0; top = keep_top <= tlen() ? line_start(keep_top) : 0; }
    invalidate();
    msg[0] = 0;
    if (!had && !path[0]) set_msg(AT_STATUS, "F1 = open a file   F3 = new class   F9 = help");
    else if (!had) set_msg(AT_STATUS, "F9 = help   Shift+F5 = app launcher");
    for (;;) {
        draw();
        int ev = get_key();
        int k = ev & 0xff;
        bool shift = (ev & KEV_SHIFT) != 0;
        bool ctrl = (ev & KEV_CTRL) != 0;
        /* the PicoCalc keyboard swallows Shift+Left/Right, so Ctrl+arrows select */
        if (ctrl && (k == PK_UP || k == PK_DOWN || k == PK_LEFT || k == PK_RIGHT)) { ctrl = false; shift = true; }
        msg[0] = 0;
        if (k != PK_UP && k != PK_DOWN && k != PK_PAGE_UP && k != PK_PAGE_DOWN) want_col = -1;
        bool movement = k == PK_UP || k == PK_DOWN || k == PK_LEFT || k == PK_RIGHT || k == PK_HOME ||
                        k == PK_END || k == PK_PAGE_UP || k == PK_PAGE_DOWN;
        if (movement) {
            if (shift && sel < 0) sel = cur;
            if (!shift) sel = -1;
        }
        if (ctrl) {
            switch (k) {
            case 's': save_or_ask(); break;
            case 'z': do_undo(); break;
            case 'c': copy_sel(false); break;
            case 'x': copy_sel(true); break;
            case 'v': if (clip_len) insert_text(clip, clip_len); break;
            case 'a': sel = 0; cur = tlen(); break;
            case 'f': goto find;
            case 'g': goto go_line;
            case 'r': goto run_it;
            }
            continue;
        }
        switch (k) {
        case PK_LEFT: if (cur) cur--; break;
        case PK_RIGHT: if (cur < tlen()) cur++; break;
        case PK_UP: move_vert(-1); break;
        case PK_DOWN: move_vert(1); break;
        case PK_PAGE_UP: move_vert(-TROWS); for (int i = 0; i < TROWS; i++) top = prev_line(top); break;
        case PK_PAGE_DOWN: move_vert(TROWS); break;
        case PK_HOME: {
            uint32_t ls = line_start(cur), ind = ls + indent_of(ls);
            cur = cur == ind ? ls : ind;   /* first non-blank, then column 1 */
            break;
        }
        case PK_END: cur = line_end(cur); break;
        case PK_ENTER: newline(); break;
        case PK_TAB: {
            uint32_t col = cur - line_start(cur);
            uint32_t n = 4 - col % 4;
            insert_text("    ", n);
            break;
        }
        case PK_BACKSPACE:
            if (sel >= 0) { insert_text("", 0); break; }
            if (cur) {
                /* delete a whole indent step inside leading spaces */
                uint32_t ls = line_start(cur);
                bool lead = true;
                for (uint32_t i = ls; i < cur; i++) if (at_(i) != ' ') lead = false;
                uint32_t n = 1;
                if (lead && cur - ls >= 4 && (cur - ls) % 4 == 0) n = 4;
                delete_raw(cur - n, n, true);
                cur -= n;
            }
            break;
        case PK_DEL:
            if (sel >= 0) insert_text("", 0);
            else delete_raw(cur, 1, true);
            break;
        case PK_ESC: sel = -1; break;
        case F(1): {
            if (!confirm_discard()) break;
            char np[256];
            if (pick_file(np, sizeof np) == 1) load_file(np);
            invalidate();
            break;
        }
        case F(2): save_or_ask(); break;
        case F(3): {
            if (!confirm_discard()) break;
            char name[128] = "";
            if (!prompt("New class (Name or folder/Name): ", name, sizeof name) || !name[0]) break;
            char dir[256];
            if (path[0]) dir_of(path, dir, sizeof dir); else snprintf(dir, sizeof dir, "/java");
            new_class_at(dir, name);
            break;
        }
        case F(4):
        find:
            if (k == F(4) && find_text[0] && sel >= 0) { find_next(true); break; }
            if (prompt("Find: ", find_text, sizeof find_text)) find_next(false);
            break;
        case F(5):
        run_it:
            run();
            break;
        case F(6):
        go_line: {
            char num[12] = "";
            if (prompt("Go to line: ", num, sizeof num) && num[0]) {
                int l = atoi(num);
                if (l < 1) l = 1;
                cur = offset_of_line(l);
                sel = -1;
            }
            break;
        }
        case F(7): compile(NULL, 0); break;
        case F(8): do_undo(); break;
        case F(9): help(); invalidate(); break;
        case F(10):
            if (!confirm_discard()) break;
            oputs("\033[0m\033[2J\033[H");
            oflush();
            return;
        default:
            if (k >= 32 && k < 127) type_char((char)k);
            break;
        }
    }
    (void)nlines;
}
