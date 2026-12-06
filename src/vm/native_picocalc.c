/*
 * Natives for the PicoCalc device API: picocalc.Display, Keyboard,
 * Terminal, Sound, GPIO, Sys.
 */
#include "native.h"
#include "../platform/platform.h"
#include <stdlib.h>

/* ---------------- Display ---------------- */

NATIVE(Display_width) { UNUSED_NATIVE_ARGS; ret->i = plat_lcd_width(); return NAT_OK; }
NATIVE(Display_height) { UNUSED_NATIVE_ARGS; ret->i = plat_lcd_height(); return NAT_OK; }

static bool clip(int *x, int *y, int *w, int *h) {
    int W = plat_lcd_width(), H = plat_lcd_height();
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*x + *w > W) *w = W - *x;
    if (*y + *h > H) *h = H - *y;
    return *w > 0 && *h > 0;
}

NATIVE(Display_fillRect) {
    UNUSED_NATIVE_ARGS;
    int x = args[0].i, y = args[1].i, w = args[2].i, h = args[3].i;
    plat_gfx_begin();
    if (clip(&x, &y, &w, &h)) plat_lcd_fill(x, y, w, h, (uint16_t)args[4].i);
    return NAT_OK;
}

NATIVE(Display_drawPixel) {
    UNUSED_NATIVE_ARGS;
    int x = args[0].i, y = args[1].i;
    plat_gfx_begin();
    if (x >= 0 && y >= 0 && x < plat_lcd_width() && y < plat_lcd_height())
        plat_lcd_fill(x, y, 1, 1, (uint16_t)args[2].i);
    return NAT_OK;
}

NATIVE(Display_blit) {
    UNUSED_NATIVE_ARGS;
    int x = args[0].i, y = args[1].i, w = args[2].i, h = args[3].i;
    Object *a = args[4].ref;
    jint off = args[5].i, stride = args[6].i;
    if (!a) { throw_npe(t); return NAT_EXC; }
    if (w <= 0 || h <= 0) return NAT_OK;
    if (off < 0 || stride < w || (int64_t)off + (int64_t)stride * (h - 1) + w > ARR_LEN(a)) {
        throw_new(t, "java/lang/ArrayIndexOutOfBoundsException", "blit");
        return NAT_EXC;
    }
    plat_gfx_begin();
    const uint16_t *px = (const uint16_t *)ARRAY_DATA(a) + off;
    int x0 = x, y0 = y, w0 = w, h0 = h;
    if (!clip(&x, &y, &w, &h)) return NAT_OK;
    px += (y - y0) * stride + (x - x0);
    (void)w0; (void)h0;
    plat_lcd_blit565(x, y, w, h, px, stride);
    return NAT_OK;
}

NATIVE(Display_drawText) {
    UNUSED_NATIVE_ARGS;
    int x = args[0].i, y = args[1].i;
    Object *s = args[2].ref;
    uint16_t fg = (uint16_t)args[3].i;
    jint bg = args[4].i;
    const Font *f = font_get(args[5].i);
    if (!s) { throw_npe(t); return NAT_EXC; }
    plat_gfx_begin();
    jint n = str_length(s);
    const jchar *c = str_chars(s);
    int bpr = (f->w + 7) / 8;
    uint16_t *buf = malloc((size_t)f->w * f->h * 2);
    if (!buf) return NAT_OK;
    for (jint i = 0; i < n; i++, x += f->w) {
        jchar ch = c[i];
        if (ch < f->first || ch >= f->first + f->count) ch = '?';
        const uint8_t *g = f->bits + (size_t)(ch - f->first) * f->h * bpr;
        if (x >= plat_lcd_width()) break;
        if (x + f->w <= 0) continue;
        if (bg >= 0) {
            for (int r = 0; r < f->h; r++)
                for (int col = 0; col < f->w; col++)
                    buf[r * f->w + col] = (g[r * bpr + col / 8] & (0x80 >> (col % 8))) ? fg : (uint16_t)bg;
            int bx = x, by = y, bw = f->w, bh = f->h;
            if (clip(&bx, &by, &bw, &bh))
                plat_lcd_blit565(bx, by, bw, bh, buf + (by - y) * f->w + (bx - x), f->w);
        } else {
            for (int r = 0; r < f->h; r++) {
                int col = 0;
                while (col < f->w) {
                    if (g[r * bpr + col / 8] & (0x80 >> (col % 8))) {
                        int st = col;
                        while (col < f->w && (g[r * bpr + col / 8] & (0x80 >> (col % 8)))) col++;
                        int bx = x + st, by = y + r, bw = col - st, bh = 1;
                        if (clip(&bx, &by, &bw, &bh)) plat_lcd_fill(bx, by, bw, bh, fg);
                    } else col++;
                }
            }
        }
    }
    free(buf);
    return NAT_OK;
}

