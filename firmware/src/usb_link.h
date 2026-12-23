/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_USB_LINK_H
#define WEACT_LA2_USB_LINK_H

#include <stdint.h>

#include "usb_controller.h"

#define USB3_GRACE_MICROSECONDS 500000u

void usb_start(uint32_t bus_ticks_per_microsecond);
void usb_set_bus_ticks_per_microsecond(uint32_t bus_ticks_per_microsecond);
void usb_poll(void);

const struct UsbController* usb(void);
uint32_t usb_stream_resets(void);

#endif
