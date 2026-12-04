/*
 * Platform API implementation for the PicoCalc (RP2350B).
 */
#include "pico_hw.h"
#include "../platform.h"
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "hardware/gpio.h"
#include "hardware/adc.h"
#include "hardware/watchdog.h"
#include <stdio.h>

size_t g_psram_size;

uint64_t plat_time_us(void) { return time_us_64(); }
uint64_t plat_wallclock_ms(void) { return time_us_64() / 1000; }
void plat_idle(uint32_t us) { sleep_us(us); }

void plat_console_write(const char *s, size_t n) {
    term_write(s, n);
    /* straight to the stdio drivers (USB CDC), bypassing newlib's FILE buffering;
     * \n -> \r\n so serial terminals look right */
    if (stdio_usb_connected()) stdio_put_string(s, (int)n, false, true);
}
void plat_console_flush(void) { if (stdio_usb_connected()) stdio_flush(); }
void plat_debug_write(const char *s, size_t n) { if (stdio_usb_connected()) stdio_put_string(s, (int)n, false, true); }

int plat_key_event(void) { return kbd_get_event(); }
bool plat_key_down(int code) { return kbd_is_down(code); }
bool plat_key_available(void) { return kbd_has_event(); }
bool plat_break_pressed(void) { return kbd_take_break(); }

int plat_lcd_width(void) { return 320; }
int plat_lcd_height(void) { return 320; }
void plat_lcd_fill(int x, int y, int w, int h, uint16_t c) {
    lcd_lock();
    lcd_fill_raw(x, y, w, h, c);
    lcd_unlock();
}
void plat_lcd_blit565(int x, int y, int w, int h, const uint16_t *px, int stride) {
    lcd_lock();
    lcd_blit_raw(x, y, w, h, px, stride);
    lcd_unlock();
}
void plat_lcd_set_scroll(int y) { (void)y; }
int plat_lcd_mem_height(void) { return 320; }
void plat_gfx_begin(void) { term_set_gfx(true); }
void plat_lcd_backlight(int level) { kbd_set_backlight(0, level); }
void plat_kbd_backlight(int level) { kbd_set_backlight(1, level); }
int plat_battery_percent(void) { return kbd_battery(); }

void plat_gpio_mode(int pin, int mode) {
    gpio_init((uint)pin);
    gpio_set_dir((uint)pin, mode == 1);
    gpio_set_pulls((uint)pin, mode == 2, mode == 3);
}
void plat_gpio_write(int pin, int v) { gpio_put((uint)pin, v != 0); }
int plat_gpio_read(int pin) { return gpio_get((uint)pin); }
int plat_adc_read(int ch) {
    static bool inited;
#if PICO_RP2350
    if (ch < 0 || ch > 7) return -1;
    if (!inited) { adc_init(); inited = true; }
    adc_gpio_init(40 + (uint)ch);   /* RP2350B: ADC0..7 on GPIO40..47 */
#else
    if (ch < 0 || ch > 3) return -1;
    if (!inited) { adc_init(); inited = true; }
    adc_gpio_init(26 + (uint)ch);   /* RP2040: ADC0..3 on GPIO26..29 */
#endif
    adc_select_input((uint)ch);
    return adc_read();
}

size_t plat_psram_size(void) { return g_psram_size; }
#if PICO_RP2350
const char *plat_name(void) { return "PicoCalc (RP2350B)"; }
#else
const char *plat_name(void) { return "PicoCalc (RP2040)"; }
#endif
void plat_reset(void) {
    watchdog_reboot(0, 0, 0);
    for (;;) tight_loop_contents();
}

/* memory regions are chosen by the launcher (main_pico.c) */
void plat_memory_regions(void **heap, size_t *heap_size, void **meta, size_t *meta_size);
