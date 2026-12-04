/*
 * Diagnostics: fault handler that paints the crash location on the LCD,
 * plus a direct-to-LCD text helper usable when everything else is wedged.
 */
#include "pico_hw.h"
#include "../platform.h"
#include "pico/stdlib.h"
#include "hardware/exception.h"
#include "hardware/sync.h"
#include <stdio.h>
#include <string.h>

volatile int diag_core1_step;
volatile const char *diag_core1_what = "start";

/* draw text straight to the LCD (no locks: for fault/diagnostic use) */
void diag_text(int x, int y, const char *s, uint16_t fg, uint16_t bg) {
    const Font *f = font_get(0);
    int bpr = (f->w + 7) / 8;
    uint16_t px[8 * 16];
    for (; *s && x + f->w <= 320; s++, x += f->w) {
        unsigned ch = (unsigned char)*s;
        if (ch < f->first || ch >= f->first + f->count) ch = '?';
        const uint8_t *g = f->bits + (size_t)(ch - f->first) * f->h * bpr;
        for (int r = 0; r < f->h; r++)
            for (int c = 0; c < f->w; c++)
                px[r * f->w + c] = (g[r * bpr] & (0x80 >> c)) ? fg : bg;
        lcd_blit_raw(x, y, f->w, f->h, px, f->w);
    }
}

static volatile int faulted;

void __attribute__((used)) hardfault_c(uint32_t *frame, uint32_t exc_return) {
    uint32_t core = get_core_num();
    uint32_t cfsr = *(volatile uint32_t *)0xE000ED28;
    uint32_t hfsr = *(volatile uint32_t *)0xE000ED2C;
    uint32_t mmfar = *(volatile uint32_t *)0xE000ED34;
    uint32_t bfar = *(volatile uint32_t *)0xE000ED38;
    char line[64];
    if (!faulted) {
        faulted = 1;
        lcd_fill_raw(0, 200, 320, 120, 0xF800);
        snprintf(line, sizeof line, "*** CRASH on core %lu ***", (unsigned long)core);
        diag_text(4, 204, line, 0xFFFF, 0xF800);
        snprintf(line, sizeof line, "PC=%08lx LR=%08lx", (unsigned long)frame[6], (unsigned long)frame[5]);
        diag_text(4, 218, line, 0xFFFF, 0xF800);
        snprintf(line, sizeof line, "CFSR=%08lx HFSR=%08lx", (unsigned long)cfsr, (unsigned long)hfsr);
        diag_text(4, 232, line, 0xFFFF, 0xF800);
        snprintf(line, sizeof line, "BFAR=%08lx MMFAR=%08lx", (unsigned long)bfar, (unsigned long)mmfar);
        diag_text(4, 246, line, 0xFFFF, 0xF800);
        snprintf(line, sizeof line, "SP=%08lx EXC=%08lx", (unsigned long)(uintptr_t)frame, (unsigned long)exc_return);
        diag_text(4, 260, line, 0xFFFF, 0xF800);
        snprintf(line, sizeof line, "core1 step %d (%s)", diag_core1_step, (const char *)diag_core1_what);
        diag_text(4, 274, line, 0xFFFF, 0xF800);
        diag_text(4, 296, "Please photograph / report this.", 0xFFE0, 0xF800);
    }
    for (;;) __wfi();
}

__attribute__((naked)) static void hardfault_entry(void) {
    __asm volatile(
        "mov r1, lr        \n"
        "movs r2, #4       \n"
        "tst r1, r2        \n"
        "beq 1f            \n"
        "mrs r0, psp       \n"
        "b hardfault_c     \n"
        "1:                \n"
        "mrs r0, msp       \n"
        "b hardfault_c     \n");
}

void diag_install_fault_handler(void) {
    exception_set_exclusive_handler(HARDFAULT_EXCEPTION, hardfault_entry);
}
