/*
 * The PicoCalc mainboard's 8MB PSRAM (APS6404-style). It sits on ordinary
 * GPIO pins, so it is not memory-mapped: it is driven in SPI mode by a PIO
 * state machine and data is copied in and out (picocalc.PSRAM in Java).
 *
 * Wiring (PicoCalc mainboard, Pico header numbering; the Waveshare
 * RP2350B-Plus-W passes these through unchanged): CS GP20, SCK GP21,
 * SIO0..3 on GP2..GP5. Community sources disagree on this, so a second
 * wiring (SCK GP2, MOSI GP3, MISO GP4, CS GP5) is probed as well.
 *
 * The chip must not stay selected for more than 8us (it refreshes while
 * deselected), so transfers are split into short bursts with interrupts off.
 */
#include "pico_hw.h"
#include "../platform.h"
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "hardware/sync.h"
#include "xram.pio.h"
#include <string.h>
#include <stdio.h>

typedef struct { uint8_t cs, sck, mosi, miso, hold1, hold2; } XWiring;
static const XWiring wirings[] = {
    {20, 21, 2, 3, 4, 5},      /* CS, SCK, SIO0, SIO1, SIO2 (WP#), SIO3 (HOLD#) */
    {5, 2, 3, 4, 0xFF, 0xFF},
};

#define BURST 16               /* data bytes per chip select (keeps CS low < 8us) */
#define PAGE 1024              /* bursts must not cross a page */

static PIO pio;
static uint sm, prog_off;
static bool pio_ready;
static const XWiring *w;
static size_t xram_size;

static void sm_setup(const XWiring *wr) {
    if (!pio_ready) {
        pio = pio0;
        prog_off = pio_add_program(pio, &xram_spi_program);
        sm = (uint)pio_claim_unused_sm(pio, true);
        pio_ready = true;
    }
    pio_sm_set_enabled(pio, sm, false);
    gpio_init(wr->cs);
    gpio_set_dir(wr->cs, GPIO_OUT);
    gpio_put(wr->cs, 1);
    if (wr->hold1 != 0xFF) {   /* WP# / HOLD# high in SPI mode */
        gpio_init(wr->hold1); gpio_set_dir(wr->hold1, GPIO_OUT); gpio_put(wr->hold1, 1);
        gpio_init(wr->hold2); gpio_set_dir(wr->hold2, GPIO_OUT); gpio_put(wr->hold2, 1);
    }
    pio_gpio_init(pio, wr->sck);
    pio_gpio_init(pio, wr->mosi);
    pio_gpio_init(pio, wr->miso);
    gpio_pull_up(wr->miso);
    pio_sm_config c = xram_spi_program_get_default_config(prog_off);
    sm_config_set_out_pins(&c, wr->mosi, 1);
    sm_config_set_in_pins(&c, wr->miso);
    sm_config_set_sideset_pins(&c, wr->sck);
    sm_config_set_out_shift(&c, false, true, 8);   /* MSB first, autopull 8 bits */
    sm_config_set_in_shift(&c, false, true, 8);    /* autopush 8 bits */
    /* two instructions per bit: SCK = sys / (2 * div), at most ~40MHz */
    float div = (float)clock_get_hz(clk_sys) / (2.0f * 40000000.0f);
    if (div < 1.0f) div = 1.0f;
    sm_config_set_clkdiv(&c, div);
    pio_sm_set_consecutive_pindirs(pio, sm, wr->sck, 1, true);
    pio_sm_set_consecutive_pindirs(pio, sm, wr->mosi, 1, true);
    pio_sm_set_consecutive_pindirs(pio, sm, wr->miso, 1, false);
    pio_sm_init(pio, sm, prog_off, &c);
    pio_sm_set_enabled(pio, sm, true);
}

/* one transaction: send ntx bytes, then receive nrx bytes (CS held low) */
static void __not_in_flash_func(xfer)(const uint8_t *tx, int ntx, uint8_t *rx, int nrx) {
    io_rw_8 *txf = (io_rw_8 *)&pio->txf[sm];
    uint32_t irq = save_and_disable_interrupts();
    gpio_put(w->cs, 0);
    *txf = (uint8_t)(ntx * 8 - 1);
    *txf = (uint8_t)(nrx * 8);
    int ti = 0, ri = 0;
    while (ti < ntx) {
        if (!pio_sm_is_tx_fifo_full(pio, sm)) *txf = tx[ti++];
        if (ri < nrx && !pio_sm_is_rx_fifo_empty(pio, sm)) rx[ri++] = (uint8_t)pio->rxf[sm];
    }
    while (ri < nrx)
        if (!pio_sm_is_rx_fifo_empty(pio, sm)) rx[ri++] = (uint8_t)pio->rxf[sm];
    /* done when everything was sent and the program waits for the next command */
    while (!pio_sm_is_tx_fifo_empty(pio, sm) || pio_sm_get_pc(pio, sm) != prog_off) {}
    gpio_put(w->cs, 1);
    restore_interrupts(irq);
}

static void cmd1(uint8_t c) { xfer(&c, 1, NULL, 0); }

static char diag[160];

