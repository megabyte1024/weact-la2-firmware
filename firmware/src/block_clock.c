/*
 * SPDX-License-Identifier: MIT
 */
#include "block_clock.h"

enum { kBlocksPerWindow = 16, kBlocksUntilStandstill = 4 };

struct BlockClock block_clock_started(uint32_t now, uint32_t block_ticks) {
  return (struct BlockClock){.block_ticks = block_ticks, .next_due = now + block_ticks, .least_late_in_window = INT32_MAX};
}

bool block_clock_on_time(struct BlockClock* clock, uint32_t now, uint32_t finished_blocks) {
  if (finished_blocks == 0) return (int32_t)(now - clock->next_due) < (int32_t)(kBlocksUntilStandstill * clock->block_ticks);

  clock->next_due += finished_blocks * clock->block_ticks;
  const int32_t late = (int32_t)(now - (clock->next_due - clock->block_ticks));
  if (late < clock->least_late_in_window) clock->least_late_in_window = late;
  clock->blocks_in_window += finished_blocks;
  if (clock->blocks_in_window < kBlocksPerWindow) return true;

  const int32_t least_late = clock->least_late_in_window;
  if (least_late > clock->most_ticks_late) clock->most_ticks_late = least_late;
  clock->blocks_in_window = 0;
  clock->least_late_in_window = INT32_MAX;
  return least_late < (int32_t)(clock->block_ticks / 2);
}
