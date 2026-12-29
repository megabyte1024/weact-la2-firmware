/*
 * SPDX-License-Identifier: MIT
 */
#include "usb2_device.h"

#include <stdalign.h>
#include <string.h>

#include "registers.h"
#include "usb_requests.h"

#define USB2_ADDRESS(offset) (0x40030000u + (offset))
#define CONTROL REG8(USB2_ADDRESS(0x00u))
#define SPEED REG8(USB2_ADDRESS(0x01u))
#define EVENT_ENABLE REG8(USB2_ADDRESS(0x02u))
#define DEVICE_ADDRESS REG8(USB2_ADDRESS(0x03u))
#define EVENTS REG8(USB2_ADDRESS(0x08u))
#define TRANSFER_STATUS REG8(USB2_ADDRESS(0x09u))
#define LINK_STATUS REG8(USB2_ADDRESS(0x0Au))
#define TRANSMIT_ENABLE REG16(USB2_ADDRESS(0x10u))
#define RECEIVE_ENABLE REG16(USB2_ADDRESS(0x12u))
#define TRANSMIT_AUTO_TOGGLE REG16(USB2_ADDRESS(0x14u))
#define RECEIVE_AUTO_TOGGLE REG16(USB2_ADDRESS(0x16u))
#define TRANSMIT_BURST REG8(USB2_ADDRESS(0x18u))
#define TRANSMIT_BURST_WITHOUT_EMPTY_PACKET REG8(USB2_ADDRESS(0x19u))
#define EP0_BUFFER REG32(USB2_ADDRESS(0x20u))
#define RECEIVE_BUFFER(endpoint) REG32(USB2_ADDRESS(0x20u + 4u * (endpoint)))
#define TRANSMIT_BUFFER(endpoint) REG32(USB2_ADDRESS(0x3Cu + 4u * (endpoint)))
#define PACKET_BYTES(endpoint) REG32(USB2_ADDRESS(0x5Cu + 4u * (endpoint)))
#define RECEIVED_BYTES(endpoint) REG16(USB2_ADDRESS(0x7Cu + 4u * (endpoint)))
#define TRANSMIT_BYTES(endpoint) REG16(USB2_ADDRESS(0x9Cu + 4u * (endpoint)))
#define TRANSMIT_CONTROL(endpoint) REG8(USB2_ADDRESS(0x9Eu + 4u * (endpoint)))
#define RECEIVE_CONTROL(endpoint) REG8(USB2_ADDRESS(0x9Fu + 4u * (endpoint)))

enum {
  kEp0PacketBytes = 64u,
  kPacketBytes = 512u,
  kCommandEndpoint = 1u,
  kStreamEndpoint = 2u,
};

enum {
  kResetLink = 1u << 0,
  kResetEngine = 1u << 1,
  kPhyAwake = 1u << 3,
  kDmaOn = 1u << 4,
  kDeviceOn = 1u << 5,

  kSpeedHigh = 1u,
  kIsHighSpeed = 1u << 7,

  kBusReset = 1u << 0,
  kTransferDone = 1u << 4,
  kOtherEvents = (uint8_t)~(kBusReset | kTransferDone),

  kEndpointNumber = 7u,
  kDirectionIn = 1u << 4,

  kAnswerNak = 0u,
  kAnswerStall = 1u,
  kAnswerAck = 2u,
  kAnswerField = 3u,
  kData1 = 1u << 2,
  kSetupArrived = 1u << 3,
  kToggleMatched = 1u << 4,
  kDone = 1u << 7,
};

static alignas(16) uint8_t ep0_buffer[kEp0PacketBytes];
static alignas(16) uint8_t command_buffer[kPacketBytes];
static alignas(16) uint8_t command_copy[kPacketBytes];
static alignas(16) uint8_t reply_buffer[kPacketBytes];

struct Block {
  uint32_t address;
  uint32_t bytes;
};

static struct Usb2State {
  uint8_t configuration;
  const uint8_t* ep0_data;
  uint32_t ep0_bytes_left;
  uint8_t ep0_toggle;
  bool set_address;
  uint8_t address_to_set;
  uint32_t command_bytes;
  struct Block queued[USB_STREAM_BLOCKS_QUEUED];
  uint32_t blocks_queued;
  uint32_t blocks_finished;
} state;

static uint32_t resets;

static uint32_t address_of(const void* data) { return (uint32_t)(uintptr_t)data; }

static void answer_transmit(uint32_t endpoint, uint8_t answer) {
  TRANSMIT_CONTROL(endpoint) = (uint8_t)((TRANSMIT_CONTROL(endpoint) & ~(kAnswerField | kDone)) | answer);
}

static void answer_receive(uint32_t endpoint, uint8_t answer) {
  RECEIVE_CONTROL(endpoint) = (uint8_t)((RECEIVE_CONTROL(endpoint) & ~(kAnswerField | kDone)) | answer);
}