/* slow bit-banged ID read on plain GPIO (to tell wiring problems from PIO ones) */
static void bb_id(const XWiring *wr, uint8_t id[2]) {
    uint8_t pins[4] = {wr->cs, wr->sck, wr->mosi, wr->hold1};
    for (int k = 0; k < 3; k++) { gpio_init(pins[k]); gpio_set_dir(pins[k], GPIO_OUT); }
    gpio_put(wr->cs, 1); gpio_put(wr->sck, 0);
    if (wr->hold1 != 0xFF) {
        gpio_init(wr->hold1); gpio_set_dir(wr->hold1, GPIO_OUT); gpio_put(wr->hold1, 1);
        gpio_init(wr->hold2); gpio_set_dir(wr->hold2, GPIO_OUT); gpio_put(wr->hold2, 1);
    }
    gpio_init(wr->miso); gpio_set_dir(wr->miso, GPIO_IN); gpio_pull_up(wr->miso);
    uint8_t out[4] = {0x9F, 0, 0, 0};
    sleep_us(10);
    gpio_put(wr->cs, 0);
    sleep_us(1);
    for (int i = 0; i < 4; i++)
        for (int b = 7; b >= 0; b--) {
            gpio_put(wr->mosi, (out[i] >> b) & 1); sleep_us(1);
            gpio_put(wr->sck, 1); sleep_us(1);
            gpio_put(wr->sck, 0);
        }
    for (int i = 0; i < 2; i++) {
        uint8_t v = 0;
        for (int b = 0; b < 8; b++) {
            sleep_us(1);
            gpio_put(wr->sck, 1); sleep_us(1);
            v = (uint8_t)(v << 1 | gpio_get(wr->miso));
            gpio_put(wr->sck, 0);
        }
        id[i] = v;
    }
    gpio_put(wr->cs, 1);
    (void)pins;
}

static bool probe(const XWiring *wr) {
    uint8_t bb[2];
    bb_id(wr, bb);
    w = wr;
    sm_setup(wr);
    cmd1(0x66);                            /* reset enable */
    cmd1(0x99);                            /* reset */
    sleep_us(200);
    uint8_t id_cmd[4] = {0x9F, 0, 0, 0}, id[2] = {0, 0};
    xfer(id_cmd, 4, id, 2);
    size_t dl = strlen(diag);
    snprintf(diag + dl, sizeof diag - dl, "%s[CS%d SCK%d] bitbang %02X %02X, pio %02X %02X", dl ? "; " : "",
             wr->cs, wr->sck, bb[0], bb[1], id[0], id[1]);
    if (id[1] != 0x5D) return false;       /* "known good die" marker */
    /* write / read back a pattern to be sure */
    uint8_t buf[8] = {0xA5, 0x5A, 0x12, 0x34, 0xC3, 0x3C, 0x00, 0xFF}, chk[8];
    xram_size = 8u * 1024 * 1024;
    if (!plat_xram_write(0x123450, buf, 8) || !plat_xram_read(0x123450, chk, 8)) return false;
    return memcmp(buf, chk, 8) == 0;
}

static void release(const XWiring *wr) {
    if (pio_ready) pio_sm_set_enabled(pio, sm, false);
    uint8_t pins[6] = {wr->cs, wr->sck, wr->mosi, wr->miso, wr->hold1, wr->hold2};
    for (int k = 0; k < 6; k++) if (pins[k] != 0xFF) { gpio_disable_pulls(pins[k]); gpio_init(pins[k]); }
}

size_t xram_init(void) {
    for (unsigned i = 0; i < sizeof wirings / sizeof wirings[0]; i++) {
        xram_size = 0;
        if (probe(&wirings[i])) return xram_size;
        release(&wirings[i]);
    }
    xram_size = 0;
    w = NULL;
    return 0;
}

int xram_wiring(void) { return w ? (int)(w - wirings) : -1; }
const char *plat_xram_info(void) { return diag; }

size_t plat_xram_size(void) { return xram_size; }

bool plat_xram_read(uint32_t addr, void *dst, size_t n) {
    if (!w || addr > xram_size || n > xram_size - addr) return false;
    uint8_t *d = dst;
    while (n) {
        size_t chunk = n < BURST ? n : BURST;
        size_t room = PAGE - (addr & (PAGE - 1));
        if (chunk > room) chunk = room;
        uint8_t c[5] = {0x0B, (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr, 0};  /* fast read + 8 wait bits */
        xfer(c, 5, d, (int)chunk);
        d += chunk; addr += (uint32_t)chunk; n -= chunk;
    }
    return true;
}

bool plat_xram_write(uint32_t addr, const void *src, size_t n) {
    if (!w || addr > xram_size || n > xram_size - addr) return false;
    const uint8_t *s = src;
    uint8_t c[4 + BURST];
    while (n) {
        size_t chunk = n < BURST ? n : BURST;
        size_t room = PAGE - (addr & (PAGE - 1));
        if (chunk > room) chunk = room;
        c[0] = 0x02;
        c[1] = (uint8_t)(addr >> 16); c[2] = (uint8_t)(addr >> 8); c[3] = (uint8_t)addr;
        memcpy(c + 4, s, chunk);
        xfer(c, 4 + (int)chunk, NULL, 0);
        s += chunk; addr += (uint32_t)chunk; n -= chunk;
    }
    return true;
}
