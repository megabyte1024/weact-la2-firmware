/*
 * SPDX-License-Identifier: MIT
 */
#include "stream.h"

#include "block_clock.h"
#include "block_start.h"
#include "chip.h"
#include "registers.h"
#include "usb_link.h"

enum { kPacketBytes = 1024u, kMostPacketsPerBlock = 60u };

static struct StreamState {
  struct StreamSettings settings;
  uint32_t block_bytes;
  uint32_t ring_blocks;
  uint32_t ring_index;
  uint32_t usb_resets;
  uint32_t last_poll;
  struct BlockClock block_clock;
  bool block_starts_come_late;
  bool sampling_ended;
  bool end_marker_queued;
  struct StreamCounters counters;
} state;

static void begin_sampler(void) {
  state.settings.packets_per_block = SAMPLER_BLOCK_BYTES / kPacketBytes;
  state.block_bytes = SAMPLER_BLOCK_BYTES;
  state.ring_blocks = SAMPLER_RING_BLOCKS;
  state.block_starts_come_late = sampler_block_starts_come_late(&state.settings.sampler);
  state.ring_index = blocks_left_out(state.block_starts_come_late);
  sampler_start(&state.settings.sampler, STREAM_RING_ADDRESS);
  state.block_clock = block_clock_started(ticks(), sampler_block_ticks(&state.settings.sampler));
}

static bool block_is_ready(void) {
  return state.settings.source != kSourceSampler ||
         state.counters.blocks_queued != blocks_to_send(state.counters.blocks_sampled, state.block_starts_come_late);
}

static enum StreamEnd collect_blocks(void) {
  const uint32_t finished = sampler_collect_finished_blocks();
  const bool on_time = state.block_clock.block_ticks == 0 || block_clock_on_time(&state.block_clock, ticks(), finished);
  state.counters.most_ticks_late = (uint32_t)state.block_clock.most_ticks_late;
  if (state.block_starts_come_late) {
    put_starts_back((volatile uint32_t*)STREAM_RING_ADDRESS, state.block_bytes / 4, state.ring_blocks,
                    state.counters.blocks_sampled, finished);
    memory_fence();
  }
  state.counters.blocks_sampled += finished;
  const uint32_t waiting =
      blocks_in_use(state.counters.blocks_sampled, state.counters.blocks_sent, state.block_starts_come_late);
  if (waiting > state.counters.most_blocks_waiting) state.counters.most_blocks_waiting = waiting;
  if (waiting >= state.ring_blocks - 1) return kEndRingFull;
  return on_time ? kEndNone : kEndSamplesLost;
}

static void fill_ring(void) {
  for (uint32_t block = 0; block < state.ring_blocks; ++block) {
    for (uint32_t word = 0; word < state.block_bytes / 4; ++word) {
      REG32(STREAM_RING_ADDRESS + block * state.block_bytes + 4 * word) = (block << 16) | word;
    }
  }
}

static void queue_block(void) {
  const uint32_t address = STREAM_RING_ADDRESS + state.ring_index * state.block_bytes;
  if (state.settings.source == kSourceNumbered) REG32(address) = state.counters.blocks_queued;
  usb()->queue_stream_block(address, state.block_bytes);
  ++state.counters.blocks_queued;
  state.ring_index = state.ring_index + 1 == state.ring_blocks ? 0 : state.ring_index + 1;
}

bool stream_start(const struct StreamSettings* settings) {
  if (settings->packets_per_block == 0 || settings->packets_per_block > kMostPacketsPerBlock) return false;
  stream_stop();
  const uint32_t block_bytes = settings->packets_per_block * kPacketBytes;
  state = (struct StreamState){.settings = *settings,
                               .block_bytes = block_bytes,
                               .ring_blocks = STREAM_RING_BYTES / block_bytes,
                               .usb_resets = usb_stream_resets()};
  if (settings->source == kSourceSampler) {
    begin_sampler();
  } else {
    fill_ring();
  }
  state.last_poll = ticks();
  return true;
}

void stream_stop(void) {
  if (state.settings.source == kSourceOff) return;
  state.settings.source = kSourceOff;
  sampler_stop();
  usb()->clear_stream();
}

void stream_pump(void) {
  if (state.settings.source == kSourceOff) return;
  const uint32_t now = ticks();
  if (now - state.last_poll > state.counters.longest_poll_ticks) {
    state.counters.longest_poll_ticks = now - state.last_poll;
  }
  state.last_poll = now;
  if (usb_stream_resets() != state.usb_resets) {
    state.settings.source = kSourceOff;
    sampler_stop();
    return;
  }

  state.counters.blocks_sent = usb()->stream_blocks_finished();
  if (state.counters.blocks_sent == state.counters.blocks_queued && state.counters.blocks_queued != 0) {
    ++state.counters.times_all_chains_idle;
  }
  if (state.settings.source == kSourceSampler && !state.sampling_ended) {
    state.counters.end_reason = collect_blocks();
    if (state.counters.end_reason != kEndNone) {
      sampler_stop();
      state.sampling_ended = true;
    }
  }
  while (block_is_ready() && state.counters.blocks_queued - state.counters.blocks_sent < USB_STREAM_BLOCKS_QUEUED) {
    queue_block();
  }
  if (state.sampling_ended && !state.end_marker_queued &&
      state.counters.blocks_sent == blocks_to_send(state.counters.blocks_sampled, state.block_starts_come_late)) {
    state.end_marker_queued = true;
    usb()->queue_stream_end();
  }
}

bool stream_is_running(void) { return state.settings.source != kSourceOff; }

const struct StreamCounters* stream_counters(void) { return &state.counters; }
