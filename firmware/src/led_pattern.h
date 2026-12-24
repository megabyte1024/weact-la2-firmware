/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_LED_PATTERN_H
#define WEACT_LA2_LED_PATTERN_H

#include <stdbool.h>
#include <stdint.h>

#define LED_STEP_MILLISECONDS 20u
#define LED_BREATH_STEPS 20u
#define LED_BITS 24u
#define LED_WAVEFORM_ENTRIES (LED_BITS + 1u)

struct LedColor {
  uint8_t red;
  uint8_t green;
  uint8_t blue;
};

struct LedBreath {
  uint8_t level;
  bool falling;
};

struct LedColor led_color_of_inputs(uint32_t inputs);

struct LedBreath led_next_breath(struct LedBreath breath, bool capturing);

struct LedColor led_dimmed(struct LedColor color, struct LedBreath breath, uint32_t brightness_percent);

uint32_t led_period_ticks(uint32_t ticks_per_microsecond);

void led_waveform(struct LedColor color, uint32_t ticks_per_microsecond, uint16_t* waveform);

#endif
