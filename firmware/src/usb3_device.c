/*
 * SPDX-License-Identifier: MIT
 */
#include "usb3_device.h"

#include <string.h>

#include "chip.h"
#include "registers.h"
#include "usb_requests.h"

#define USB3_ADDRESS(offset) (0x40034000u + (offset))
#define LINK_CONFIG REG32(USB3_ADDRESS(0x00u))
#define LINK_CONTROL REG32(USB3_ADDRESS(0x04u))
#define LINK_EVENT_ENABLE REG32(USB3_ADDRESS(0x08u))
#define LINK_EVENTS REG32(USB3_ADDRESS(0x0Cu))
#define LINK_STATUS REG32(USB3_ADDRESS(0x10u))
#define U2_INACTIVITY_TIMER REG8(USB3_ADDRESS(0x1Du))
#define U1_WAKE_FILTER REG8(USB3_ADDRESS(0x28u))
#define U1_WAKE_TIMER REG16(USB3_ADDRESS(0x2Au))
#define U2_WAKE_FILTER REG8(USB3_ADDRESS(0x2Cu))
#define U3_WAKE_FILTER REG8(USB3_ADDRESS(0x30u))
#define U1_EXIT_CONFIG REG32(USB3_ADDRESS(0x34u))
#define ISOCH_DELAY REG16(USB3_ADDRESS(0x40u))
#define LOW_POWER_CONTROL REG16(USB3_ADDRESS(0x50u))
#define PORT_CAPABILITY REG32(USB3_ADDRESS(0x54u))
#define RECEIVED_LINK_PACKET REG32(USB3_ADDRESS(0x58u))
#define SENT_LINK_PACKET(word) REG32(USB3_ADDRESS(0x64u + 4u * (word)))
#define USB_CONTROL REG32(USB3_ADDRESS(0x70u))
#define USB_STATUS REG32(USB3_ADDRESS(0x74u))
#define TRANSMIT_ENABLE REG16(USB3_ADDRESS(0x80u))
#define RECEIVE_ENABLE REG16(USB3_ADDRESS(0x82u))
#define EP0_TRANSMIT REG32(USB3_ADDRESS(0x84u))
#define EP0_RECEIVE REG32(USB3_ADDRESS(0x88u))
#define EP0_TRANSMIT_BUFFER REG32(USB3_ADDRESS(0x8Cu))
#define EP0_RECEIVE_BUFFER REG32(USB3_ADDRESS(0x90u))
#define PHY_ADDRESS REG32(USB3_ADDRESS(0x1F8u))
#define PHY_DATA REG32(USB3_ADDRESS(0x1FCu))

enum Endpoint : uint32_t {
  kNoEndpoint = 0,
  kCommandIn = USB3_ADDRESS(0xC0u),
  kCommandOut = USB3_ADDRESS(0xD0u),
  kStreamIn = USB3_ADDRESS(0xE0u),
};
#define EP_CONTROL(endpoint) REG8((endpoint) + 0x1u)
#define EP_CHAIN_STATUS(endpoint) REG8((endpoint) + 0x5u)
#define EP_LAST_PACKET_BYTES(endpoint) REG16((endpoint) + 0x6u)
#define EP_PACKETS(endpoint) REG8((endpoint) + 0x8u)
#define EP_ADDRESS(endpoint) REG32((endpoint) + 0xCu)

enum : uint32_t {
  kReceiverEqualizer = 1u << 6,
  kDeemphasis = 3u << 8,
  kPhyReset = 1u << 3,
  kReceiverTermination = 1u << 1,
  kHardwareLinkStates = 1u << 15,
  kLinkTimeouts = 1u << 21,

  kPowerState2 = 2u,
  kGoDisabled = 1u << 4,
  kGoReceiverDetect = 1u << 7,
  kHotReset = 1u << 16,

  kLinkStateChanged = 1u << 31,
  kLinkPacketTimeout = 1u << 23,
  kSendLinkPacket = 1u << 22,
  kLinkPacketArrived = 1u << 21,
  kWarmReset = 1u << 13,
  kTerminationChanged = 1u << 10,

