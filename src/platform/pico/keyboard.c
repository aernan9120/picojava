/*
 * PicoCalc keyboard: the STM32 "south bridge" at I2C address 0x1F on i2c1.
 * Register 0x09 returns the next FIFO event as [state, key]
 * (state 1 = pressed, 2 = held, 3 = released). Polled from core 0.
 * Register 0x0B = battery, 0x05 = LCD backlight, 0x0A = keyboard backlight
 * (write = register | 0x80).
 */
#include "pico_hw.h"
#include "../platform.h"
#include "pico/stdlib.h"
#include "pico/sync.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"

/* the reference driver waits 16ms between the register write and the read;
 * a few ms is enough in practice. Increase if keys are dropped or garbled. */
#ifndef KBD_READ_DELAY_US
#define KBD_READ_DELAY_US 4000
#endif

#define QSIZE 64
static volatile int queue[QSIZE];
static volatile int qhead, qtail;
static critical_section_t qlock;
static volatile uint8_t down[256];
static volatile bool brk;
static bool ctrl, shift, alt;
static volatile int pending_bl[2] = {-1, -1};
static volatile int battery = -1;
static uint64_t next_poll, next_battery;
static int repeat_key = -1;
static uint64_t repeat_at;
static bool kbd_ok;

static void push(int ev) {
    critical_section_enter_blocking(&qlock);
    int n = (qtail + 1) % QSIZE;
    if (n != qhead) {
        queue[qtail] = ev;
        qtail = n;
    }
    critical_section_exit(&qlock);
}

int kbd_get_event(void) {
    int ev = -1;
    critical_section_enter_blocking(&qlock);
    if (qhead != qtail) {
        ev = queue[qhead];
        qhead = (qhead + 1) % QSIZE;
    }
    critical_section_exit(&qlock);
    return ev;
}
bool kbd_has_event(void) { return qhead != qtail; }
bool kbd_is_down(int code) { return code >= 0 && code < 256 && down[code]; }
bool kbd_take_break(void) { bool b = brk; brk = false; return b; }

void kbd_push_char(int c) {
    if (c == 3) { brk = true; return; }
    if (c == '\r') c = PK_ENTER;
    if (c == 0x7f) c = PK_BACKSPACE;
    if (c >= 1 && c <= 26 && c != 8 && c != 9 && c != 10) c = (c + 'a' - 1) | KEV_CTRL;   /* Ctrl+letter */
    push(c);
}
void kbd_push_event(int ev) { push(ev); }

static int mods(void) {
    return (ctrl ? KEV_CTRL : 0) | (shift ? KEV_SHIFT : 0) | (alt ? KEV_ALT : 0);
}

extern volatile const char *c0_stage;
static int reg_read16(uint8_t reg) {
    uint8_t r[2];
    c0_stage = "kbd i2c write";
    if (i2c_write_timeout_us(KBD_I2C, KBD_ADDR, &reg, 1, false, 20000) != 1) return -1;
    c0_stage = "kbd sleep";
    sleep_us(KBD_READ_DELAY_US);
    c0_stage = "kbd i2c read";
    if (i2c_read_timeout_us(KBD_I2C, KBD_ADDR, r, 2, false, 20000) != 2) { c0_stage = "kbd done(err)"; return -1; }
    c0_stage = "kbd done";
    return r[0] | (r[1] << 8);
}

static void reg_write(uint8_t reg, uint8_t val) {
    uint8_t m[2] = {(uint8_t)(reg | 0x80), val};
    if (i2c_write_timeout_us(KBD_I2C, KBD_ADDR, m, 2, false, 20000) == 2) {
        uint8_t r[2];
        sleep_us(KBD_READ_DELAY_US);
        i2c_read_timeout_us(KBD_I2C, KBD_ADDR, r, 2, false, 20000);
    }
}

void kbd_init(void) {
    critical_section_init(&qlock);
    i2c_init(KBD_I2C, KBD_I2C_HZ);
    gpio_set_function(KBD_PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(KBD_PIN_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(KBD_PIN_SDA);
    gpio_pull_up(KBD_PIN_SCL);
    kbd_ok = true;
}

static void handle(int state, int key) {
    if (key == 0) return;
    bool press = (state == 1), release = (state == 3);
    if (!press && !release) return;   /* "hold" events are synthesised below */
    switch (key) {
    case PK_CTRL: ctrl = press; break;
    case PK_SHIFT_L: case PK_SHIFT_R: shift = press; break;
    case PK_ALT: alt = press; break;
    }
    down[key & 0xff] = press;
    if (press) {
        if ((key == 'c' || key == 'C') && ctrl) { brk = true; return; }
        if (key == PK_BREAK) { brk = true; return; }
        int k = key;
        if (ctrl && k >= 'a' && k <= 'z') { push(k | KEV_CTRL | mods()); }
        else push(k | mods());
        if (key < 0xA1 || key > 0xA5) {
            repeat_key = k | mods();
            repeat_at = time_us_64() + 450000;
        }
    } else {
        push(key | KEV_RELEASE | mods());
        if ((repeat_key & 0xff) == key) repeat_key = -1;
    }
}

void kbd_poll(void) {
    if (!kbd_ok) return;
    uint64_t now = time_us_64();
    if (pending_bl[0] >= 0) { reg_write(0x05, (uint8_t)pending_bl[0]); pending_bl[0] = -1; }
    if (pending_bl[1] >= 0) { reg_write(0x0A, (uint8_t)pending_bl[1]); pending_bl[1] = -1; }
    if (now >= next_battery) {
        next_battery = now + 5000000;
        int b = reg_read16(0x0B);
        if (b >= 0) battery = (b >> 8) & 0x7F;
    }
    if (repeat_key >= 0 && now >= repeat_at) {
        push(repeat_key);
        repeat_at = now + 60000;
    }
    if (now < next_poll) return;
    for (int i = 0; i < 8; i++) {
        int v = reg_read16(0x09);
        if (v <= 0) break;
        int state = v & 0xff, key = (v >> 8) & 0xff;
        if (v == 0x7E02) { ctrl = true; continue; }
        if (v == 0x7E03) { ctrl = false; continue; }
        handle(state, key);
    }
    next_poll = time_us_64() + 8000;
}

void kbd_set_backlight(int which, int level) {
    if (level < 0) level = 0;
    if (level > 255) level = 255;
    pending_bl[which ? 1 : 0] = level;
}
int kbd_battery(void) { return battery; }
