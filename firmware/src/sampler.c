/*
 * SPDX-License-Identifier: MIT
 */
#include "sampler.h"

#include <stdalign.h>

#include "block_start.h"
#include "chip.h"
#include "registers.h"

enum {
  kLines = 2u,
  kSockets = 32u,
  kFirstSocket = 4u,

  kGeneralRegisters = 76u,
  kSixteenBits = 0x100067u,
  kEightBits = 0x100063u,

  kDescriptorNumberMask = 0xFFFFu,

  kFastestAtBoardVoltage = 380u,
};
static const uint32_t kSocketOn = 1u << 31;

#define UHSIF(offset) REG32(0x40038000u + (offset))
#define UHSIF_BUS_WIDTH UHSIF(0x04u)
#define UHSIF_LINE_CONTROL(line) UHSIF(0xFCu + 4u * (line))
#define UHSIF_RUN UHSIF(0x118u)
#define UHSIF_RUN2 UHSIF(0x11Cu)
#define UHSIF_WAVEFORM_START UHSIF(0x180u)
#define UHSIF_WAVEFORM_STEPS UHSIF(0x184u)
#define UHSIF_WAVEFORM(state, word) UHSIF(0x2000u + 16u * (state) + 4u * (word))
#define UHSIF_WAVEFORM_HIGH(state, word) UHSIF(0x3000u + 16u * (state) + 4u * (word))

#define SOCKET_DESCRIPTOR(socket) UHSIF(0x1000u + 0x40u * (socket))
#define SOCKET_SIZE(socket) UHSIF(0x1004u + 0x40u * (socket))
#define SOCKET_COUNT(socket) UHSIF(0x1008u + 0x40u * (socket))
#define SOCKET_CONTROL(socket) UHSIF(0x100Cu + 0x40u * (socket))
#define SOCKET_EVENT_MASK(socket) UHSIF(0x1014u + 0x40u * (socket))

struct Descriptor {
  uint32_t buffer;
  uint32_t reserved;
  uint32_t next;
  uint32_t size;
  uint32_t unused[4];
};

static alignas(32) struct Descriptor descriptors[SAMPLER_RING_BLOCKS];

static struct SamplerState {
  bool running;
  uint32_t next_block;
} state;

static const struct {
  uint16_t offset;
  uint32_t value;
} general_setup[] = {
    {0x00, 0x80008130}, {0x0C, 0x46},        {0x18, 0x7800},      {0x1C, 0x82},        {0x20, 0x782},
    {0x28, 0xFFFF},     {0x74, 0x6},         {0x7C, 0xFFFF},      {0x80, 0x10A},       {0x88, 0xFFFF},
    {0x90, 0xFFFF},     {0x94, 0x10A},       {0x9C, 0xFFFF},      {0xFC, 0x80010400},  {0x100, 0x80010401},
    {0x104, 0x80010402}, {0x108, 0x80010403}, {0x12C, 0xFFFFFFC1}, {0x24, 0x111100},
};

enum { kWaveformStates = 4u, kWaveformWords = 3u };

static const uint32_t waveform_states[kWaveformStates][kWaveformWords] = {
    {0x1E739A01, 0x00000100, 0x80000000},
    {0x1E739802, 0x20000100, 0x80000000},
    {0x1E739803, 0x24000100, 0x80000000},
    {0x1E739802, 0x20000100, 0x80000000},
};

enum PinMode { kPinOutput = 1, kPinFloating = 4, kPinPulled = 8 };

static void set_pin(uint32_t port, uint32_t pin, enum PinMode mode) {
  const uint32_t shift = pin % 8 * 4;
  PORT_CONFIG(port, pin) = (PORT_CONFIG(port, pin) & ~(0xFu << shift)) | (mode << shift);
}

static void float_pins(uint32_t port, uint32_t first, uint32_t last) {
  for (uint32_t pin = first; pin <= last; ++pin) {
    set_pin(port, pin, kPinFloating);
  }
}

static void pull_up(uint32_t port, uint32_t pin) {
  PORT_SET(port) = 1u << pin;
  set_pin(port, pin, kPinPulled);
}

static void pull_down(uint32_t port, uint32_t pin) {
  PORT_CLEAR(port) = 1u << pin;
  set_pin(port, pin, kPinPulled);
}

static void fast_output(uint32_t port, uint32_t pin) {
  PORT_SPEED(port) |= 3u << (2 * pin);
  set_pin(port, pin, kPinOutput);
}

static uint32_t descriptor_number(uint32_t block) {
  return (uint32_t)(uintptr_t)&descriptors[block % SAMPLER_RING_BLOCKS] >> 5 & kDescriptorNumberMask;
}

static void prepare_ring(uint32_t ring_address) {
  for (uint32_t block = 0; block < SAMPLER_RING_BLOCKS; ++block) {
    descriptors[block] = (struct Descriptor){.buffer = ring_address + block * SAMPLER_BLOCK_BYTES,
                                             .next = descriptor_number(block + kLines),
                                             .size = 0x40000000u | SAMPLER_BLOCK_BYTES};
  }
  memory_fence();
}

static void start_line(uint32_t line) {
  _Static_assert(kFirstSocket + 1u == 5u, "line 1 stops or loses blocks at lower sample rates with any other socket");
  const uint32_t socket = kFirstSocket + line;
  SOCKET_DESCRIPTOR(socket) = 0x06010000u | descriptor_number(line);
  SOCKET_SIZE(socket) = 0;
  SOCKET_COUNT(socket) = 0;
  SOCKET_EVENT_MASK(socket) = 0;
  SOCKET_CONTROL(socket) = kSocketOn;
  UHSIF_LINE_CONTROL(line) = 0x400u | socket;
  UHSIF_LINE_CONTROL(line) = 0x80010400u | socket;
}

