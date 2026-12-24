/*
 * SPDX-License-Identifier: MIT
 */
#include "usb_link.h"

#include "chip.h"
#include "usb2_device.h"
#include "usb3_device.h"

static struct LinkState {
  uint32_t ticks_per_microsecond;
  uint32_t usb3_last_up;
  bool on_usb2;
} state;

void usb_start(uint32_t bus_ticks_per_microsecond) {
  state = (struct LinkState){.ticks_per_microsecond = bus_ticks_per_microsecond, .usb3_last_up = ticks()};
  usb3_start(bus_ticks_per_microsecond);
}

void usb_set_bus_ticks_per_microsecond(uint32_t bus_ticks_per_microsecond) {
  state.ticks_per_microsecond = bus_ticks_per_microsecond;
  usb3_set_bus_ticks_per_microsecond(bus_ticks_per_microsecond);
}

void usb_poll(void) {
  usb3_controller.poll();
  if (state.on_usb2) usb2_controller.poll();

  if (usb3_link_is_up()) {
    state.usb3_last_up = ticks();
    if (state.on_usb2) usb2_detach();
    state.on_usb2 = false;
  } else if (!state.on_usb2 && ticks() - state.usb3_last_up >= USB3_GRACE_MICROSECONDS * state.ticks_per_microsecond) {
    state.on_usb2 = true;
    usb2_attach();
  }
}

const struct UsbController* usb(void) { return state.on_usb2 ? &usb2_controller : &usb3_controller; }

uint32_t usb_stream_resets(void) { return usb3_controller.stream_resets() + usb2_controller.stream_resets(); }
