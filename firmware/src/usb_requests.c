/*
 * SPDX-License-Identifier: MIT
 */
#include "usb_requests.h"

#include <stddef.h>

enum { kRequestKind = 0x60, kRequestRecipient = 0x1F, kToEndpoint = 2 };

static uint16_t half_word(const uint8_t* bytes) { return (uint16_t)(bytes[0] | (bytes[1] << 8)); }

struct UsbRequest usb_request_in(const uint8_t* setup_packet) {
  return (struct UsbRequest){.type = setup_packet[0],
                             .code = setup_packet[1],
                             .value = half_word(setup_packet + 2),
                             .index = half_word(setup_packet + 4),
                             .length = half_word(setup_packet + 6)};
}

static struct UsbAnswer without_data(bool accepted) { return (struct UsbAnswer){.accepted = accepted}; }

static struct UsbAnswer with_data(const struct UsbRequest* request, const uint8_t* data, uint32_t bytes) {
  return (struct UsbAnswer){
      .accepted = bytes != 0, .data = data, .bytes = bytes < request->length ? bytes : request->length};
}

struct UsbAnswer usb_answer_request(const struct UsbRequest* request, enum UsbSpeed speed,
                                    const struct UsbEndpoints* endpoints, uint8_t* configuration) {
  static uint8_t short_answer[2];
  short_answer[0] = 0;
  short_answer[1] = 0;
  if ((request->type & kRequestKind) != 0) return without_data(false);
  const bool to_endpoint = (request->type & kRequestRecipient) == kToEndpoint;
  switch (request->code) {
    case kGetStatus: return with_data(request, short_answer, 2);
    case kClearFeature:
      return without_data(!to_endpoint || (request->value == 0 && endpoints->clear_halt((uint8_t)request->index)));
    case kSetFeature:
      return without_data(!to_endpoint || (request->value == 0 && endpoints->set_halt((uint8_t)request->index)));
    case kGetDescriptor: {
      const uint8_t* descriptor = NULL;
      const uint32_t bytes =
          usb_find_descriptor(speed, (uint8_t)(request->value >> 8), (uint8_t)request->value, &descriptor);
      return with_data(request, descriptor, bytes);
    }
    case kGetConfiguration: short_answer[0] = *configuration; return with_data(request, short_answer, 1);
    case kSetConfiguration:
      if (request->value > 1) return without_data(false);
      *configuration = (uint8_t)request->value;
      return without_data(true);
    case kGetInterface: return with_data(request, short_answer, 1);
    case kSetAddress:
    case kSetInterface:
    case kSetSystemExitLatency:
    case kSetIsochDelay: return without_data(true);
    default: return without_data(false);
  }
}
