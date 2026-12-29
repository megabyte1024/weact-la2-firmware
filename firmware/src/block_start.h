/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_BLOCK_START_H
#define WEACT_LA2_BLOCK_START_H

#include <stdbool.h>
#include <stdint.h>

#define BLOCK_START_WORDS 8u

bool block_starts_come_late(uint32_t clock_megahertz, uint32_t divider);

uint32_t blocks_left_out(bool starts_come_late);

uint32_t blocks_to_send(uint32_t finished_blocks, bool starts_come_late);

uint32_t blocks_in_use(uint32_t finished_blocks, uint32_t sent_blocks, bool starts_come_late);

void put_starts_back(volatile uint32_t* ring, uint32_t block_words, uint32_t ring_blocks, uint32_t finished_before,
                     uint32_t newly_finished);

#endif
