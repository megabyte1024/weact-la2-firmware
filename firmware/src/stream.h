/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_STREAM_H
#define WEACT_LA2_STREAM_H

#include <stdbool.h>
#include <stdint.h>

#include "own_firmware_protocol.h"
#include "sampler.h"

#define STREAM_RING_ADDRESS 0x20100000u
#define STREAM_RING_BYTES 0x78000u

struct StreamSettings {
  enum StreamSource source;
  uint32_t packets_per_block;
  struct SamplerSettings sampler;
};

struct StreamCounters {
  uint32_t blocks_queued;
  uint32_t blocks_sent;
  uint32_t times_all_chains_idle;
  uint32_t longest_poll_ticks;
  uint32_t blocks_sampled;
  uint32_t most_blocks_waiting;
  enum StreamEnd end_reason;
  uint32_t most_ticks_late;
};

bool stream_start(const struct StreamSettings* settings);
void stream_stop(void);
void stream_pump(void);
bool stream_is_running(void);
const struct StreamCounters* stream_counters(void);

#endif