  kLinkStateField = 0xF00u,
  kStateU1 = 0x100u,
  kStateU2 = 0x200u,
  kStateU3 = 0x300u,
  kStateDisabled = 0x400u,
  kStateRecovery = 0x800u,
  kStateHotReset = 0x900u,
  kWarmResetActive = 1u << 1,

  kTransferDone = 1u << 0,
  kSetupArrived = 1u << 1,
  kStatusStageDone = 1u << 2,
  kDirectionIn = 1u << 12,

  kForceReset = 1u << 2,
  kClearAll = 1u << 1,
  kRunning = (1u << 0) | (1u << 5) | (1u << 16) | (1u << 17) | (1u << 18),

  kEp0Ready = 1u << 23,
  kEp0Answer = 1u << 21,
  kEp0Stall = 2u << 21,
  kEp0PacketBytes = 512u,

  kClearEndpoint = 1u << 6,
  kClearChains = 1u << 5,
  kHalt = 1u << 7,
  kReleaseChainEvent = 1u << 6,
};

enum : uint32_t { kPacketBytes = 1024u };

static alignas(16) uint8_t ep0_buffer[kEp0PacketBytes];
static alignas(16) uint8_t command_buffer[kPacketBytes];
static alignas(16) uint8_t command_copy[USB_COMMAND_BYTES];
static alignas(16) uint8_t reply_buffer[kPacketBytes];

static struct {
  uint32_t ticks_per_microsecond;
  const uint8_t* ep0_data;
  uint32_t ep0_bytes_left;
  uint32_t ep0_sequence;
  uint32_t address_to_set;
  bool set_address;
  uint16_t isoch_delay_to_set;
  bool set_isoch_delay;
  uint8_t configuration;
  bool was_in_low_power;
  uint32_t command_bytes;
  uint32_t stream_chains_finished;
  uint32_t stream_resets;
  uint32_t recoveries;
} state;

static uint32_t smaller(uint32_t a, uint32_t b) { return a < b ? a : b; }

static uint32_t address_of(const void* data) { return (uint32_t)(uintptr_t)data; }

static void write_phy(uint32_t phy_register, uint32_t value) {
  PHY_ADDRESS = (1u << 23) | (phy_register << 16) | value;
  PHY_DATA = 1;
}

static void set_low_power_receiver(bool low_power) {
  constexpr uint32_t normal = 0x67C8u;
  constexpr uint32_t receiver_powered = 1u << 9;
  write_phy(0x12, low_power ? normal & ~receiver_powered : normal);
}

static void arm_command_receive(void) {
  EP_ADDRESS(kCommandOut) = address_of(command_buffer);
  EP_PACKETS(kCommandOut) = 1;
}

static void forget_stream(void) {
  state.stream_chains_finished = 0;
  ++state.stream_resets;
}

static void reset_endpoints(void) {
  USB_CONTROL |= kClearAll;
  USB_CONTROL &= ~kClearAll;
  TRANSMIT_ENABLE = (1u << 1) | (1u << 2);
  RECEIVE_ENABLE = 1u << 1;
  EP0_TRANSMIT = 0;
  EP0_RECEIVE = 0;
  EP0_TRANSMIT_BUFFER = address_of(ep0_buffer);
  EP0_RECEIVE_BUFFER = address_of(ep0_buffer);
  arm_command_receive();
  forget_stream();
  state.configuration = 0;
}

static void reset_controller(void) {
  USB_CONTROL |= kForceReset;
  USB_STATUS = kTransferDone;
  USB_CONTROL = kRunning;
}

static void reset_transactions(void) {
  reset_controller();
  reset_endpoints();
}