static void reset_engine(void) {
  RCC_HB_RESET |= kUhsifEnable;
  RCC_HB_RESET &= ~kUhsifEnable;
}

void sampler_set_up_inputs(void) {
  const uint32_t ports_a_through_f = 0xFCu;
  RCC_HB2_ENABLE |= ports_a_through_f;
  float_pins(kPortD, 10, 15);
  float_pins(kPortF, 0, 2);
  float_pins(kPortC, 6, 9);
  float_pins(kPortA, 13, 15);

  pull_down(kPortF, 14);
  for (uint32_t pin = 11; pin <= 14; ++pin) {
    pull_up(kPortB, pin);
  }
  fast_output(kPortB, 10);
  pull_up(kPortE, 10);
  pull_up(kPortE, 13);
  fast_output(kPortE, 12);
  fast_output(kPortE, 14);
  pull_down(kPortE, 8);
  pull_down(kPortE, 9);

  const uint32_t engine_owns_pins = 1u << 7;
  AFIO_CONFIG1 |= engine_owns_pins;
}

static uint32_t port_bits(uint32_t port, uint32_t first, uint32_t count) {
  return PORT_INPUTS(port) >> first & ((1u << count) - 1u);
}

uint32_t sampler_read_inputs(void) {
  return port_bits(kPortD, 10, 6) | port_bits(kPortF, 0, 3) << 6 | port_bits(kPortC, 6, 4) << 9 |
         port_bits(kPortA, 13, 3) << 13;
}

void sampler_set_input_level(uint32_t tenths_of_volt) {
  RCC_HB1_ENABLE |= kDacClock;
  const uint32_t pin_5_analog = 0xFu << 20;
  PORT_CONFIG(kPortA, 5) &= ~pin_5_analog;
  const uint32_t second_channel_on = 1u << 16;
  DAC_CONTROL = second_channel_on;
  DAC_CHANNEL2_DATA = 4095u - tenths_of_volt * 4095u / SAMPLER_HIGHEST_LEVEL;
}

static bool needs_raised_voltage(const struct SamplerSettings* settings) {
  const bool runs_from_usb_or_network_clock = settings->clock_source == kClockUsbHsPll480 || settings->clock_source == kClockEthPll500;
  return runs_from_usb_or_network_clock || clock_megahertz() / settings->clock_divider > kFastestAtBoardVoltage;
}

void sampler_start(const struct SamplerSettings* settings, uint32_t ring_address) {
  if (needs_raised_voltage(settings)) raise_core_voltage();
  reset_engine();
  RCC_HB_ENABLE |= kUhsifEnable;
  RCC_UHSIF_CLOCK =
      (RCC_UHSIF_CLOCK & ~0xFFu) | ((uint32_t)settings->clock_source << 6) | (settings->clock_divider - 1);

  for (uint32_t index = 0; index < kGeneralRegisters; ++index) {
    UHSIF(4 * index) = 0;
  }
  UHSIF_BUS_WIDTH = settings->sixteen_channels ? kSixteenBits : kEightBits;
  for (uint32_t index = 0; index < sizeof general_setup / sizeof general_setup[0]; ++index) {
    UHSIF(general_setup[index].offset) = general_setup[index].value;
  }
  for (uint32_t index = 0; index < kWaveformStates; ++index) {
    for (uint32_t word = 0; word < kWaveformWords; ++word) {
      UHSIF_WAVEFORM(index, word) = waveform_states[index][word];
      UHSIF_WAVEFORM_HIGH(index, word) = 0;
    }
  }
  UHSIF_WAVEFORM_START = 0;
  UHSIF_WAVEFORM_STEPS = 0xAAAAu;

  state = (struct SamplerState){.running = true};
  for (uint32_t socket = 0; socket < kSockets; ++socket) {
    SOCKET_CONTROL(socket) = 0;
  }
  prepare_ring(ring_address);
  for (uint32_t line = 0; line < kLines; ++line) {
    start_line(line);
  }

  UHSIF_RUN = 1;
  UHSIF_RUN2 = 1;
}

void sampler_stop(void) {
  if (!state.running) return;
  state.running = false;
  reset_engine();
  restore_core_voltage();
}

uint32_t sampler_collect_finished_blocks(void) {
  uint32_t finished = 0;
  while (state.running && finished < SAMPLER_RING_BLOCKS) {
    const uint32_t line = state.next_block % kLines;
    const uint32_t being_filled = SOCKET_DESCRIPTOR(kFirstSocket + line) & kDescriptorNumberMask;
    if (being_filled == descriptor_number(state.next_block)) break;
    ++state.next_block;
    ++finished;
  }
  return finished;
}

bool sampler_block_starts_come_late(const struct SamplerSettings* settings) {
  uint32_t megahertz = clock_megahertz();
  if (settings->clock_source == kClockUsbHsPll480) megahertz = 480;
  if (settings->clock_source == kClockEthPll500) megahertz = 500;
  return block_starts_come_late(megahertz, settings->clock_divider);
}

uint32_t sampler_block_ticks(const struct SamplerSettings* settings) {
  const bool runs_with_ticks = settings->clock_source == kClockSystem || settings->clock_source == kClockPll;
  const uint32_t samples = settings->sixteen_channels ? SAMPLER_BLOCK_BYTES / 2 : SAMPLER_BLOCK_BYTES;
  return runs_with_ticks ? samples / clocks_per_tick() * settings->clock_divider : 0;
}
