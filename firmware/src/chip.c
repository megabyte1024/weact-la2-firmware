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

enum CoreVoltage { kSuppliedByBoard = 1, kRated = 3, kRaised = 5 };

static enum CoreVoltage core_voltage;

static void set_core_voltage(enum CoreVoltage voltage) {
  const uint32_t field_shift = 4u;
  SYSTEM_CONFIG0 = (SYSTEM_CONFIG0 & ~(7u << field_shift)) | (uint32_t)voltage << field_shift;
  core_voltage = voltage;
}

void set_up_board_power(void) {
  const uint32_t afio_clock = 1u << 0;
  RCC_HB2_ENABLE |= afio_clock;
  const uint32_t debug_pins_disabled = 4u << 24;
  AFIO_CONFIG1 = (AFIO_CONFIG1 & 0xF0FFFFFFu) | debug_pins_disabled;

  RCC_HB1_ENABLE |= kSwpmiClock | kPowerClock;
  SWPMI_OPTIONS |= 1u;

  set_core_voltage(kSuppliedByBoard);
  const uint32_t other_supply_fields = (7u << 14) | (7u << 17);
  const uint32_t others_supplied_by_board = (1u << 14) | (1u << 17);
  SYSTEM_CONFIG0 = (SYSTEM_CONFIG0 & ~other_supply_fields) | others_supplied_by_board;

  const uint32_t io_supply_controlled_by_software = 0x0200u;
  const uint32_t io_supply_fields = 0x1C00u;
  const uint32_t io_supplied_by_board = 0x1400u;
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

static uint32_t clocks_in_tick = 1;
static uint32_t megahertz = 0;

uint32_t clocks_per_tick(void) { return clocks_in_tick; }

uint32_t clock_megahertz(void) { return megahertz; }

void apply_clock_profile(const struct ClockProfile* profile) {
  const uint32_t first_dividing_code = 8u;
  const uint32_t core_divider =
      profile->core_prescaler_code < first_dividing_code ? 1u : 2u << (profile->core_prescaler_code - first_dividing_code);
  clocks_in_tick = core_divider << profile->bus_prescaler_code;
  megahertz = clocks_in_tick * profile->bus_megahertz;

  run_from_internal_oscillator();
  RCC_PLL_CONFIG &= ~kSystemPllGate;
  RCC_CONTROL &= ~kPllOn;
  wait_for(&RCC_CONTROL, kPllReady, 0);

  RCC_PLL_CONFIG = kPllSourceHse | profile->pll_multiplier_code;
  RCC_CONTROL |= kPllOn;
  wait_for(&RCC_CONTROL, kPllReady, kPllReady);

  const uint32_t prescaler_fields = (0xFu << kCorePrescalerShift) | (3u << kBusPrescalerShift);
  RCC_CONFIG0 = (RCC_CONFIG0 & ~prescaler_fields) |
                ((uint32_t)profile->core_prescaler_code << kCorePrescalerShift) |
                ((uint32_t)profile->bus_prescaler_code << kBusPrescalerShift);

  const uint32_t flash_at_half_bus_clock = 1u;
  FLASH_CONTROL = (FLASH_CONTROL & ~3u) | flash_at_half_bus_clock;

  RCC_PLL_CONFIG |= kSystemPllGate;
  const uint32_t switch_to_pll = 2u;
  RCC_CONFIG0 |= switch_to_pll;
  wait_for(&RCC_CONFIG0, kSystemClockStatus, kSystemClockIsPll);
}

static void wait_until_voltage_settles(void) {
  const uint32_t microseconds = 1000u;
  wait_ticks(clock_megahertz() / clocks_per_tick() * microseconds);
}

void raise_core_voltage(void) {
  set_core_voltage(kRaised);
  wait_until_voltage_settles();
}

static void keep_voltage_up_while_supply_of_board_takes_over(void) {
  set_core_voltage(kRated);
  wait_until_voltage_settles();
}

void restore_core_voltage(void) {
  if (core_voltage != kRaised) return;
  keep_voltage_up_while_supply_of_board_takes_over();
  set_core_voltage(kSuppliedByBoard);
}

void start_ticks(void) {
  SYSTICK_CONTROL = 0;
  SYSTICK_COMPARE_LOW = 0xFFFFFFFFu;
  SYSTICK_COMPARE_HIGH = 0xFFFFFFFFu;
  SYSTICK_COUNT_LOW = 0;
  SYSTICK_COUNT_HIGH = 0;
  const uint32_t enabled_at_bus_clock = (1u << 0) | (1u << 2);
  SYSTICK_CONTROL = enabled_at_bus_clock;
}

uint32_t ticks(void) { return SYSTICK_COUNT_LOW; }

void wait_ticks(uint32_t count) {
  const uint32_t start = ticks();
  while (ticks() - start < count) {
  }
}

void start_watchdog(void) {
  const uint32_t unlock = 0x5555u;
  const uint32_t divided_by_256 = 6u;
  const uint32_t longest_reload = 0xFFFu;
  const uint32_t start = 0xCCCCu;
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
  const uint32_t reset_key = 0xBEEF0000u;
  const uint32_t reset_system = 1u << 7;
  INTERRUPT_RESET_CONTROL = reset_key | reset_system;
  for (;;) {
  }
}
