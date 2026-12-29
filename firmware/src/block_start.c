/*
 * SPDX-License-Identifier: MIT
 */
#include "block_start.h"

enum { kSlowestInPlaceMegahertz = 16u, kBlocksUntilStartsAreRight = 2u };

bool block_starts_come_late(uint32_t clock_megahertz, uint32_t divider) {
  return clock_megahertz < kSlowestInPlaceMegahertz * divider;
}

static uint32_t at_least_zero(uint32_t value, uint32_t subtrahend) {
  return value > subtrahend ? value - subtrahend : 0;
}

uint32_t blocks_left_out(bool starts_come_late) { return starts_come_late ? kBlocksUntilStartsAreRight : 0; }

uint32_t blocks_to_send(uint32_t finished_blocks, bool starts_come_late) {
  const uint32_t waiting_for_start = starts_come_late ? 1 : 0;
  return at_least_zero(finished_blocks, blocks_left_out(starts_come_late) + waiting_for_start);
}

uint32_t blocks_in_use(uint32_t finished_blocks, uint32_t sent_blocks, bool starts_come_late) {
  return at_least_zero(finished_blocks - sent_blocks, blocks_left_out(starts_come_late));
}

void put_starts_back(volatile uint32_t* ring, uint32_t block_words, uint32_t ring_blocks, uint32_t finished_before,
                     uint32_t newly_finished) {
  for (uint32_t block = finished_before; block != finished_before + newly_finished; ++block) {
    if (block == 0) continue;
    volatile uint32_t* const belongs_to = ring + (block - 1) % ring_blocks * block_words;
    const volatile uint32_t* const came_with = ring + block % ring_blocks * block_words;
    for (uint32_t word = 0; word < BLOCK_START_WORDS; ++word) {
      belongs_to[word] = came_with[word];
    }
  }
}
