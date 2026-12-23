/*
 * SPDX-License-Identifier: MIT
 */
#include "led_pattern.h"

enum : uint32_t { kInputs = 16u, kMostLight = 200u };

struct LedColor led_color_of_inputs(uint32_t inputs) {
  static const struct {
    uint8_t main;
    uint8_t next;
  } hues[] = {{128, 0}, {128, 48}, {128, 96}, {112, 128}, {64, 128}, {16, 128}};
  static const struct LedColor all_low = {.red = 50, .green = 50, .blue = 0};

  uint32_t parts[3] = {};
  for (uint32_t input = 0; input < kInputs; ++input) {
    if ((inputs & (1u << input)) == 0) continue;
    parts[input % 3] += hues[input / 3].main;
    parts[(input + 1) % 3] += hues[input / 3].next;
  }
  const uint32_t light = parts[0] + parts[1] + parts[2];
  if (light == 0) return all_low;
  const uint32_t shared = light > kMostLight ? light : kMostLight;
  return (struct LedColor){.red = (uint8_t)(parts[0] * kMostLight / shared),
                           .green = (uint8_t)(parts[1] * kMostLight / shared),
                           .blue = (uint8_t)(parts[2] * kMostLight / shared)};
}

struct LedBreath led_next_breath(struct LedBreath breath, bool capturing) {
  if (!capturing) return (struct LedBreath){.level = LED_BREATH_STEPS / 2, .falling = false};
  if (breath.level == 0) breath.falling = false;
  if (breath.level >= LED_BREATH_STEPS) breath.falling = true;
  breath.level = (uint8_t)(breath.falling ? breath.level - 1 : breath.level + 1);
  return breath;
}

static uint8_t dimmed(uint8_t part, uint32_t share) { return (uint8_t)(part * share / (100u * LED_BREATH_STEPS)); }

struct LedColor led_dimmed(struct LedColor color, struct LedBreath breath, uint32_t brightness_percent) {
  const uint32_t share = breath.level * brightness_percent;
  return (struct LedColor){
      .red = dimmed(color.red, share), .green = dimmed(color.green, share), .blue = dimmed(color.blue, share)};
}

uint32_t led_period_ticks(uint32_t ticks_per_microsecond) { return ticks_per_microsecond * 5u / 4u; }

void led_waveform(struct LedColor color, uint32_t ticks_per_microsecond, uint16_t* waveform) {
  const uint16_t zero = (uint16_t)(ticks_per_microsecond * 2u / 5u);
  const uint16_t one = (uint16_t)(ticks_per_microsecond * 9u / 10u);
  const uint32_t bits = ((uint32_t)color.green << 16) | ((uint32_t)color.red << 8) | color.blue;
  for (uint32_t bit = 0; bit < LED_BITS; ++bit) {
    waveform[bit] = (bits >> (LED_BITS - 1u - bit) & 1u) != 0 ? one : zero;
  }
  waveform[LED_BITS] = 0;
}
