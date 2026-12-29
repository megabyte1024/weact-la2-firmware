/*
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>

#include "chip.h"
#include "commands.h"
#include "led.h"
#include "sampler.h"
#include "stream.h"
#include "usb_link.h"

NO_RETURN void on_trap(void);
NO_RETURN void firmware_main(void);

void on_trap(void) { restart_into(kBootBootloader); }

static void let_any_hang_from_now_on_end_in_bootloader(void) {
  request_after_reset(kBootBootloader);
  start_watchdog();
}

void firmware_main(void) {
  let_any_hang_from_now_on_end_in_bootloader();
  set_up_board_power();
  reset_clocks();
  const struct ClockProfile core_400_bus_100 = {16, 0, 2, 100};
  apply_clock_profile(&core_400_bus_100);
  start_ticks();
  sampler_set_up_inputs();
  sampler_set_input_level(SAMPLER_HIGHEST_LEVEL);
  led_start(100);
  usb_start(100);

  for (;;) {
    usb_poll();
    stream_pump();
    led_poll(stream_is_running());
    const uint8_t* command;
    const uint32_t bytes = usb()->received_command(&command);
    if (bytes != 0) on_command(command, bytes);
    if (usb()->configured()) feed_watchdog();
  }
}
