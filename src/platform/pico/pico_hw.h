/* Internal interfaces between the PicoCalc platform modules. */
#ifndef PJVM_PICO_HW_H
#define PJVM_PICO_HW_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ---- pins (PicoCalc mainboard) ---- */
#define LCD_SPI       spi1
#define LCD_PIN_SCK   10
#define LCD_PIN_MOSI  11
#define LCD_PIN_MISO  12
#define LCD_PIN_CS    13
#define LCD_PIN_DC    14
#define LCD_PIN_RST   15
#define LCD_SPI_HZ    25000000      /* as in ClockworkPi reference code */

#define KBD_I2C       i2c1
#define KBD_PIN_SDA   6
#define KBD_PIN_SCL   7
#define KBD_ADDR      0x1F
#define KBD_I2C_HZ    10000

#define SD_SPI        spi0
#define SD_PIN_MISO   16
#define SD_PIN_CS     17
#define SD_PIN_SCK    18
#define SD_PIN_MOSI   19

/* PicoCalc audio = Pico header pins 31/32: GP26/GP27 on a Pico or Pico 2,
 * GPIO40/41 on the Waveshare RP2350B-Plus-W (set from CMakeLists.txt) */
#ifdef PJVM_AUDIO_PIN_L
#define AUDIO_PIN_L   PJVM_AUDIO_PIN_L
#define AUDIO_PIN_R   PJVM_AUDIO_PIN_R
#else
#define AUDIO_PIN_L   26
#define AUDIO_PIN_R   27
#endif

#define PSRAM_CS_PIN  47

/* ---- lcd.c ---- */
void lcd_init(void);
void lcd_lock(void);
void lcd_unlock(void);
void lcd_fill_raw(int x, int y, int w, int h, uint16_t c);           /* caller holds lock */
void lcd_blit_raw(int x, int y, int w, int h, const uint16_t *px, int stride);
void lcd_write_rgb666_rows(int x, int y, int w, int h, const uint8_t *rgb);  /* 3 bytes / px */

/* ---- term.c ---- */
void term_init(void);
void term_write(const char *s, size_t n);   /* any core, VM side */
void term_render(bool force);               /* core 0 service loop */
void term_set_gfx(bool on);
extern volatile bool term_gfx_mode;

/* ---- keyboard.c ---- */
void kbd_init(void);
void kbd_poll(void);                         /* core 0 service loop */
void kbd_push_char(int c);                   /* from USB serial */
void kbd_push_event(int ev);
int  kbd_get_event(void);
bool kbd_has_event(void);
bool kbd_is_down(int code);
bool kbd_take_break(void);
void kbd_set_backlight(int which, int level); /* which: 0 lcd, 1 keyboard */
int  kbd_battery(void);

/* ---- sdcard.c ---- */
int  sd_init(void);                          /* 0 ok */
int  sd_read_blocks(uint32_t lba, uint8_t *buf, uint32_t count);
int  sd_write_blocks(uint32_t lba, const uint8_t *buf, uint32_t count);
uint32_t sd_sector_count(void);
bool sd_present(void);

/* ---- fs_fatfs.c ---- */
int  fs_mount(void);
void fs_unmount(void);

/* ---- psram.c ---- */
size_t psram_init(uint32_t cs_pin);
/* ---- xram.c (PicoCalc PSRAM over PIO) ---- */
size_t xram_init(void);
int xram_wiring(void);
#define PSRAM_BASE 0x11000000u

/* ---- audio.c ---- */
void audio_init(void);

#endif
