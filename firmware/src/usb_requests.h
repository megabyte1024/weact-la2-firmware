/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_USB_REQUESTS_H
#define WEACT_LA2_USB_REQUESTS_H

#include <stdbool.h>
#include <stdint.h>

#include "usb_descriptors.h"

enum {
  kGetStatus = 0,
  kClearFeature = 1,
  kSetFeature = 3,
  kSetAddress = 5,
  kGetDescriptor = 6,
  kGetConfiguration = 8,
  kSetConfiguration = 9,
  kGetInterface = 10,
  kSetInterface = 11,
  kSetSystemExitLatency = 48,
  kSetIsochDelay = 49,

  kRequestToHost = 0x80,
};

struct UsbRequest {
  uint8_t type;
  uint8_t code;
  uint16_t value;
  uint16_t index;
  uint16_t length;
};

struct UsbEndpoints {
  bool (*clear_halt)(uint8_t address);
  bool (*set_halt)(uint8_t address);
};

struct UsbAnswer {
  bool accepted;
  const uint8_t* data;
  uint32_t bytes;
};

struct UsbRequest usb_request_in(const uint8_t* setup_packet);

struct UsbAnswer usb_answer_request(const struct UsbRequest* request, enum UsbSpeed speed,
                                    const struct UsbEndpoints* endpoints, uint8_t* configuration);

#endif
