/*
 * Text console on the LCD: 53x26 cells using the 6x12 font, with a subset
 * of VT100/ANSI escape sequences. The VM (core 1) writes into a cell buffer;
 * core 0 renders dirty rows at up to ~30 fps, so heavy output never waits
 * for the (slow) SPI display.
 */
#include "pico_hw.h"
#include "../platform.h"
#include "pico/stdlib.h"
#include "pico/sync.h"
#include <string.h>

#define FW 6
#define FH 12
#define COLS (320 / FW)
#define ROWS (320 / FH)
#define XOFF ((320 - COLS * FW) / 2)
#define YOFF ((320 - ROWS * FH) / 2)

typedef struct { uint16_t ch, fg, bg; } Cell;

static Cell cells[ROWS][COLS];      /* physical rows */
static volatile uint32_t dirty;     /* bit per physical row */
static int top;                     /* physical index of logical row 0 */
static int cx, cy;
static uint16_t cur_fg = 0xFFFF, cur_bg = 0x0000;
static bool bold, reverse;
static bool cursor_on = true;
static critical_section_t lock;
volatile bool term_gfx_mode;
static bool force_all;

/* escape parser */
static int esc_state;               /* 0 none, 1 ESC seen, 2 CSI */
static int esc_params[16], esc_np;
static bool esc_private;
/* utf-8 decoder */
static uint32_t u8_cp;
static int u8_need;

static const uint16_t ansi_colors[16] = {
    0x0000, 0xA800, 0x0540, 0xAD40, 0x0015, 0xA815, 0x0555, 0xAD55,
    0x52AA, 0xFAAA, 0x57EA, 0xFFEA, 0x52BF, 0xFABF, 0x57FF, 0xFFFF,
};

static inline int phys(int row) { return (top + row) % ROWS; }
static inline void mark(int row) { dirty |= 1u << phys(row); }

static void clear_row(int row) {
    Cell *r = cells[phys(row)];
    for (int i = 0; i < COLS; i++) { r[i].ch = ' '; r[i].fg = cur_fg; r[i].bg = cur_bg; }
    mark(row);
}

static void scroll_up(void) {
    top = (top + 1) % ROWS;
    clear_row(ROWS - 1);
    dirty = (1u << ROWS) - 1;
}

void term_init(void) {
    critical_section_init(&lock);
    for (int r = 0; r < ROWS; r++) clear_row(r);
    dirty = (1u << ROWS) - 1;
}

static void newline(void) {
    cx = 0;
    if (++cy >= ROWS) {
        cy = ROWS - 1;
        scroll_up();
    }
}

static void put_cell(uint32_t ch) {
    if (cx >= COLS) newline();
    Cell *c = &cells[phys(cy)][cx];
    uint16_t fg = cur_fg, bg = cur_bg;
    if (reverse) { uint16_t t = fg; fg = bg; bg = t; }
    c->ch = (uint16_t)(ch > 0xFF ? '?' : ch);
    c->fg = fg;
    c->bg = bg;
    mark(cy);
    cx++;
}

static void sgr(int p) {
    if (p == 0) { cur_fg = 0xFFFF; cur_bg = 0x0000; bold = reverse = false; }
    else if (p == 1) bold = true;
    else if (p == 22) bold = false;
    else if (p == 7) reverse = true;
    else if (p == 27) reverse = false;
    else if (p >= 30 && p <= 37) cur_fg = ansi_colors[p - 30 + (bold ? 8 : 0)];
    else if (p == 39) cur_fg = 0xFFFF;
    else if (p >= 40 && p <= 47) cur_bg = ansi_colors[p - 40];
    else if (p == 49) cur_bg = 0x0000;
    else if (p >= 90 && p <= 97) cur_fg = ansi_colors[p - 90 + 8];
    else if (p >= 100 && p <= 107) cur_bg = ansi_colors[p - 100 + 8];
}

