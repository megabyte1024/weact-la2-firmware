/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_CHIP_H
#define WEACT_LA2_CHIP_H

#include <stdint.h>

#ifdef __cplusplus
#define NO_RETURN [[noreturn]]
#else
#define NO_RETURN _Noreturn
#endif

struct ClockProfile {
  uint8_t pll_multiplier_code;
  uint8_t core_prescaler_code;
  uint8_t bus_prescaler_code;
  uint8_t bus_megahertz;
};

enum NextBoot {
  kBootBootloader = 0x69617021u,
  kBootSlot0 = 0x736C7400u,
  kBootSlot1 = 0x736C7401u,
  kBootSlot2 = 0x736C7402u,
};

void set_up_board_power(void);
void reset_clocks(void);
void apply_clock_profile(const struct ClockProfile* profile);

uint32_t clocks_per_tick(void);
uint32_t clock_megahertz(void);

void raise_core_voltage(void);
void restore_core_voltage(void);

void start_ticks(void);
uint32_t ticks(void);
void wait_ticks(uint32_t count);

void start_watchdog(void);
void feed_watchdog(void);

void request_after_reset(enum NextBoot next);
NO_RETURN void restart_into(enum NextBoot next);

#endif
