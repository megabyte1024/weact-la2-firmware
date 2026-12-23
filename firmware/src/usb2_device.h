/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_USB2_DEVICE_H
#define WEACT_LA2_USB2_DEVICE_H

#include "usb_controller.h"

void usb2_attach(void);
void usb2_detach(void);

extern const struct UsbController usb2_controller;

#endif
