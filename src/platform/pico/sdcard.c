/*
 * SD card over SPI (spi0, PicoCalc pins MISO 16, CS 17, SCK 18, MOSI 19).
 * Supports SDSC (byte addressed) and SDHC/SDXC (block addressed) cards.
 */
#include "pico_hw.h"
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"

static bool is_sdhc;
static bool ready;
static uint32_t sectors;

static inline void cs(bool on) { gpio_put(SD_PIN_CS, !on); }
static inline uint8_t xfer(uint8_t b) {
    uint8_t r;
    spi_write_read_blocking(SD_SPI, &b, &r, 1);
    return r;
}

static bool wait_ready(uint32_t ms) {
    uint64_t end = time_us_64() + ms * 1000ull;
    while (time_us_64() < end) if (xfer(0xFF) == 0xFF) return true;
    return false;
}

static void deselect(void) {
    cs(false);
    xfer(0xFF);
}

static bool select_card(void) {
    cs(true);
    xfer(0xFF);
    if (wait_ready(500)) return true;
    deselect();
    return false;
}

static uint8_t send_cmd(uint8_t cmd, uint32_t arg) {
    if (cmd & 0x80) {  /* ACMD */
        cmd &= 0x7F;
        uint8_t r = send_cmd(55, 0);
        if (r > 1) return r;
    }
    if (cmd != 12) {
        deselect();
        if (!select_card()) return 0xFF;
    }
    uint8_t buf[6] = {(uint8_t)(0x40 | cmd), (uint8_t)(arg >> 24), (uint8_t)(arg >> 16), (uint8_t)(arg >> 8), (uint8_t)arg, 0x01};
    if (cmd == 0) buf[5] = 0x95;
    if (cmd == 8) buf[5] = 0x87;
    spi_write_blocking(SD_SPI, buf, 6);
    if (cmd == 12) xfer(0xFF);
    uint8_t r;
    int n = 10;
    do r = xfer(0xFF); while ((r & 0x80) && --n);
    return r;
}

static bool rx_block(uint8_t *buf, uint32_t n) {
    uint64_t end = time_us_64() + 200000;
    uint8_t t;
    do t = xfer(0xFF); while (t == 0xFF && time_us_64() < end);
    if (t != 0xFE) return false;
    static const uint8_t ff[512] = {[0 ... 511] = 0xFF};
    spi_write_read_blocking(SD_SPI, ff, buf, n);
    xfer(0xFF);
    xfer(0xFF);   /* CRC */
    return true;
}

static bool tx_block(const uint8_t *buf, uint8_t token) {
    if (!wait_ready(500)) return false;
    xfer(token);
    if (token == 0xFD) return true;
    spi_write_blocking(SD_SPI, buf, 512);
    xfer(0xFF);
    xfer(0xFF);
    uint8_t resp = xfer(0xFF);
    return (resp & 0x1F) == 0x05;
}

bool sd_present(void) { return ready; }
uint32_t sd_sector_count(void) { return sectors; }

int sd_init(void) {
    ready = false;
    spi_init(SD_SPI, 400000);
    spi_set_format(SD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(SD_PIN_MISO, GPIO_FUNC_SPI);
    gpio_set_function(SD_PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(SD_PIN_MOSI, GPIO_FUNC_SPI);
    gpio_pull_up(SD_PIN_MISO);
    gpio_init(SD_PIN_CS);
    gpio_set_dir(SD_PIN_CS, GPIO_OUT);
    cs(false);
    for (int i = 0; i < 10; i++) xfer(0xFF);   /* >= 74 clocks */

    uint8_t r = 0xFF;
    for (int tries = 0; tries < 10 && r != 1; tries++) {
        cs(true);
        r = send_cmd(0, 0);
        sleep_ms(5);
    }
    if (r != 1) { deselect(); return -1; }

    uint8_t type = 0;
    if (send_cmd(8, 0x1AA) == 1) {
        uint8_t ocr[4];
        for (int i = 0; i < 4; i++) ocr[i] = xfer(0xFF);
        if (ocr[2] == 0x01 && ocr[3] == 0xAA) {
            uint64_t end = time_us_64() + 1000000;
            while (time_us_64() < end && send_cmd(0x80 | 41, 1u << 30)) sleep_ms(1);
            if (time_us_64() < end && send_cmd(58, 0) == 0) {
                for (int i = 0; i < 4; i++) ocr[i] = xfer(0xFF);
                type = (ocr[0] & 0x40) ? 2 : 1;
            }
        }
    } else {
        uint8_t acmd = (send_cmd(0x80 | 41, 0) <= 1) ? (0x80 | 41) : 1;
        uint64_t end = time_us_64() + 1000000;
        while (time_us_64() < end && send_cmd(acmd, 0)) sleep_ms(1);
        if (time_us_64() < end && send_cmd(16, 512) == 0) type = 1;
    }
    if (!type) { deselect(); return -2; }
    is_sdhc = (type == 2);

    /* capacity from CSD */
    sectors = 0;
    if (send_cmd(9, 0) == 0) {
        uint8_t csd[16];
        if (rx_block(csd, 16)) {
            if ((csd[0] >> 6) == 1) {
                uint32_t c_size = ((uint32_t)(csd[7] & 0x3F) << 16) | ((uint32_t)csd[8] << 8) | csd[9];
                sectors = (c_size + 1) << 10;
            } else {
                uint32_t n = (csd[5] & 15) + ((csd[10] & 128) >> 7) + ((csd[9] & 3) << 1) + 2;
                uint32_t c_size = (csd[8] >> 6) + ((uint32_t)csd[7] << 2) + ((uint32_t)(csd[6] & 3) << 10) + 1;
                sectors = c_size << (n - 9);
            }
        }
    }
    deselect();
    spi_set_baudrate(SD_SPI, 25000000);
    ready = true;
    return 0;
}

int sd_read_blocks(uint32_t lba, uint8_t *buf, uint32_t count) {
    if (!ready) return -1;
    if (!is_sdhc) lba *= 512;
    int ok = 1;
    if (count == 1) {
        ok = send_cmd(17, lba) == 0 && rx_block(buf, 512);
    } else {
        if (send_cmd(18, lba) == 0) {
            while (count--) {
                if (!rx_block(buf, 512)) { ok = 0; break; }
                buf += 512;
            }
            send_cmd(12, 0);
        } else ok = 0;
    }
    deselect();
    return ok ? 0 : -1;
}

int sd_write_blocks(uint32_t lba, const uint8_t *buf, uint32_t count) {
    if (!ready) return -1;
    if (!is_sdhc) lba *= 512;
    int ok = 1;
    if (count == 1) {
        ok = send_cmd(24, lba) == 0 && tx_block(buf, 0xFE);
    } else {
        send_cmd(0x80 | 23, count);
        if (send_cmd(25, lba) == 0) {
            while (count--) {
                if (!tx_block(buf, 0xFC)) { ok = 0; break; }
                buf += 512;
            }
            if (!tx_block(NULL, 0xFD)) ok = 0;
        } else ok = 0;
    }
    if (!wait_ready(500)) ok = 0;
    deselect();
    return ok ? 0 : -1;
}
