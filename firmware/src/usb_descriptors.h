/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_USB_DESCRIPTORS_H
#define WEACT_LA2_USB_DESCRIPTORS_H

#include <stdint.h>

enum UsbSpeed : uint8_t { kUsbFullSpeed, kUsbHighSpeed, kUsbSuperSpeed };

uint32_t usb_find_descriptor(enum UsbSpeed speed, uint8_t type, uint8_t index, const uint8_t** descriptor);

#endif