static void on_link_state(uint32_t link_state) {
  switch (link_state) {
    case kStateRecovery:
      ++state.recoveries;
      if (state.was_in_low_power) {
        state.was_in_low_power = false;
        wait_ticks(100 * state.ticks_per_microsecond);
        set_low_power_receiver(false);
      }
      break;
    case kStateDisabled: LINK_CONTROL &= ~kGoDisabled; break;
    case kStateU1:
    case kStateU2:
    case kStateU3:
      state.was_in_low_power = true;
      set_low_power_receiver(true);
      break;
    case kStateHotReset:
      reset_transactions();
      LINK_CONTROL &= ~kHotReset;
      break;
    default: break;
  }
}

static void send_link_packet(uint32_t word0, uint32_t word1) {
  SENT_LINK_PACKET(0) = word0;
  SENT_LINK_PACKET(1) = word1;
  SENT_LINK_PACKET(2) = 0;
}

static void on_link_packet(void) {
  constexpr uint32_t subtype_field = 0xFu << 5;
  constexpr uint32_t port_configuration = 5u << 5;
  constexpr uint32_t port_configuration_response = 6u << 5;
  constexpr uint32_t u2_inactivity_timeout = 2u << 5;
  constexpr uint32_t five_gigabit = 1u << 9;
  constexpr uint32_t received_capability = 1u << 31;
  constexpr uint32_t sent_capability = 1u << 30;

  const uint32_t packet = RECEIVED_LINK_PACKET;
  const uint32_t subtype = packet & subtype_field;
  if (subtype == port_configuration && (PORT_CAPABILITY & received_capability) != 0) {
    send_link_packet(five_gigabit | port_configuration_response, 0);
    PORT_CAPABILITY |= sent_capability;
  } else if (subtype == u2_inactivity_timeout) {
    U2_INACTIVITY_TIMER = (uint8_t)(packet >> 9);
  }
}

static void on_warm_reset(void) {
  if ((LINK_STATUS & kWarmResetActive) == 0) return;
  reset_transactions();
  LINK_CONTROL |= kGoDisabled;
  __asm__ volatile("nop; nop; nop; nop");
  LINK_CONTROL &= ~kGoDisabled;
}

static void poll_link(void) {
  const uint32_t events = LINK_EVENTS;
  if ((events & kLinkStateChanged) != 0) {
    const uint32_t link_state = LINK_STATUS & kLinkStateField;
    LINK_EVENTS = kLinkStateChanged;
    on_link_state(link_state);
  } else if ((events & kTerminationChanged) != 0) {
    LINK_EVENTS = kTerminationChanged;
    state.configuration = 0;
  } else if ((events & kLinkPacketTimeout) != 0) {
    LINK_EVENTS = kLinkPacketTimeout;
    LINK_CONTROL |= kGoDisabled;
    LINK_CONTROL |= kGoReceiverDetect;
  } else if ((events & kSendLinkPacket) != 0) {
    LINK_EVENTS = kSendLinkPacket;
    constexpr uint32_t port_capability = (4u << 5) | (1u << 9);
    constexpr uint32_t upstream_with_four_header_buffers = (2u << 16) | 4u;
    send_link_packet(port_capability, upstream_with_four_header_buffers);
  } else if ((events & kLinkPacketArrived) != 0) {
    LINK_EVENTS = kLinkPacketArrived;
    on_link_packet();
  } else if ((events & kWarmReset) != 0) {
    LINK_EVENTS = kWarmReset;
    on_warm_reset();
  }
}

static void send_ep0_packet(void) {
  const uint32_t bytes = smaller(state.ep0_bytes_left, kEp0PacketBytes);
  memcpy(ep0_buffer, state.ep0_data, bytes);
  memory_fence();
  state.ep0_data += bytes;
  state.ep0_bytes_left -= bytes;
  // WHY: Accept the status stage before the last data goes out: ERDY sent as the host starts it breaks the next request.
  if (state.ep0_bytes_left == 0) EP0_RECEIVE = kEp0Answer;
  EP0_TRANSMIT = kEp0Answer | bytes | (state.ep0_sequence << 16);
  EP0_TRANSMIT |= kEp0Ready;
  state.ep0_sequence = (state.ep0_sequence + 1) & 0x1Fu;
}