NATIVE(Display_fontWidth) { UNUSED_NATIVE_ARGS; ret->i = font_get(args[0].i)->w; return NAT_OK; }
NATIVE(Display_fontHeight) { UNUSED_NATIVE_ARGS; ret->i = font_get(args[0].i)->h; return NAT_OK; }
NATIVE(Display_backlight) { UNUSED_NATIVE_ARGS; plat_lcd_backlight(args[0].i); return NAT_OK; }

/* ---------------- Terminal ---------------- */

NATIVE(Term_clear) { UNUSED_NATIVE_ARGS; plat_term_clear(); return NAT_OK; }
NATIVE(Term_moveTo) { UNUSED_NATIVE_ARGS; plat_term_goto(args[0].i, args[1].i); return NAT_OK; }
NATIVE(Term_setColor) { UNUSED_NATIVE_ARGS; plat_term_colors((uint16_t)args[0].i, (uint16_t)args[1].i); return NAT_OK; }
NATIVE(Term_cols) { UNUSED_NATIVE_ARGS; ret->i = plat_term_cols(); return NAT_OK; }
NATIVE(Term_rows) { UNUSED_NATIVE_ARGS; ret->i = plat_term_rows(); return NAT_OK; }
NATIVE(Term_cursor) { UNUSED_NATIVE_ARGS; plat_term_cursor(args[0].i != 0); return NAT_OK; }

/* ---------------- Keyboard ---------------- */

NATIVE(Kbd_poll) { UNUSED_NATIVE_ARGS; ret->i = plat_key_event(); return NAT_OK; }
NATIVE(Kbd_available) { UNUSED_NATIVE_ARGS; ret->i = plat_key_available(); return NAT_OK; }
NATIVE(Kbd_isDown) { UNUSED_NATIVE_ARGS; ret->i = plat_key_down(args[0].i); return NAT_OK; }
NATIVE(Kbd_read) {
    UNUSED_NATIVE_ARGS;
    for (;;) {
        int ev = plat_key_event();
        if (ev < 0) {
            if (vm.exit_requested) { ret->i = -1; return NAT_OK; }
            t->state = TS_IOWAIT;
            t->wake_time = vm_time_us() + 20000;
            return NAT_BLOCK;
        }
        if (ev & KEV_RELEASE) continue;
        ret->i = ev;
        return NAT_OK;
    }
}

/* ---------------- Sound ---------------- */

NATIVE(Sound_tone) { UNUSED_NATIVE_ARGS; plat_tone(args[0].i, args[1].i, args[2].i); return NAT_OK; }
NATIVE(Sound_play8) {
    UNUSED_NATIVE_ARGS;
    Object *a = args[0].ref;
    if (!a) { throw_npe(t); return NAT_EXC; }
    plat_pcm_play((const uint8_t *)ARRAY_DATA(a), (size_t)ARR_LEN(a), args[1].i);
    return NAT_OK;
}

/* ---------------- PSRAM (PicoCalc mainboard chip, copied in and out) ---------------- */

NATIVE(PSRAM_size) { UNUSED_NATIVE_ARGS; ret->i = (jint)plat_xram_size(); return NAT_OK; }
NATIVE(PSRAM_info) { UNUSED_NATIVE_ARGS; ret->ref = str_new_c(t, plat_xram_info()); return ret->ref ? NAT_OK : NAT_EXC; }

NATIVE(PSRAM_copy) {
    UNUSED_NATIVE_ARGS;
    jint addr = args[0].i, off = args[2].i, len = args[3].i;
    Object *a = args[1].ref;
    bool write = args[4].i != 0;
    if (!a) { throw_npe(t); return NAT_EXC; }
    if (len <= 0) return NAT_OK;
    uint8_t *p = (uint8_t *)ARRAY_DATA(a) + off;   /* bounds checked by PSRAM.java */
    bool ok = write ? plat_xram_write((uint32_t)addr, p, (size_t)len) : plat_xram_read((uint32_t)addr, p, (size_t)len);
    if (!ok) { throw_new(t, "java/lang/IndexOutOfBoundsException", "PSRAM address"); return NAT_EXC; }
    return NAT_OK;
}

/* ---------------- GPIO ---------------- */

