/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_SAMPLER_H
#define WEACT_LA2_SAMPLER_H

#include <stdbool.h>
#include <stdint.h>

#define SAMPLER_BLOCK_BYTES 0x4000u
#define SAMPLER_RING_BLOCKS 28u
#define SAMPLER_HIGHEST_LEVEL 33u

enum SamplerClock { kClockSystem = 0, kClockPll = 1, kClockUsbHsPll480 = 2, kClockEthPll500 = 3 };

struct SamplerSettings {
  bool sixteen_channels;
  enum SamplerClock clock_source;
  uint32_t clock_divider;
};

void sampler_set_up_inputs(void);
uint32_t sampler_read_inputs(void);
void sampler_set_input_level(uint32_t tenths_of_volt);

void sampler_start(const struct SamplerSettings* settings, uint32_t ring_address);
void sampler_stop(void);
uint32_t sampler_collect_finished_blocks(void);
bool sampler_block_starts_come_late(const struct SamplerSettings* settings);
uint32_t sampler_block_ticks(const struct SamplerSettings* settings);

#endif