static bool clear_endpoint_halt(uint8_t endpoint_address) {
  switch (endpoint_address) {
    case 0x00:
    case 0x80: return true;
    case 0x01:
      EP_CONTROL(kCommandOut) |= kClearEndpoint | kClearChains;
      arm_command_receive();
      return true;
    case 0x81: EP_CONTROL(kCommandIn) |= kClearEndpoint | kClearChains; return true;
    case 0x82:
      EP_CONTROL(kStreamIn) |= kClearEndpoint | kClearChains;
      forget_stream();
      return true;
    default: return false;
  }
}

static enum Endpoint endpoint_at(uint8_t endpoint_address) {
  switch (endpoint_address) {
    case 0x01: return kCommandOut;
    case 0x81: return kCommandIn;
    case 0x82: return kStreamIn;
    default: return kNoEndpoint;
  }
}

static bool set_endpoint_halt(uint8_t endpoint_address) {
  const enum Endpoint endpoint = endpoint_at(endpoint_address);
  if (endpoint == kNoEndpoint) return false;
  EP_CONTROL(endpoint) |= kHalt;
  return true;
}

static void on_setup(void) {
  static const struct UsbEndpoints endpoints = {.clear_halt = clear_endpoint_halt, .set_halt = set_endpoint_halt};
  memory_fence();
  const struct UsbRequest request = usb_request_in(ep0_buffer);
  const struct UsbAnswer answer = usb_answer_request(&request, kUsbSuperSpeed, &endpoints, &state.configuration);
  state.set_address = answer.accepted && request.code == kSetAddress;
  state.address_to_set = request.value & 0x7Fu;
  state.set_isoch_delay = answer.accepted && request.code == kSetIsochDelay;
  state.isoch_delay_to_set = request.value;
  state.ep0_data = answer.data;
  state.ep0_bytes_left = answer.bytes;
  state.ep0_sequence = 0;
  const bool to_host = (request.type & kRequestToHost) != 0;
  if (!answer.accepted) {
    EP0_TRANSMIT = kEp0Stall;
    EP0_RECEIVE = kEp0Ready | kEp0Stall;
  } else if (to_host && request.length != 0) {
    send_ep0_packet();
  } else {
    if (!to_host && request.length == 0) {
      EP0_TRANSMIT = kEp0Answer;
      EP0_TRANSMIT |= kEp0Ready;
    }
    EP0_RECEIVE = kEp0Ready | kEp0Answer;
  }
  USB_STATUS = kSetupArrived;
}

static void on_status_stage(void) {
  USB_STATUS = kStatusStageDone;
  if (state.set_address) {
    state.set_address = false;
    USB_CONTROL = (USB_CONTROL & 0x00FFFFFFu) | (state.address_to_set << 24);
  } else if (state.set_isoch_delay) {
    state.set_isoch_delay = false;
    ISOCH_DELAY = state.isoch_delay_to_set;
  }
  EP0_TRANSMIT = 0;
  EP0_RECEIVE = 0;
}

static void on_ep0_transfer(bool in) {
  if (in && state.ep0_bytes_left != 0) {
    send_ep0_packet();
    return;
  }
  if (in) {
    EP0_TRANSMIT = 0;
  } else {
    EP0_RECEIVE = kEp0Ready | kEp0Answer;
  }
}

static void on_command_arrived(void) {
  state.command_bytes = smaller(EP_LAST_PACKET_BYTES(kCommandOut), sizeof command_copy);
  memory_fence();
  memcpy(command_copy, command_buffer, state.command_bytes);
  memory_fence();
  arm_command_receive();
  EP_CHAIN_STATUS(kCommandOut) |= kReleaseChainEvent;
}

static void on_transfer(uint32_t endpoint_number, bool in) {
  if (endpoint_number == 0) {
    on_ep0_transfer(in);
  } else if (endpoint_number == 1 && in) {
    EP_CHAIN_STATUS(kCommandIn) |= kReleaseChainEvent;
  } else if (endpoint_number == 1) {
    on_command_arrived();
  } else if (endpoint_number == 2 && in) {
    EP_CHAIN_STATUS(kStreamIn) |= kReleaseChainEvent;
    ++state.stream_chains_finished;
  }
}

