/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_BLOCK_CLOCK_H
#define WEACT_LA2_BLOCK_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

struct BlockClock {
  uint32_t block_ticks;
  uint32_t next_due;
  uint32_t blocks_in_window;
  int32_t least_late_in_window;
  int32_t most_ticks_late;
};

struct BlockClock block_clock_started(uint32_t now, uint32_t block_ticks);

bool block_clock_on_time(struct BlockClock* clock, uint32_t now, uint32_t finished_blocks);

#endif
