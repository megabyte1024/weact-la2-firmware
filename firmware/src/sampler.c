/*
 * SPDX-License-Identifier: MIT
 */
#include "sampler.h"

#include <stdalign.h>

#include "registers.h"

enum {
  kLines = 2u,
  kBuffersPerLine = 8u,
  kSockets = kLines * kBuffersPerLine,
  kSocketsPerLineStep = 4u,
  kFirstLineEvent = 11u,

  kGeneralRegisters = 76u,
  kSixteenBits = 0x100067u,
  kEightBits = 0x100063u,

  kSocketEventFirst = 1u << 0,
  kSocketReload = 1u << 30,
};
static const uint32_t kSocketReady = 0x8C000000u;

#define UHSIF(offset) REG32(0x40038000u + (offset))
#define UHSIF_BUS_WIDTH UHSIF(0x04u)
#define UHSIF_EVENTS UHSIF(0x14u)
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
#define SOCKET_EVENTS(socket) UHSIF(0x1010u + 0x40u * (socket))
#define SOCKET_EVENT_MASK(socket) UHSIF(0x1014u + 0x40u * (socket))

struct Descriptor {
  uint32_t buffer;
  uint32_t reserved;
  uint32_t next;
  uint32_t size;
  uint32_t unused[4];
};

static alignas(32) struct Descriptor descriptors[kSockets];

static struct SamplerState {
  bool running;
  uint32_t ring_address;
  uint32_t next_block;
  uint32_t short_blocks;
  uint32_t early_events;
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

static uint32_t socket_of(uint32_t line, uint32_t buffer) { return line + kSocketsPerLineStep * buffer; }

static uint32_t line_control_value(uint32_t line, uint32_t buffer) { return 0x80010400u | socket_of(line, buffer); }

static uint32_t block_address(uint32_t block) {
  return state.ring_address + block % SAMPLER_RING_BLOCKS * SAMPLER_BLOCK_BYTES;
}

static uint32_t descriptor_number(const struct Descriptor* descriptor) { return (uint32_t)(uintptr_t)descriptor >> 5; }

static void prepare_socket(uint32_t line, uint32_t buffer) {
  struct Descriptor* descriptor = &descriptors[line + kLines * buffer];
  *descriptor = (struct Descriptor){.buffer = block_address(line + kLines * buffer),
                                    .next = descriptor_number(descriptor),
                                    .size = 0x40000000u | SAMPLER_BLOCK_BYTES};
  memory_fence();
  const uint32_t socket = socket_of(line, buffer);
  SOCKET_DESCRIPTOR(socket) = 0x06010000u | (descriptor_number(descriptor) & 0xFFFFu);
  SOCKET_SIZE(socket) = SAMPLER_BLOCK_BYTES;
  SOCKET_COUNT(socket) = 0;
  SOCKET_CONTROL(socket) = kSocketReady;
  SOCKET_EVENT_MASK(socket) = 0xC1u;
}

static void rearm_socket(uint32_t socket, uint32_t block) {
  descriptors[block % kSockets].buffer = block_address(block);
  memory_fence();
  SOCKET_COUNT(socket) = 0;
  SOCKET_CONTROL(socket) = kSocketReady | kSocketReload;
  SOCKET_CONTROL(socket) = kSocketReady;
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

void sampler_start(const struct SamplerSettings* settings, uint32_t ring_address) {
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

  state = (struct SamplerState){.running = true, .ring_address = ring_address};
  for (uint32_t line = 0; line < kLines; ++line) {
    for (uint32_t buffer = 0; buffer < kBuffersPerLine; ++buffer) {
      prepare_socket(line, buffer);
    }
    UHSIF_LINE_CONTROL(line) = 0x400u | line;
    UHSIF_LINE_CONTROL(line) = line_control_value(line, 0);
  }

  UHSIF_RUN = 1;
  UHSIF_RUN2 = 1;
  SOCKET_EVENTS(0) = 0x1C1u;
}

void sampler_stop(void) {
  if (!state.running) return;
  state.running = false;
  reset_engine();
}

uint32_t sampler_collect_finished_blocks(void) {
  uint32_t finished = 0;
  while (state.running) {
    const uint32_t line = state.next_block % kLines;
    const uint32_t buffer = state.next_block / kLines % kBuffersPerLine;
    if ((UHSIF_EVENTS & (1u << (kFirstLineEvent + line))) == 0) break;
    const uint32_t socket = socket_of(line, buffer);
    const uint32_t events = SOCKET_EVENTS(socket);
    if ((events & ~kSocketEventFirst) == 0) {
      if (events != 0) {
        ++state.early_events;
        SOCKET_EVENTS(socket) = events;
      }
      break;
    }
    UHSIF_LINE_CONTROL(line) = line_control_value(line, (buffer + 1) % kBuffersPerLine);
    SOCKET_EVENTS(socket) = events;
    if (SOCKET_COUNT(socket) != SAMPLER_BLOCK_BYTES) ++state.short_blocks;
    rearm_socket(socket, state.next_block + kSockets);
    ++state.next_block;
    ++finished;
  }
  return finished;
}

uint32_t sampler_short_blocks(void) { return state.short_blocks; }
uint32_t sampler_early_events(void) { return state.early_events; }
