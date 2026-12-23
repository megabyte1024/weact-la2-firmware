/*
 * SPDX-License-Identifier: MIT
 */
#include "led.h"

#include "chip.h"
#include "led_pattern.h"
#include "registers.h"
#include "sampler.h"

#define TIMER5(offset) REG16(0x40000C00u + (offset))
#define TIMER_CONTROL TIMER5(0x00u)
#define TIMER_DMA_ENABLE TIMER5(0x0Cu)
#define TIMER_OUTPUT_MODE TIMER5(0x18u)
#define TIMER_OUTPUT_ENABLE TIMER5(0x20u)
#define TIMER_COUNT TIMER5(0x24u)
#define TIMER_LAST_TICK TIMER5(0x2Cu)
#define TIMER_ACTIVE_TICKS TIMER5(0x38u)
#define TIMER_ACTIVE_TICKS_ADDRESS (0x40000C00u + 0x38u)

#define DMA_CONTROL REG32(0x40020058u)
#define DMA_COUNT REG32(0x4002005Cu)
#define DMA_PERIPHERAL REG32(0x40020060u)
#define DMA_MEMORY REG32(0x40020064u)
#define DMA_REQUESTS_5_TO_8 REG32(0x40020804u)
#define PORT_C_FUNCTIONS_LOW REG32(0x40010014u)

enum : uint32_t { kDefaultPercent = 20u, kLedPin = 2u };

static uint16_t waveform[LED_WAVEFORM_ENTRIES];

static struct {
  uint32_t ticks_per_microsecond;
  uint32_t brightness_percent;
  uint32_t last_step;
  struct LedBreath breath;
} state;

static void send(struct LedColor color) {
  constexpr uint32_t enabled = 1u << 0;
  constexpr uint32_t to_peripheral = 1u << 4;
  constexpr uint32_t next_memory_address = 1u << 7;
  constexpr uint32_t half_words = (1u << 8) | (1u << 10);
  constexpr uint32_t setup = to_peripheral | next_memory_address | half_words;
  constexpr uint16_t preload_period = 1u << 7;
  constexpr uint16_t running = 1u << 0;
  // WHY: Start DMA with the timer stopped: started right at the end of a period, it sends the first bit twice.
  TIMER_CONTROL = preload_period;
  TIMER_COUNT = 0;
  DMA_CONTROL = setup;
  led_waveform(color, state.ticks_per_microsecond, waveform);
  memory_fence();
  TIMER_LAST_TICK = (uint16_t)(led_period_ticks(state.ticks_per_microsecond) - 1u);
  DMA_PERIPHERAL = TIMER_ACTIVE_TICKS_ADDRESS;
  DMA_MEMORY = (uint32_t)(uintptr_t)waveform;
  DMA_COUNT = LED_WAVEFORM_ENTRIES;
  DMA_CONTROL = setup | enabled;
  TIMER_CONTROL = preload_period | running;
}

void led_start(uint32_t bus_ticks_per_microsecond) {
  state = (typeof(state)){.ticks_per_microsecond = bus_ticks_per_microsecond,
                          .brightness_percent = kDefaultPercent,
                          .last_step = ticks()};
  RCC_HB_ENABLE |= kDma1Clock;
  RCC_HB1_ENABLE |= kTimer5Clock;

  constexpr uint16_t channel2_pwm_with_preload = (6u << 12) | (1u << 11);
  constexpr uint16_t channel2_on_active_low = (1u << 4) | (1u << 5);
  constexpr uint16_t request_at_update = 1u << 8;
  TIMER_ACTIVE_TICKS = 0;
  TIMER_LAST_TICK = (uint16_t)(led_period_ticks(bus_ticks_per_microsecond) - 1u);
  TIMER_OUTPUT_MODE = channel2_pwm_with_preload;
  // WHY: Active low, as in WeAct's example for this board, although the data input of a WS2812 is active high.
  TIMER_OUTPUT_ENABLE = channel2_on_active_low;
  TIMER_DMA_ENABLE = request_at_update;

  constexpr uint32_t timer5_update = 29u;
  DMA_REQUESTS_5_TO_8 = (DMA_REQUESTS_5_TO_8 & ~0x7Fu) | timer5_update;

  constexpr uint32_t timer5_function = 2u;
  constexpr uint32_t fast_function_output = 0xBu;
  PORT_C_FUNCTIONS_LOW = (PORT_C_FUNCTIONS_LOW & ~(0xFu << (4 * kLedPin))) | (timer5_function << (4 * kLedPin));
  PORT_CONFIG(kPortC, kLedPin) =
      (PORT_CONFIG(kPortC, kLedPin) & ~(0xFu << (4 * kLedPin))) | (fast_function_output << (4 * kLedPin));
}

void led_set_bus_ticks_per_microsecond(uint32_t bus_ticks_per_microsecond) {
  state.ticks_per_microsecond = bus_ticks_per_microsecond;
}

void led_set_brightness(uint32_t percent) { state.brightness_percent = percent; }

void led_poll(bool capturing) {
  const uint32_t now = ticks();
  if (now - state.last_step < LED_STEP_MILLISECONDS * 1000u * state.ticks_per_microsecond) return;
  state.last_step = now;
  state.breath = led_next_breath(state.breath, capturing);
  send(led_dimmed(led_color_of_inputs(sampler_read_inputs()), state.breath, state.brightness_percent));
}