static bool pin_ok(Thread *t, int pin) {
    /* pins used by the PicoCalc / board are protected */
#ifdef PJVM_AUDIO_PIN_L
    static const int reserved[] = {6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, PJVM_AUDIO_PIN_L, PJVM_AUDIO_PIN_R,
                                   36, 37, 38, 39, 47};
#else
    static const int reserved[] = {6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 26, 27, 36, 37, 38, 39, 47};
#endif
    for (unsigned i = 0; i < sizeof reserved / sizeof reserved[0]; i++)
        if (reserved[i] == pin) { throw_new(t, "java/lang/IllegalArgumentException", "pin is reserved by the PicoCalc"); return false; }
    if (plat_xram_size() && (pin == 2 || pin == 3 || pin == 4 || pin == 5 || pin == 20 || pin == 21)) {
        throw_new(t, "java/lang/IllegalArgumentException", "pin is used by the PSRAM");
        return false;
    }
    if (pin < 0 || pin > 47) { throw_new(t, "java/lang/IllegalArgumentException", "bad pin"); return false; }
    return true;
}
NATIVE(GPIO_mode) { UNUSED_NATIVE_ARGS; if (!pin_ok(t, args[0].i)) return NAT_EXC; plat_gpio_mode(args[0].i, args[1].i); return NAT_OK; }
NATIVE(GPIO_write) { UNUSED_NATIVE_ARGS; if (!pin_ok(t, args[0].i)) return NAT_EXC; plat_gpio_write(args[0].i, args[1].i); return NAT_OK; }
NATIVE(GPIO_read) { UNUSED_NATIVE_ARGS; if (!pin_ok(t, args[0].i)) return NAT_EXC; ret->i = plat_gpio_read(args[0].i); return NAT_OK; }
NATIVE(GPIO_adc) { UNUSED_NATIVE_ARGS; ret->i = plat_adc_read(args[0].i); return NAT_OK; }

/* ---------------- Sys ---------------- */

NATIVE(Sys_battery) { UNUSED_NATIVE_ARGS; ret->i = plat_battery_percent(); return NAT_OK; }
NATIVE(Sys_psramSize) { UNUSED_NATIVE_ARGS; ret->i = (jint)plat_psram_size(); return NAT_OK; }
NATIVE(Sys_reboot) { UNUSED_NATIVE_ARGS; plat_reset(); return NAT_OK; }
NATIVE(Sys_kbdBacklight) { UNUSED_NATIVE_ARGS; plat_kbd_backlight(args[0].i); return NAT_OK; }
NATIVE(Sys_uptimeMillis) { UNUSED_NATIVE_ARGS; slot_set_long(ret, (jlong)(plat_time_us() / 1000)); return NAT_OK; }
NATIVE(Sys_gcCount) { UNUSED_NATIVE_ARGS; ret->i = (jint)vm.gc_count; return NAT_OK; }
NATIVE(Sys_platform) { UNUSED_NATIVE_ARGS; ret->ref = str_new_c(t, plat_name()); return ret->ref ? NAT_OK : NAT_EXC; }

const NativeEntry natives_picocalc[] = {
    {"picocalc/Display", "width", NULL, Display_width},
    {"picocalc/Display", "height", NULL, Display_height},
    {"picocalc/Display", "fillRect", NULL, Display_fillRect},
    {"picocalc/Display", "drawPixel", NULL, Display_drawPixel},
    {"picocalc/Display", "blit", "(IIII[SII)V", Display_blit},
    {"picocalc/Display", "drawText", "(IILjava/lang/String;III)V", Display_drawText},
    {"picocalc/Display", "fontWidth", NULL, Display_fontWidth},
    {"picocalc/Display", "fontHeight", NULL, Display_fontHeight},
    {"picocalc/Display", "backlight", NULL, Display_backlight},
    {"picocalc/Terminal", "clear", NULL, Term_clear},
    {"picocalc/Terminal", "moveTo", NULL, Term_moveTo},
    {"picocalc/Terminal", "setColor", NULL, Term_setColor},
    {"picocalc/Terminal", "cols", NULL, Term_cols},
    {"picocalc/Terminal", "rows", NULL, Term_rows},
    {"picocalc/Terminal", "cursor", NULL, Term_cursor},
    {"picocalc/Keyboard", "poll", NULL, Kbd_poll},
    {"picocalc/Keyboard", "available", NULL, Kbd_available},
    {"picocalc/Keyboard", "isDown", NULL, Kbd_isDown},
    {"picocalc/Keyboard", "read", NULL, Kbd_read},
    {"picocalc/Sound", "tone", "(III)V", Sound_tone},
    {"picocalc/Sound", "play8", NULL, Sound_play8},
    {"picocalc/PSRAM", "size", "()I", PSRAM_size},
    {"picocalc/PSRAM", "info", "()Ljava/lang/String;", PSRAM_info},
    {"picocalc/PSRAM", "copy", "(ILjava/lang/Object;IIZ)V", PSRAM_copy},
    {"picocalc/GPIO", "mode", NULL, GPIO_mode},
    {"picocalc/GPIO", "write", NULL, GPIO_write},
    {"picocalc/GPIO", "read", NULL, GPIO_read},
    {"picocalc/GPIO", "adc", NULL, GPIO_adc},
    {"picocalc/Sys", "battery", NULL, Sys_battery},
    {"picocalc/Sys", "psramSize", NULL, Sys_psramSize},
    {"picocalc/Sys", "reboot", NULL, Sys_reboot},
    {"picocalc/Sys", "kbdBacklight", NULL, Sys_kbdBacklight},
    {"picocalc/Sys", "uptimeMillis", NULL, Sys_uptimeMillis},
    {"picocalc/Sys", "gcCount", NULL, Sys_gcCount},
    {"picocalc/Sys", "platform", NULL, Sys_platform},
    {NULL, NULL, NULL, NULL}
};
