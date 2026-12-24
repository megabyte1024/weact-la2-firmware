/*
 * SPDX-License-Identifier: MIT
 */
#include "commands.h"

#include <stdalign.h>
#include <stddef.h>
#include <string.h>

#include "chip.h"
#include "led.h"
#include "own_firmware_protocol.h"
#include "registers.h"
#include "sampler.h"
#include "stream.h"
#include "usb3_device.h"
#include "usb_link.h"

enum { kFirmwareVersion = 7u, kReplyBytes = 512u, kMostWords = 100u };

struct Arguments {
  const uint8_t* data;
  uint32_t size;
};

struct Reply {
  alignas(4) uint8_t bytes[kReplyBytes];
  uint32_t size;
};

static void add_word(struct Reply* reply, uint32_t word) {
  memcpy(reply->bytes + reply->size, &word, sizeof word);
  reply->size += sizeof word;
}

static uint32_t word_at(const uint8_t* bytes) {
  uint32_t word;
  memcpy(&word, bytes, sizeof word);
  return word;
}

static enum CommandResult set_clock(struct Arguments arguments) {
  if (arguments.size < 4) return kResultBadArgument;
  const struct ClockProfile profile = {arguments.data[0], arguments.data[1], arguments.data[2]};
  const uint32_t bus_megahertz = arguments.data[3];
  if (profile.pll_multiplier_code > 31 || profile.core_prescaler_code > 15 || profile.bus_prescaler_code > 2 ||
      bus_megahertz < 25 || bus_megahertz > 200) {
    return kResultBadArgument;
  }
  apply_clock_profile(&profile);
  usb_set_bus_ticks_per_microsecond(bus_megahertz);
  led_set_bus_ticks_per_microsecond(bus_megahertz);
  return kResultDone;
}

static enum CommandResult start_stream(struct Arguments arguments) {
  if (arguments.size < 2 || arguments.data[0] > kSourceSampler) return kResultBadArgument;
  struct StreamSettings settings = {.source = (enum StreamSource)arguments.data[0],
                                    .packets_per_block = arguments.data[1]};
  if (settings.source == kSourceSampler) {
    if (arguments.size < 5 || arguments.data[3] > 3 || arguments.data[4] < 1 || arguments.data[4] > 64) {
      return kResultBadArgument;
    }
    settings.sampler = (struct SamplerSettings){.sixteen_channels = arguments.data[2] == 16,
                                                .clock_source = (enum SamplerClock)arguments.data[3],
                                                .clock_divider = arguments.data[4]};
  }
  return stream_start(&settings) ? kResultDone : kResultBadArgument;
}

static enum CommandResult read_words(struct Arguments arguments, struct Reply* reply) {
  if (arguments.size < 8) return kResultBadArgument;
  const uint32_t address = word_at(arguments.data);
  const uint32_t count = word_at(arguments.data + 4);
  if (count > kMostWords || address % 4 != 0) return kResultBadArgument;
  for (uint32_t i = 0; i < count; ++i) {
    add_word(reply, REG32(address + 4 * i));
  }
  return kResultDone;
}

static enum CommandResult write_word(struct Arguments arguments) {
  if (arguments.size < 8) return kResultBadArgument;
  const uint32_t address = word_at(arguments.data);
  const uint32_t flash_controller = 0x40022000u;
  if (address % 4 != 0 || address < 0x20000000u || (address & ~0xFFFu) == flash_controller) return kResultBadArgument;
  REG32(address) = word_at(arguments.data + 4);
  return kResultDone;
}

static enum CommandResult set_input_level(struct Arguments arguments) {
  if (arguments.size == 0 || arguments.data[0] > SAMPLER_HIGHEST_LEVEL) return kResultBadArgument;
  sampler_set_input_level(arguments.data[0]);
  return kResultDone;
}

static enum CommandResult set_led_brightness(struct Arguments arguments) {
  if (arguments.size == 0 || arguments.data[0] > LED_BRIGHTEST_PERCENT) return kResultBadArgument;
  led_set_brightness(arguments.data[0]);
  return kResultDone;
}

static void restart(uint8_t target) {
  static const enum NextBoot targets[] = {kBootBootloader, kBootSlot0, kBootSlot1, kBootSlot2};
  if (target < sizeof targets / sizeof targets[0]) restart_into(targets[target]);
}

static void add_counters(struct Reply* reply) {
  const struct StreamCounters* counters = stream_counters();
  add_word(reply, counters->blocks_queued);
  add_word(reply, counters->blocks_sent);
  add_word(reply, counters->times_all_chains_idle);
  add_word(reply, counters->longest_poll_ticks);
  add_word(reply, usb3_link_recoveries());
  add_word(reply, counters->blocks_sampled);
  add_word(reply, counters->most_blocks_waiting);
  add_word(reply, counters->overflowed);
  add_word(reply, sampler_short_blocks());
  add_word(reply, sampler_early_events());
}

void on_command(const uint8_t* command, uint32_t bytes) {
  if (bytes < 2) return;
  static struct Reply reply;
  reply.size = kCommandHeaderBytes;
  const bool has_arguments = bytes > kCommandHeaderBytes;
  const struct Arguments arguments = {has_arguments ? command + kCommandHeaderBytes : NULL,
                                      has_arguments ? bytes - kCommandHeaderBytes : 0};
  enum CommandResult result = kResultDone;
  switch (command[0]) {
    case kCommandInfo:
      add_word(&reply, kFirmwareVersion);
      add_word(&reply, STREAM_RING_BYTES);
      add_word(&reply, usb3_link_recoveries());
      break;
    case kCommandSetClock: result = set_clock(arguments); break;
    case kCommandStartStream: result = start_stream(arguments); break;
    case kCommandStopStream: stream_stop(); break;
    case kCommandCounters: add_counters(&reply); break;
    case kCommandReadWords: result = read_words(arguments, &reply); break;
    case kCommandWriteWord: result = write_word(arguments); break;
    case kCommandSetInputLevel: result = set_input_level(arguments); break;
    case kCommandSetLedBrightness: result = set_led_brightness(arguments); break;
    case kCommandRestart: restart(command[1]); break;
    default: result = kResultBadCommand; break;
  }
  reply.bytes[0] = command[0];
  reply.bytes[1] = command[1];
  reply.bytes[2] = result;
  reply.bytes[3] = 0;
  usb()->send_reply(reply.bytes, reply.size);
}