void usb3_start(uint32_t bus_ticks_per_microsecond) {
  state = (typeof(state)){.ticks_per_microsecond = bus_ticks_per_microsecond};

  RCC_CONTROL |= kUsbSsPllOn;
  while ((RCC_CONTROL & kUsbSsPllReady) == 0) {
  }
  RCC_HB_ENABLE |= kUsb3Clock;
  RCC_CONFIG0 |= kPipeOn | kUtmiOn;

  LINK_CONFIG = kReceiverEqualizer | kDeemphasis | kPhyReset;
  LINK_CONTROL = kPowerState2 | kGoDisabled;
  LINK_CONFIG = kReceiverEqualizer | kDeemphasis | kHardwareLinkStates | kLinkTimeouts;
  constexpr uint16_t low_power_detection = 1u << 9;
  LOW_POWER_CONTROL |= low_power_detection;
  LINK_CONFIG |= kReceiverTermination;
  U1_EXIT_CONFIG |= 1u << 9;
  LINK_EVENT_ENABLE = kLinkStateChanged | kLinkPacketTimeout | kSendLinkPacket | kLinkPacketArrived | kWarmReset |
                      kTerminationChanged;
  LINK_CONTROL = kPowerState2;
  U1_WAKE_TIMER = 120;
  U1_WAKE_FILTER = 50;
  U2_WAKE_FILTER = 0;
  U3_WAKE_FILTER = 0;

  reset_controller();

  write_phy(0x03, 0x7C12);
  write_phy(0x0D, 0x79AA);
  write_phy(0x15, 0x4430);
  write_phy(0x13, 0x0010);
  write_phy(0x11, 0x0501);
  SYSTEM_CONFIG6 = 0xB0054000u;
  reset_endpoints();
}

void usb3_set_bus_ticks_per_microsecond(uint32_t bus_ticks_per_microsecond) {
  state.ticks_per_microsecond = bus_ticks_per_microsecond;
}

static void poll(void) {
  poll_link();
  const uint32_t status = USB_STATUS;
  if ((status & kStatusStageDone) != 0) {
    on_status_stage();
  } else if ((status & kSetupArrived) != 0) {
    on_setup();
  } else if ((status & kTransferDone) != 0) {
    on_transfer((status >> 8) & 7u, (status & kDirectionIn) != 0);
  }
}

bool usb3_link_is_up(void) { return (LINK_STATUS & kLinkStateField) <= kStateU3; }

uint32_t usb3_link_recoveries(void) { return state.recoveries; }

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
  EP_ADDRESS(kCommandIn) = address_of(reply_buffer);
  EP_LAST_PACKET_BYTES(kCommandIn) = (uint16_t)bytes;
  EP_PACKETS(kCommandIn) = 1;
}

static uint32_t stream_blocks_finished(void) { return state.stream_chains_finished; }

static void queue_stream_block(uint32_t address, uint32_t bytes) {
  EP_ADDRESS(kStreamIn) = address;
  EP_LAST_PACKET_BYTES(kStreamIn) = kPacketBytes;
  EP_PACKETS(kStreamIn) = (uint8_t)(bytes / kPacketBytes);
}

static void queue_stream_end(void) {
  EP_LAST_PACKET_BYTES(kStreamIn) = 0;
  EP_PACKETS(kStreamIn) = 1;
}

static void clear_stream(void) {
  EP_CONTROL(kStreamIn) |= kClearChains;
  forget_stream();
}

static uint32_t stream_resets(void) { return state.stream_resets; }

const struct UsbController usb3_controller = {
    .poll = poll,
    .configured = configured,
    .received_command = received_command,
    .send_reply = send_reply,
    .stream_blocks_finished = stream_blocks_finished,
    .queue_stream_block = queue_stream_block,
    .queue_stream_end = queue_stream_end,
    .clear_stream = clear_stream,
    .stream_resets = stream_resets,
};