static void csi(char f) {
    int p0 = esc_np > 0 ? esc_params[0] : 0;
    int p1 = esc_np > 1 ? esc_params[1] : 0;
    switch (f) {
    case 'A': cy -= p0 ? p0 : 1; if (cy < 0) cy = 0; break;
    case 'B': cy += p0 ? p0 : 1; if (cy >= ROWS) cy = ROWS - 1; break;
    case 'C': cx += p0 ? p0 : 1; if (cx >= COLS) cx = COLS - 1; break;
    case 'D': cx -= p0 ? p0 : 1; if (cx < 0) cx = 0; break;
    case 'G': cx = (p0 ? p0 : 1) - 1; break;
    case 'd': cy = (p0 ? p0 : 1) - 1; break;
    case 'H': case 'f':
        cy = (p0 ? p0 : 1) - 1;
        cx = (p1 ? p1 : 1) - 1;
        break;
    case 'J':
        if (p0 == 2 || p0 == 3) { for (int r = 0; r < ROWS; r++) clear_row(r); cx = cy = 0; }
        else if (p0 == 0) {
            for (int i = cx; i < COLS; i++) { cells[phys(cy)][i].ch = ' '; cells[phys(cy)][i].bg = cur_bg; }
            mark(cy);
            for (int r = cy + 1; r < ROWS; r++) clear_row(r);
        }
        break;
    case 'K': {
        int a = p0 == 0 ? cx : 0, b = p0 == 1 ? cx + 1 : COLS;
        for (int i = a; i < b && i < COLS; i++) { cells[phys(cy)][i].ch = ' '; cells[phys(cy)][i].bg = cur_bg; }
        mark(cy);
        break;
    }
    case 'm':
        if (esc_np == 0) sgr(0);
        for (int i = 0; i < esc_np; i++) {
            if ((esc_params[i] == 38 || esc_params[i] == 48) && i + 4 < esc_np && esc_params[i + 1] == 2) {
                /* 24-bit colour -> RGB565 */
                int r = esc_params[i + 2] & 255, g = esc_params[i + 3] & 255, b = esc_params[i + 4] & 255;
                uint16_t c = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
                if (esc_params[i] == 38) cur_fg = c; else cur_bg = c;
                i += 4;
            } else if ((esc_params[i] == 38 || esc_params[i] == 48) && i + 2 < esc_np && esc_params[i + 1] == 5) {
                int n = esc_params[i + 2] & 15;
                if (esc_params[i] == 38) cur_fg = ansi_colors[n]; else cur_bg = ansi_colors[n];
                i += 2;
            } else sgr(esc_params[i]);
        }
        break;
    case 'h': case 'l':
        if (esc_private && p0 == 25) cursor_on = (f == 'h');
        break;
    }
    if (cx >= COLS) cx = COLS - 1;
    if (cy >= ROWS) cy = ROWS - 1;
    if (cx < 0) cx = 0;
    if (cy < 0) cy = 0;
}

static void put_byte(uint8_t b) {
    if (esc_state == 1) {
        if (b == '[') { esc_state = 2; esc_np = 0; esc_private = false; memset(esc_params, 0, sizeof esc_params); return; }
        if (b == 'c') { for (int r = 0; r < ROWS; r++) clear_row(r); cx = cy = 0; }
        esc_state = 0;
        return;
    }
    if (esc_state == 2) {
        if (b == '?') { esc_private = true; return; }
        if (b >= '0' && b <= '9') {
            if (esc_np == 0) esc_np = 1;
            esc_params[esc_np - 1] = esc_params[esc_np - 1] * 10 + (b - '0');
            return;
        }
        if (b == ';') { if (esc_np == 0) esc_np = 1; if (esc_np < 16) esc_np++; return; }
        csi((char)b);
        esc_state = 0;
        return;
    }
    if (u8_need) {
        if ((b & 0xC0) == 0x80) {
            u8_cp = (u8_cp << 6) | (b & 0x3F);
            if (--u8_need == 0) put_cell(u8_cp);
            return;
        }
        u8_need = 0;
    }
    if (b >= 0x80) {
        if ((b & 0xE0) == 0xC0) { u8_cp = b & 0x1F; u8_need = 1; }
        else if ((b & 0xF0) == 0xE0) { u8_cp = b & 0x0F; u8_need = 2; }
        else if ((b & 0xF8) == 0xF0) { u8_cp = b & 0x07; u8_need = 3; }
        else put_cell('?');
        return;
    }
    switch (b) {
    case 27: esc_state = 1; return;
    case '\n': newline(); return;
    case '\r': cx = 0; return;
    case '\b': if (cx > 0) cx--; return;
    case '\t': do put_cell(' '); while (cx % 8 && cx < COLS); return;
    case '\f': for (int r = 0; r < ROWS; r++) clear_row(r); cx = cy = 0; return;
    case 7: return;
    }
    if (b >= 0x20) put_cell(b);
}

void term_write(const char *s, size_t n) {
    critical_section_enter_blocking(&lock);
    if (term_gfx_mode) term_gfx_mode = false;
    for (size_t i = 0; i < n; i++) put_byte((uint8_t)s[i]);
    critical_section_exit(&lock);
}

void term_set_gfx(bool on) { term_gfx_mode = on; }

