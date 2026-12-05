/*
 * Platform abstraction: implemented by platform/host (Linux) and
 * platform/pico (PicoCalc / RP2350).
 */
#ifndef PJVM_PLATFORM_H
#define PJVM_PLATFORM_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* ---- time ---- */
uint64_t plat_time_us(void);
uint64_t plat_wallclock_ms(void);       /* ms since epoch if known, else since boot */
void     plat_idle(uint32_t max_us);    /* sleep up to max_us (may wake early) */

/* ---- console (text) ---- */
void plat_console_write(const char *s, size_t n);   /* UTF-8 */
void plat_console_flush(void);
/* serial-only debug output */
void plat_debug_write(const char *s, size_t n);

/* ---- keyboard ----
 * Key codes: ASCII for printable chars, plus the PICO_KEY_* codes below. */
#define PK_UP        0xB5
#define PK_DOWN      0xB6
#define PK_LEFT      0xB4
#define PK_RIGHT     0xB7
#define PK_ESC       0xB1
#define PK_BACKSPACE 0x08
#define PK_TAB       0x09
#define PK_ENTER     0x0A
#define PK_DEL       0xD4
#define PK_INSERT    0xD1
#define PK_HOME      0xD2
#define PK_END       0xD5
#define PK_PAGE_UP   0xD6
#define PK_PAGE_DOWN 0xD7
#define PK_BREAK     0xD0
#define PK_CAPS      0xC1
#define PK_F1        0x81
#define PK_F10       0x90
#define PK_ALT       0xA1
#define PK_SHIFT_L   0xA2
#define PK_SHIFT_R   0xA3
#define PK_SYM       0xA4
#define PK_CTRL      0xA5
#define PK_POWER     0x91

/* key event: low 8 bits key code; bit 8 set = release; bits 9.. modifiers */
#define KEV_RELEASE  0x100
#define KEV_CTRL     0x200
#define KEV_SHIFT    0x400
#define KEV_ALT      0x800
int  plat_key_event(void);        /* -1 if none */
bool plat_key_down(int code);     /* current state */
bool plat_key_available(void);
bool plat_break_pressed(void);    /* Ctrl+C / Break seen since last call */

/* ---- display (320x320 RGB565 colours) ---- */
int  plat_lcd_width(void);
int  plat_lcd_height(void);
void plat_lcd_fill(int x, int y, int w, int h, uint16_t c);
void plat_lcd_blit565(int x, int y, int w, int h, const uint16_t *px, int stride);
void plat_lcd_set_scroll(int y);          /* hardware vertical scroll */
int  plat_lcd_mem_height(void);           /* rows in controller memory (>= height) */
void plat_lcd_backlight(int level);       /* 0-255 */
void plat_kbd_backlight(int level);
int  plat_battery_percent(void);          /* -1 unknown */

/* ---- terminal control (text console on the LCD) ---- */
void plat_term_clear(void);
void plat_term_goto(int col, int row);
void plat_term_colors(uint16_t fg, uint16_t bg);
int  plat_term_cols(void);
int  plat_term_rows(void);
void plat_term_cursor(bool on);
void plat_gfx_begin(void);     /* switching from text to direct graphics */

/* ---- fonts ---- */
typedef struct {
    uint8_t w, h, first, count;
    const uint8_t *bits;   /* count glyphs, h rows each, (w+7)/8 bytes per row, MSB first */
} Font;
const Font *font_get(int id);  /* 0 = 6x12 (console), 1 = 8x16 */

/* ---- sound ---- */
void plat_tone(int channel, int hz, int ms);   /* hz=0 stops; channel 0=left,1=right,2=both */
void plat_pcm_play(const uint8_t *samples, size_t n, int rate);  /* 8-bit unsigned mono, blocking */

/* ---- GPIO (spare header pins) ---- */
void plat_gpio_mode(int pin, int mode);   /* 0=in,1=out,2=in pullup,3=in pulldown */
void plat_gpio_write(int pin, int v);
int  plat_gpio_read(int pin);
int  plat_adc_read(int ch);

/* ---- filesystem ----
 * Paths are absolute, '/' separated, rooted at the SD card. */
typedef struct {
    char     name[256];
    bool     is_dir;
    uint32_t size;
    uint32_t mtime;   /* seconds since epoch, 0 unknown */
} PlatDirEntry;

#define PF_READ   1
#define PF_WRITE  2
#define PF_APPEND 4
#define PF_CREATE 8
#define PF_TRUNC  16

int     plat_fs_mounted(void);
int     plat_fs_open(const char *path, int flags);   /* returns handle >=0 or -1 */
int     plat_fs_close(int h);
int32_t plat_fs_read(int h, void *buf, uint32_t n);  /* -1 error */
int32_t plat_fs_write(int h, const void *buf, uint32_t n);
int     plat_fs_seek(int h, uint32_t pos);
int64_t plat_fs_tell(int h);
int64_t plat_fs_size(int h);
int     plat_fs_flush(int h);
int     plat_fs_stat(const char *path, PlatDirEntry *out);  /* 0 ok */
int     plat_fs_opendir(const char *path);         /* handle or -1 */
int     plat_fs_readdir(int d, PlatDirEntry *out); /* 1 entry, 0 end, -1 err */
int     plat_fs_closedir(int d);
int     plat_fs_mkdir(const char *path);
int     plat_fs_remove(const char *path);
int     plat_fs_rename(const char *from, const char *to);
int64_t plat_fs_free_space(void);
int64_t plat_fs_total_space(void);

/* ---- memory ---- */
void   plat_memory_regions(void **heap, size_t *heap_size, void **meta, size_t *meta_size);
size_t plat_psram_size(void);
/* the PicoCalc mainboard's PSRAM: not memory-mapped, copied in and out
 * (picocalc.PSRAM); size 0 if not found */
size_t plat_xram_size(void);
bool   plat_xram_read(uint32_t addr, void *dst, size_t n);
bool   plat_xram_write(uint32_t addr, const void *src, size_t n);
const char *plat_xram_info(void);   /* how the chip was probed */
const char *plat_name(void);
void   plat_reset(void);   /* reboot */

#endif
