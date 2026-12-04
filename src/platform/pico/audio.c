/*
 * PicoCalc audio: PWM on GPIO26 (left) and GPIO27 (right).
 * Tones are square waves; PCM uses a ~62kHz PWM carrier.
 */
#include "pico_hw.h"
#include "../platform.h"
#include "pico/stdlib.h"
#include "hardware/pwm.h"
#include "hardware/gpio.h"
#include "hardware/clocks.h"

static alarm_id_t stop_alarm;

void audio_init(void) {
    gpio_set_function(AUDIO_PIN_L, GPIO_FUNC_PWM);
    gpio_set_function(AUDIO_PIN_R, GPIO_FUNC_PWM);
    pwm_set_gpio_level(AUDIO_PIN_L, 0);
    pwm_set_gpio_level(AUDIO_PIN_R, 0);
}

static void set_tone(uint pin, int hz) {
    uint slice = pwm_gpio_to_slice_num(pin);
    if (hz <= 0) {
        pwm_set_gpio_level(pin, 0);
        return;
    }
    uint32_t sys = clock_get_hz(clk_sys);
    /* choose divider so wrap fits in 16 bits */
    float div = (float)sys / ((float)hz * 65535.0f);
    if (div < 1.0f) div = 1.0f;
    if (div > 255.0f) div = 255.0f;
    uint32_t wrap = (uint32_t)((float)sys / (div * (float)hz));
    if (wrap > 65535) wrap = 65535;
    if (wrap < 2) wrap = 2;
    pwm_set_clkdiv(slice, div);
    pwm_set_wrap(slice, (uint16_t)wrap);
    pwm_set_gpio_level(pin, (uint16_t)(wrap / 2));
    pwm_set_enabled(slice, true);
}

static int64_t stop_cb(alarm_id_t id, void *ud) {
    (void)id; (void)ud;
    pwm_set_gpio_level(AUDIO_PIN_L, 0);
    pwm_set_gpio_level(AUDIO_PIN_R, 0);
    stop_alarm = 0;
    return 0;
}

void plat_tone(int channel, int hz, int ms) {
    if (stop_alarm) { cancel_alarm(stop_alarm); stop_alarm = 0; }
    if (channel == 0 || channel == 2) set_tone(AUDIO_PIN_L, hz);
    if (channel == 1 || channel == 2) set_tone(AUDIO_PIN_R, hz);
    if (hz > 0 && ms > 0) stop_alarm = add_alarm_in_ms((uint32_t)ms, stop_cb, NULL, true);
}

void plat_pcm_play(const uint8_t *samples, size_t n, int rate) {
    if (rate <= 0) return;
    uint sl = pwm_gpio_to_slice_num(AUDIO_PIN_L), sr = pwm_gpio_to_slice_num(AUDIO_PIN_R);
    pwm_set_clkdiv(sl, 1.0f);
    pwm_set_clkdiv(sr, 1.0f);
    pwm_set_wrap(sl, 255);
    pwm_set_wrap(sr, 255);
    pwm_set_enabled(sl, true);
    pwm_set_enabled(sr, true);
    uint64_t t = time_us_64();
    uint32_t period = 1000000u / (uint32_t)rate;
    for (size_t i = 0; i < n; i++) {
        pwm_set_gpio_level(AUDIO_PIN_L, samples[i]);
        pwm_set_gpio_level(AUDIO_PIN_R, samples[i]);
        t += period;
        while (time_us_64() < t) {}
    }
    pwm_set_gpio_level(AUDIO_PIN_L, 0);
    pwm_set_gpio_level(AUDIO_PIN_R, 0);
}
