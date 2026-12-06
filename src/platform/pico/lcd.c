/*
 * PicoCalc LCD: 320x320 panel on an ILI9488-compatible controller (ST7365P),
 * 4-wire SPI on spi1. Pixels are sent as 18-bit colour (3 bytes per pixel),
 * which is what the controller supports over SPI.
 * Init sequence from ClockworkPi's picocalc_helloworld (lcdspi.c).
 */
#include "pico_hw.h"
#include "pico/stdlib.h"
#include "pico/mutex.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"

#define W 320
#define H 320

static mutex_t lcd_mutex;
static uint8_t linebuf[W * 3 * 4];   /* up to 4 rows */

void lcd_lock(void) { mutex_enter_blocking(&lcd_mutex); }
void lcd_unlock(void) { mutex_exit(&lcd_mutex); }
bool lcd_try_lock(uint32_t ms) { return mutex_enter_timeout_ms(&lcd_mutex, ms); }

/* The controller needs CS to stay high for a while between transactions
 * (and DC to settle): back-to-back GPIO writes at 150 MHz are far too fast
 * and make it merge consecutive commands. */
#include "hardware/sync.h"
static inline void lcd_delay(void) { busy_wait_at_least_cycles(120); }   /* ~0.8 us */
static inline void cs(bool on) {
    if (on) { lcd_delay(); gpio_put(LCD_PIN_CS, 0); lcd_delay(); }
    else { gpio_put(LCD_PIN_CS, 1); lcd_delay(); }
}
static inline void dc(bool data) { gpio_put(LCD_PIN_DC, data); lcd_delay(); }

static void cmd(uint8_t c) {
    dc(false);
    cs(true);
    spi_write_blocking(LCD_SPI, &c, 1);
    cs(false);
}

static void cmd_data(uint8_t c, const uint8_t *d, size_t n) {
    dc(false);
    cs(true);
    spi_write_blocking(LCD_SPI, &c, 1);
    if (n) {
        dc(true);
        spi_write_blocking(LCD_SPI, d, n);
    }
    cs(false);
}

#define CMD(c, ...) do { static const uint8_t d_[] = {__VA_ARGS__}; cmd_data(c, d_, sizeof d_); } while (0)