static void restart_transmit(uint32_t endpoint) {
  const uint16_t toggle_bits_are_read_only_while_set = (uint16_t)(1u << endpoint);
  TRANSMIT_AUTO_TOGGLE &= (uint16_t)~toggle_bits_are_read_only_while_set;
  TRANSMIT_CONTROL(endpoint) = kAnswerNak;
  TRANSMIT_AUTO_TOGGLE |= toggle_bits_are_read_only_while_set;
}

static void restart_receive(uint32_t endpoint) {
  const uint16_t toggle_bits_are_read_only_while_set = (uint16_t)(1u << endpoint);
  RECEIVE_AUTO_TOGGLE &= (uint16_t)~toggle_bits_are_read_only_while_set;
  RECEIVE_CONTROL(endpoint) = kAnswerAck;
  RECEIVE_AUTO_TOGGLE |= toggle_bits_are_read_only_while_set;
}

static void forget_stream(void) {
  restart_transmit(kStreamEndpoint);
  state.blocks_queued = 0;
  state.blocks_finished = 0;
  ++resets;
}

static void send_next_block(void) {
  if (state.blocks_finished == state.blocks_queued) return;
  const struct Block* block = &state.queued[state.blocks_finished % USB_STREAM_BLOCKS_QUEUED];
  memory_fence();
  TRANSMIT_BUFFER(kStreamEndpoint) = block->address;
  TRANSMIT_BYTES(kStreamEndpoint) = (uint16_t)block->bytes;
  answer_transmit(kStreamEndpoint, kAnswerAck);
}

static void reset_endpoints(void) {
  state = (struct Usb2State){0};
  DEVICE_ADDRESS = 0;
  TRANSMIT_ENABLE = (1u << 0) | (1u << kCommandEndpoint) | (1u << kStreamEndpoint);
  RECEIVE_ENABLE = (1u << 0) | (1u << kCommandEndpoint);
  TRANSMIT_BURST = 1u << kStreamEndpoint;
  TRANSMIT_BURST_WITHOUT_EMPTY_PACKET = 1u << kStreamEndpoint;
  EP0_BUFFER = address_of(ep0_buffer);
  RECEIVE_BUFFER(kCommandEndpoint) = address_of(command_buffer);
  PACKET_BYTES(0) = kEp0PacketBytes;
  PACKET_BYTES(kCommandEndpoint) = kPacketBytes;
  PACKET_BYTES(kStreamEndpoint) = kPacketBytes;
  TRANSMIT_BYTES(0) = 0;
  TRANSMIT_CONTROL(0) = kAnswerNak;
  RECEIVE_CONTROL(0) = kAnswerAck;
  restart_transmit(kCommandEndpoint);
  restart_receive(kCommandEndpoint);
  forget_stream();
}

static bool clear_endpoint_halt(uint8_t endpoint_address) {
  switch (endpoint_address) {
    case 0x00:
    case 0x80: return true;
    case 0x01: restart_receive(kCommandEndpoint); return true;
    case 0x81: restart_transmit(kCommandEndpoint); return true;
    case 0x82: forget_stream(); return true;
    default: return false;
  }
}

static bool set_endpoint_halt(uint8_t endpoint_address) {
  switch (endpoint_address) {
    case 0x01: answer_receive(kCommandEndpoint, kAnswerStall); return true;
    case 0x81: answer_transmit(kCommandEndpoint, kAnswerStall); return true;
    case 0x82: answer_transmit(kStreamEndpoint, kAnswerStall); return true;
    default: return false;
  }
}

static void send_ep0_packet(void) {
  const uint32_t bytes = state.ep0_bytes_left < kEp0PacketBytes ? state.ep0_bytes_left : kEp0PacketBytes;
  if (bytes != 0) memcpy(ep0_buffer, state.ep0_data, bytes);
  memory_fence();
  state.ep0_data += bytes;
  state.ep0_bytes_left -= bytes;
  TRANSMIT_BYTES(0) = (uint16_t)bytes;
  TRANSMIT_CONTROL(0) = state.ep0_toggle | kAnswerAck;
  state.ep0_toggle ^= kData1;
}

static void on_setup(void) {
  static const struct UsbEndpoints endpoints = {.clear_halt = clear_endpoint_halt, .set_halt = set_endpoint_halt};
  memory_fence();
  const struct UsbRequest request = usb_request_in(ep0_buffer);
  const enum UsbSpeed speed = (LINK_STATUS & kIsHighSpeed) != 0 ? kUsbHighSpeed : kUsbFullSpeed;
  const struct UsbAnswer answer = usb_answer_request(&request, speed, &endpoints, &state.configuration);
  state.set_address = answer.accepted && request.code == kSetAddress;
  state.address_to_set = request.value & 0x7Fu;
  state.ep0_data = answer.data;
  state.ep0_bytes_left = answer.bytes;
  state.ep0_toggle = kData1;
  if (!answer.accepted) {
    TRANSMIT_CONTROL(0) = kData1 | kAnswerStall;
    RECEIVE_CONTROL(0) = kData1 | kAnswerStall;
  } else if (request.length != 0 && (request.type & kRequestToHost) == 0) {
    RECEIVE_CONTROL(0) = kData1 | kAnswerAck;
  } else {
    RECEIVE_CONTROL(0) = kAnswerNak;
    send_ep0_packet();
  }
}

