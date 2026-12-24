/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_USB_CONTROLLER_H
#define WEACT_LA2_USB_CONTROLLER_H

#include <stdbool.h>
#include <stdint.h>

#define USB_COMMAND_BYTES 1024u
#define USB_STREAM_BLOCKS_QUEUED 4u

struct UsbController {
  void (*poll)(void);
  bool (*configured)(void);
  uint32_t (*received_command)(const uint8_t** command);
  void (*send_reply)(const uint8_t* reply, uint32_t bytes);
  uint32_t (*stream_blocks_finished)(void);
  void (*queue_stream_block)(uint32_t address, uint32_t bytes);
  void (*queue_stream_end)(void);
  void (*clear_stream)(void);
  uint32_t (*stream_resets)(void);
};

#endif
