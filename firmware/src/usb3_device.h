/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_USB3_DEVICE_H
#define WEACT_LA2_USB3_DEVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "usb_controller.h"

void usb3_start(uint32_t bus_ticks_per_microsecond);
void usb3_set_bus_ticks_per_microsecond(uint32_t bus_ticks_per_microsecond);

bool usb3_link_is_up(void);
uint32_t usb3_link_recoveries(void);

extern const struct UsbController usb3_controller;

#endif
