/*
 * SPDX-License-Identifier: MIT
 */
#include "chip.h"

#include "registers.h"

#define RESTART_REQUEST REG32(0x2017FFF0u)

static void wait_for(const volatile uint32_t* address, uint32_t mask, uint32_t expected) {
  while ((*address & mask) != expected) {
  }
}

static void run_from_internal_oscillator(void) {
  RCC_CONTROL |= kHsiOn;
  wait_for(&RCC_CONTROL, kHsiReady, kHsiReady);
  RCC_CONFIG0 &= ~kSystemClockSwitch;
  wait_for(&RCC_CONFIG0, kSystemClockStatus, 0);
}

void set_up_board_power(void) {
  constexpr uint32_t afio_clock = 1u << 0;
  RCC_HB2_ENABLE |= afio_clock;
  constexpr uint32_t debug_pins_disabled = 4u << 24;
  AFIO_CONFIG1 = (AFIO_CONFIG1 & 0xF0FFFFFFu) | debug_pins_disabled;

  RCC_HB1_ENABLE |= kSwpmiClock | kPowerClock;
  SWPMI_OPTIONS |= 1u;

  constexpr uint32_t core_supply_fields = (7u << 4) | (7u << 14) | (7u << 17);
  constexpr uint32_t core_supplied_by_board = (1u << 4) | (1u << 14) | (1u << 17);
  SYSTEM_CONFIG0 = (SYSTEM_CONFIG0 & ~core_supply_fields) | core_supplied_by_board;

  constexpr uint32_t io_supply_controlled_by_software = 0x0200u;
  constexpr uint32_t io_supply_fields = 0x1C00u;
  constexpr uint32_t io_supplied_by_board = 0x1400u;
  POWER_CONTROL |= io_supply_controlled_by_software;
  POWER_CONTROL &= ~io_supply_fields;
  POWER_CONTROL |= io_supplied_by_board;
}

void reset_clocks(void) {
  for (uint32_t bank = 0; bank < 8; ++bank) {
    INTERRUPT_DISABLE(bank) = 0xFFFFFFFFu;
  }
  run_from_internal_oscillator();
  RCC_CONFIG0 &= 0x301C0000u;
  RCC_PLL_CONFIG &= ~kSystemPllGate;
  RCC_CONTROL &= 0x6AA2FFFFu;
  RCC_PLL_CONFIG = (RCC_PLL_CONFIG & 0x0FFFC000u) | 4u;
  RCC_INTERRUPT = 0x00FF0000u;
  RCC_UHSIF_CLOCK &= 0x0C600000u;
  RCC_PLL_CONFIG2 = (RCC_PLL_CONFIG2 & 0xFFF0E080u) | 0x00080020u;

  RCC_CONTROL |= kHseOn;
  wait_for(&RCC_CONTROL, kHseReady, kHseReady);
}

void apply_clock_profile(const struct ClockProfile* profile) {
  run_from_internal_oscillator();
  RCC_PLL_CONFIG &= ~kSystemPllGate;
  RCC_CONTROL &= ~kPllOn;
  wait_for(&RCC_CONTROL, kPllReady, 0);

  RCC_PLL_CONFIG = kPllSourceHse | profile->pll_multiplier_code;
  RCC_CONTROL |= kPllOn;
  wait_for(&RCC_CONTROL, kPllReady, kPllReady);

  constexpr uint32_t prescaler_fields = (0xFu << kCorePrescalerShift) | (3u << kBusPrescalerShift);
  RCC_CONFIG0 = (RCC_CONFIG0 & ~prescaler_fields) |
                ((uint32_t)profile->core_prescaler_code << kCorePrescalerShift) |
                ((uint32_t)profile->bus_prescaler_code << kBusPrescalerShift);

  constexpr uint32_t flash_at_half_bus_clock = 1u;
  FLASH_CONTROL = (FLASH_CONTROL & ~3u) | flash_at_half_bus_clock;

  RCC_PLL_CONFIG |= kSystemPllGate;
  constexpr uint32_t switch_to_pll = 2u;
  RCC_CONFIG0 |= switch_to_pll;
  wait_for(&RCC_CONFIG0, kSystemClockStatus, kSystemClockIsPll);
}

void start_ticks(void) {
  SYSTICK_CONTROL = 0;
  SYSTICK_COMPARE_LOW = 0xFFFFFFFFu;
  SYSTICK_COMPARE_HIGH = 0xFFFFFFFFu;
  SYSTICK_COUNT_LOW = 0;
  SYSTICK_COUNT_HIGH = 0;
  constexpr uint32_t enabled_at_bus_clock = (1u << 0) | (1u << 2);
  SYSTICK_CONTROL = enabled_at_bus_clock;
}

uint32_t ticks(void) { return SYSTICK_COUNT_LOW; }

void wait_ticks(uint32_t count) {
  const uint32_t start = ticks();
  while (ticks() - start < count) {
  }
}

void start_watchdog(void) {
  constexpr uint32_t unlock = 0x5555u;
  constexpr uint32_t divided_by_256 = 6u;
  constexpr uint32_t longest_reload = 0xFFFu;
  constexpr uint32_t start = 0xCCCCu;
  WATCHDOG_KEY = unlock;
  WATCHDOG_PRESCALER = divided_by_256;
  WATCHDOG_KEY = unlock;
  WATCHDOG_RELOAD = longest_reload;
  WATCHDOG_KEY = start;
}

void feed_watchdog(void) { WATCHDOG_KEY = 0xAAAAu; }

void request_after_reset(enum NextBoot next) { RESTART_REQUEST = next; }

void restart_into(enum NextBoot next) {
  request_after_reset(next);
  memory_fence();
  constexpr uint32_t reset_key = 0xBEEF0000u;
  constexpr uint32_t reset_system = 1u << 7;
  INTERRUPT_RESET_CONTROL = reset_key | reset_system;
  for (;;) {
  }
}
