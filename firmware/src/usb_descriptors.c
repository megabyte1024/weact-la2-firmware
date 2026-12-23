/*
 * SPDX-License-Identifier: MIT
 */
#include "usb_descriptors.h"

#include "own_firmware_protocol.h"

enum : uint8_t {
  kDeviceType = 1,
  kConfigurationType = 2,
  kStringType = 3,
  kQualifierType = 6,
  kOtherSpeedType = 7,
  kBosType = 15,
};

#define DEVICE_DESCRIPTOR(name, usb_version_low, usb_version_high, ep0_packet)                                  \
  static const uint8_t name[18] = {                                                                             \
      18, kDeviceType, usb_version_low, usb_version_high, 0, 0, 0, ep0_packet, 0x86, 0x1A, 0x37, 0x55, 0x00, 0x01, \
      1, 2, 3, 1,                                                                                               \
  }

DEVICE_DESCRIPTOR(usb3_device, 0x00, 0x03, 9);
DEVICE_DESCRIPTOR(usb2_device, 0x10, 0x02, 64);

static const uint8_t qualifier[10] = {10, kQualifierType, 0x10, 0x02, 0, 0, 0, 64, 1, 0};

static const uint8_t usb3_configuration[57] = {
    9, kConfigurationType, 57, 0, 1, 1, 0, 0x80, 62,
    9, 4, 0, 0, 3, 0xFF, 0, 0, 0,
    7, 5, 0x01, 2, 0x00, 0x04, 0,
    6, 48, 0, 0, 0, 0,
    7, 5, 0x81, 2, 0x00, 0x04, 0,
    6, 48, 0, 0, 0, 0,
    7, 5, 0x82, 2, 0x00, 0x04, 0,
    6, 48, 15, 0, 0, 0,
};

#define USB2_CONFIGURATION(name, type, packet_low, packet_high) \
  static const uint8_t name[39] = {                             \
      9, type, 39, 0, 1, 1, 0, 0x80, 250,                       \
      9, 4, 0, 0, 3, 0xFF, 0, 0, 0,                             \
      7, 5, 0x01, 2, packet_low, packet_high, 0,                \
      7, 5, 0x81, 2, packet_low, packet_high, 0,                \
      7, 5, 0x82, 2, packet_low, packet_high, 0,                \
  }

USB2_CONFIGURATION(high_speed_configuration, kConfigurationType, 0x00, 0x02);
USB2_CONFIGURATION(full_speed_configuration, kConfigurationType, 64, 0);
USB2_CONFIGURATION(high_speed_as_other, kOtherSpeedType, 0x00, 0x02);
USB2_CONFIGURATION(full_speed_as_other, kOtherSpeedType, 64, 0);

static const uint8_t bos[22] = {
    5, kBosType, 22, 0, 2,
    7, 16, 2, 0x00, 0, 0, 0,
    10, 16, 3, 0x00, 0x08, 0x00, 3, 0, 0, 0,
};

static const uint8_t languages[4] = {4, kStringType, 0x09, 0x04};

#define STRING_DESCRIPTOR(name, string)                      \
  static const struct {                                      \
    uint8_t length;                                          \
    uint8_t type;                                            \
    uint_least16_t text[sizeof(string)];                     \
  } name = {sizeof(string) * 2, kStringType, u"" string}

STRING_DESCRIPTOR(manufacturer, LA2_USB_MANUFACTURER);
STRING_DESCRIPTOR(product, LA2_USB_PRODUCT);
STRING_DESCRIPTOR(serial, "0001");

static uint32_t find_string(uint8_t index, const uint8_t** descriptor) {
  switch (index) {
    case 0: *descriptor = languages; break;
    case 1: *descriptor = (const uint8_t*)&manufacturer; break;
    case 2: *descriptor = (const uint8_t*)&product; break;
    case 3: *descriptor = (const uint8_t*)&serial; break;
    default: return 0;
  }
  const uint8_t length = **descriptor;
  return length;
}

static uint32_t find_configuration(enum UsbSpeed speed, const uint8_t** descriptor) {
  if (speed == kUsbSuperSpeed) {
    *descriptor = usb3_configuration;
    return sizeof usb3_configuration;
  }
  *descriptor = speed == kUsbHighSpeed ? high_speed_configuration : full_speed_configuration;
  return sizeof high_speed_configuration;
}

static uint32_t find_other_speed(enum UsbSpeed speed, const uint8_t** descriptor) {
  if (speed == kUsbSuperSpeed) return 0;
  *descriptor = speed == kUsbHighSpeed ? full_speed_as_other : high_speed_as_other;
  return sizeof high_speed_as_other;
}

uint32_t usb_find_descriptor(enum UsbSpeed speed, uint8_t type, uint8_t index, const uint8_t** descriptor) {
  switch (type) {
    case kDeviceType: *descriptor = speed == kUsbSuperSpeed ? usb3_device : usb2_device; return sizeof usb3_device;
    case kConfigurationType: return find_configuration(speed, descriptor);
    case kQualifierType: *descriptor = qualifier; return speed == kUsbSuperSpeed ? 0 : sizeof qualifier;
    case kOtherSpeedType: return find_other_speed(speed, descriptor);
    case kBosType: *descriptor = bos; return sizeof bos;
    case kStringType: return find_string(index, descriptor);
    default: return 0;
  }
}