static void set_window(int x0, int y0, int x1, int y1) {
    uint8_t ca[4] = {(uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1};
    uint8_t ra[4] = {(uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1};
    cmd_data(0x2A, ca, 4);
    cmd_data(0x2B, ra, 4);
    dc(false);
    cs(true);
    uint8_t c = 0x2C;
    spi_write_blocking(LCD_SPI, &c, 1);
    dc(true);
    /* CS stays asserted: caller streams pixel data then calls end_write() */
}

static void end_write(void) { cs(false); }

static inline void rgb565_to_666(uint16_t c, uint8_t *o) {
    o[0] = (uint8_t)((c >> 8) & 0xF8);
    o[1] = (uint8_t)((c >> 3) & 0xFC);
    o[2] = (uint8_t)((c << 3) & 0xF8);
}

void lcd_fill_raw(int x, int y, int w, int h, uint16_t c) {
    if (w <= 0 || h <= 0) return;
    set_window(x, y, x + w - 1, y + h - 1);
    uint8_t px[3];
    rgb565_to_666(c, px);
    int n = w * h;
    int chunk = (int)(sizeof linebuf / 3);
    if (chunk > n) chunk = n;
    for (int i = 0; i < chunk; i++) { linebuf[i * 3] = px[0]; linebuf[i * 3 + 1] = px[1]; linebuf[i * 3 + 2] = px[2]; }
    while (n > 0) {
        int k = n < chunk ? n : chunk;
        spi_write_blocking(LCD_SPI, linebuf, (size_t)k * 3);
        n -= k;
    }
    end_write();
}

void lcd_blit_raw(int x, int y, int w, int h, const uint16_t *px, int stride) {
    if (w <= 0 || h <= 0) return;
    set_window(x, y, x + w - 1, y + h - 1);
    for (int j = 0; j < h; j++) {
        const uint16_t *row = px + (size_t)j * stride;
        int i = 0;
        while (i < w) {
            int k = w - i;
            if (k > (int)(sizeof linebuf / 3)) k = (int)(sizeof linebuf / 3);
            for (int q = 0; q < k; q++) rgb565_to_666(row[i + q], &linebuf[q * 3]);
            spi_write_blocking(LCD_SPI, linebuf, (size_t)k * 3);
            i += k;
        }
    }
    end_write();
}

void lcd_write_rgb666_rows(int x, int y, int w, int h, const uint8_t *rgb) {
    set_window(x, y, x + w - 1, y + h - 1);
    spi_write_blocking(LCD_SPI, rgb, (size_t)w * h * 3);
    end_write();
}

void lcd_init(void) {
    mutex_init(&lcd_mutex);
    spi_init(LCD_SPI, LCD_SPI_HZ);
    spi_set_format(LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(LCD_PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(LCD_PIN_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(LCD_PIN_MISO, GPIO_FUNC_SPI);
    gpio_init(LCD_PIN_CS);
    gpio_set_dir(LCD_PIN_CS, GPIO_OUT);
    gpio_put(LCD_PIN_CS, 1);
    gpio_init(LCD_PIN_DC);
    gpio_set_dir(LCD_PIN_DC, GPIO_OUT);
    gpio_init(LCD_PIN_RST);
    gpio_set_dir(LCD_PIN_RST, GPIO_OUT);

    gpio_put(LCD_PIN_RST, 1);
    sleep_ms(10);
    gpio_put(LCD_PIN_RST, 0);
    sleep_ms(10);
    gpio_put(LCD_PIN_RST, 1);
    sleep_ms(200);
    cmd(0x01);                      /* software reset (state left by uf2loader) */
    sleep_ms(150);

    CMD(0xE0, 0x00, 0x03, 0x09, 0x08, 0x16, 0x0A, 0x3F, 0x78, 0x4C, 0x09, 0x0A, 0x08, 0x16, 0x1A, 0x0F);
    CMD(0xE1, 0x00, 0x16, 0x19, 0x03, 0x0F, 0x05, 0x32, 0x45, 0x46, 0x04, 0x0E, 0x0D, 0x35, 0x37, 0x0F);
    CMD(0xC0, 0x17, 0x15);          /* power control 1 */
    CMD(0xC1, 0x41);                /* power control 2 */
    CMD(0xC5, 0x00, 0x12, 0x80);    /* VCOM */
    CMD(0x36, 0x48);                /* MADCTL: MX | BGR */
    CMD(0x3A, 0x66);                /* 18-bit colour over SPI */
    CMD(0xB0, 0x00);                /* interface mode */
    CMD(0xB1, 0xA0);                /* frame rate */
    cmd(0x21);                      /* inversion on */
    CMD(0xB4, 0x02);                /* inversion control */
    CMD(0xB6, 0x02, 0x02, 0x3B);    /* display function control */
    CMD(0xB7, 0xC6);                /* entry mode */
    CMD(0xE9, 0x00);
    CMD(0xF7, 0xA9, 0x51, 0x2C, 0x82);
    cmd(0x11);                      /* sleep out */
    sleep_ms(120);
    cmd(0x13);                      /* normal display mode (no partial area) */
    cmd(0x38);                      /* idle mode off */
    CMD(0x33, 0x00, 0x00, 0x01, 0xE0, 0x00, 0x00);  /* scroll area: TFA 0, VSA 480, BFA 0 */
    CMD(0x37, 0x00, 0x00);          /* vertical scroll start = 0 */

    /* clear the whole frame memory (320x480) while the display is still off,
     * so power-on garbage in it is never shown */
    lcd_lock();
    lcd_fill_raw(0, 0, W, 480, 0x0000);
    lcd_unlock();

    cmd(0x29);                      /* display on */
    sleep_ms(20);
}