static void on_ep0_received(void) {
  if ((RECEIVE_CONTROL(0) & kSetupArrived) != 0) {
    on_setup();
  } else {
    const bool was_status_stage = RECEIVED_BYTES(0) == 0;
    RECEIVE_CONTROL(0) = kAnswerNak;
    if (!was_status_stage) send_ep0_packet();
  }
}

static void on_ep0_sent(void) {
  if (state.ep0_bytes_left != 0) {
    send_ep0_packet();
    return;
  }
  TRANSMIT_CONTROL(0) = kAnswerNak;
  if (state.set_address) {
    state.set_address = false;
    DEVICE_ADDRESS = state.address_to_set;
  }
  RECEIVE_CONTROL(0) = kData1 | kAnswerAck;
}

static void on_command_arrived(void) {
  if ((RECEIVE_CONTROL(kCommandEndpoint) & kToggleMatched) != 0) {
    const uint32_t bytes = RECEIVED_BYTES(kCommandEndpoint);
    memory_fence();
    memcpy(command_copy, command_buffer, bytes);
    memory_fence();
    state.command_bytes = bytes;
  }
  answer_receive(kCommandEndpoint, kAnswerAck);
}

static void on_transfer(uint32_t endpoint, bool in) {
  if (endpoint == 0 && in) {
    on_ep0_sent();
  } else if (endpoint == 0) {
    on_ep0_received();
  } else if (endpoint == kCommandEndpoint && in) {
    answer_transmit(kCommandEndpoint, kAnswerNak);
  } else if (endpoint == kCommandEndpoint) {
    on_command_arrived();
  } else if (endpoint == kStreamEndpoint && in) {
    answer_transmit(kStreamEndpoint, kAnswerNak);
    if (state.blocks_finished != state.blocks_queued) ++state.blocks_finished;
    send_next_block();
  }
}

void usb2_attach(void) {
  RCC_CONTROL |= kUsbHsPllOn;
  while ((RCC_CONTROL & kUsbHsPllReady) == 0) {
  }
  RCC_HB_ENABLE |= kUsb2Clock;
  RCC_CONFIG0 |= kUtmiOn;
  CONTROL = kResetLink | kPhyAwake;
  EVENT_ENABLE = kBusReset | kTransferDone;
  reset_endpoints();
  SPEED = kSpeedHigh;
  CONTROL = kDeviceOn | kDmaOn | kPhyAwake;
}

void usb2_detach(void) {
  reset_endpoints();
  CONTROL = kResetEngine | kResetLink;
  RCC_HB_ENABLE &= ~kUsb2Clock;
  RCC_CONTROL &= ~kUsbHsPllOn;
}

static void poll(void) {
  const uint8_t events = EVENTS;
  if ((events & kBusReset) != 0) {
    reset_endpoints();
    EVENTS = kBusReset;
  } else if ((events & kTransferDone) != 0) {
    const uint8_t status = TRANSFER_STATUS;
    on_transfer(status & kEndpointNumber, (status & kDirectionIn) != 0);
  } else if ((events & kOtherEvents) != 0) {
    EVENTS = events & kOtherEvents;
  }
}

static bool configured(void) { return state.configuration != 0; }

static uint32_t received_command(const uint8_t** command) {
  const uint32_t bytes = state.command_bytes;
  state.command_bytes = 0;
  *command = command_copy;
  return bytes;
}

static void send_reply(const uint8_t* reply, uint32_t bytes) {
  memcpy(reply_buffer, reply, bytes);
  memory_fence();
  TRANSMIT_BUFFER(kCommandEndpoint) = address_of(reply_buffer);
  TRANSMIT_BYTES(kCommandEndpoint) = (uint16_t)bytes;
  answer_transmit(kCommandEndpoint, kAnswerAck);
}

static uint32_t stream_blocks_finished(void) { return state.blocks_finished; }

static void queue_stream_block(uint32_t address, uint32_t bytes) {
  const bool idle = state.blocks_finished == state.blocks_queued;
  state.queued[state.blocks_queued % USB_STREAM_BLOCKS_QUEUED] = (struct Block){address, bytes};
  ++state.blocks_queued;
  if (idle) send_next_block();
}

static void queue_stream_end(void) { queue_stream_block(address_of(reply_buffer), 0); }

static uint32_t stream_resets(void) { return resets; }

const struct UsbController usb2_controller = {
    .poll = poll,
    .configured = configured,
    .received_command = received_command,
    .send_reply = send_reply,
    .stream_blocks_finished = stream_blocks_finished,
    .queue_stream_block = queue_stream_block,
    .queue_stream_end = queue_stream_end,
    .clear_stream = forget_stream,
    .stream_resets = stream_resets,
};
