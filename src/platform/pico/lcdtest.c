/* Stand-alone LCD test: single core, no VM / SD / keyboard. */
#include "pico_hw.h"
#include "../platform.h"
#include "pico/stdlib.h"
#include <stdio.h>

void diag_text(int x, int y, const char *s, uint16_t fg, uint16_t bg);

int main(void) {
    stdio_init_all();
    lcd_init();
    lcd_lock();
    /* colour bars across the top */
    const uint16_t cols[] = {0xF800, 0x07E0, 0x001F, 0xFFE0, 0xFFFF};
    for (int i = 0; i < 5; i++) lcd_fill_raw(i * 64, 0, 64, 40, cols[i]);
    diag_text(4, 44, "LCD TEST: top line (y=44)", 0xFFFF, 0x0000);
    diag_text(4, 150, "middle (y=150)", 0x07FF, 0x0000);
    diag_text(4, 300, "bottom line (y=300)", 0xFFFF, 0x0000);
    /* corner markers */
    lcd_fill_raw(0, 312, 8, 8, 0xF800);
    lcd_fill_raw(312, 312, 8, 8, 0x07E0);
    lcd_unlock();
    char buf[48];
    for (int n = 0;; n++) {
        snprintf(buf, sizeof buf, "counter %d   ", n);
        lcd_lock();
        diag_text(4, 170 + (n % 8) * 14, buf, 0xFFE0, 0x0000);
        lcd_unlock();
        if (stdio_usb_connected()) printf("lcdtest %d\n", n);
        sleep_ms(250);
    }
}