/* ---- API used by natives ---- */
void plat_term_clear(void) {
    critical_section_enter_blocking(&lock);
    term_gfx_mode = false;
    for (int r = 0; r < ROWS; r++) clear_row(r);
    cx = cy = 0;
    force_all = true;
    critical_section_exit(&lock);
}
void plat_term_goto(int col, int row) {
    critical_section_enter_blocking(&lock);
    mark(cy);
    cx = col < 0 ? 0 : col >= COLS ? COLS - 1 : col;
    cy = row < 0 ? 0 : row >= ROWS ? ROWS - 1 : row;
    critical_section_exit(&lock);
}
void plat_term_colors(uint16_t fg, uint16_t bg) { cur_fg = fg; cur_bg = bg; }
int plat_term_cols(void) { return COLS; }
int plat_term_rows(void) { return ROWS; }
void plat_term_cursor(bool on) { cursor_on = on; mark(cy); }

/* ---- rendering (core 0) ---- */
static uint8_t rowbuf[320 * FH * 3];
static uint64_t last_render, last_blink;
static bool blink_on;
static int drawn_cx = -1, drawn_cy = -1;

static void render_row(int lrow, const Cell *row, int cur_col) {
    const Font *f = font_get(0);
    int bpr = (f->w + 7) / 8;
    /* background for margins */
    memset(rowbuf, 0, sizeof rowbuf);
    for (int c = 0; c < COLS; c++) {
        const Cell *cell = &row[c];
        uint16_t fg = cell->fg, bg = cell->bg;
        bool cursor = (c == cur_col);
        unsigned ch = cell->ch;
        if (ch < f->first || ch >= f->first + f->count) ch = '?';
        const uint8_t *g = f->bits + (size_t)(ch - f->first) * f->h * bpr;
        uint8_t fr = (uint8_t)((fg >> 8) & 0xF8), fgc = (uint8_t)((fg >> 3) & 0xFC), fb = (uint8_t)((fg << 3) & 0xF8);
        uint8_t br = (uint8_t)((bg >> 8) & 0xF8), bgc = (uint8_t)((bg >> 3) & 0xFC), bb = (uint8_t)((bg << 3) & 0xF8);
        for (int y = 0; y < FH; y++) {
            uint8_t bits = g[y * bpr];
            if (cursor && y >= FH - 2) bits = 0xFF;
            uint8_t *o = &rowbuf[(y * 320 + XOFF + c * FW) * 3];
            for (int x = 0; x < FW; x++) {
                bool on = bits & (0x80 >> x);
                o[0] = on ? fr : br;
                o[1] = on ? fgc : bgc;
                o[2] = on ? fb : bb;
                o += 3;
            }
        }
    }
    lcd_lock();
    lcd_write_rgb666_rows(0, YOFF + lrow * FH, 320, FH, rowbuf);
    lcd_unlock();
}

void term_render(bool force) {
    uint64_t now = time_us_64();
    if (!force && now - last_render < 33000) return;
    if (term_gfx_mode && !force) return;
    if (cx != drawn_cx || cy != drawn_cy) {
        /* the cursor moved: show it at once and restart the blink */
        critical_section_enter_blocking(&lock);
        if (drawn_cy >= 0 && drawn_cy < ROWS) dirty |= 1u << phys(drawn_cy);
        dirty |= 1u << phys(cy);
        critical_section_exit(&lock);
        last_blink = now;
        blink_on = true;
    } else if (now - last_blink > 500000) {
        last_blink = now;
        blink_on = !blink_on;
        if (drawn_cy >= 0) dirty |= 1u << phys(drawn_cy);
        dirty |= 1u << phys(cy);
    }
    if (force_all) {
        force_all = false;
        lcd_lock();
        lcd_fill_raw(0, 0, 320, 320, 0);
        lcd_unlock();
        dirty = (1u << ROWS) - 1;
    }
    if (!dirty) return;
    last_render = now;
    static Cell copy[COLS];
    for (int lr = 0; lr < ROWS; lr++) {
        critical_section_enter_blocking(&lock);
        int pr = phys(lr);
        bool d = (dirty >> pr) & 1;
        if (d) {
            dirty &= ~(1u << pr);
            memcpy(copy, cells[pr], sizeof copy);
        }
        int ccol = (cursor_on && blink_on && lr == cy && !term_gfx_mode) ? cx : -1;
        if (lr == cy) { drawn_cx = cx; drawn_cy = cy; }
        critical_section_exit(&lock);
        if (d && !term_gfx_mode) render_row(lr, copy, ccol);
    }
}
