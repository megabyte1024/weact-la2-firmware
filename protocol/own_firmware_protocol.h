/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_OWN_FIRMWARE_PROTOCOL_H
#define WEACT_LA2_OWN_FIRMWARE_PROTOCOL_H

#include <stdint.h>

#define LA2_USB_MANUFACTURER "bitoscope"
#define LA2_USB_PRODUCT "LA2 own firmware"

enum Command {
  kCommandInfo = 0x01,
  kCommandSetClock = 0x02,
  kCommandStartStream = 0x03,
  kCommandStopStream = 0x04,
  kCommandCounters = 0x05,
  kCommandReadWords = 0x06,
  kCommandWriteWord = 0x07,
  kCommandSetInputLevel = 0x08,
  kCommandSetLedBrightness = 0x09,
  kCommandRestart = 0xAE,
};

enum CommandResult { kResultDone = 0, kResultBadCommand = 1, kResultBadArgument = 2 };

enum StreamSource { kSourceOff = 0, kSourceConstant = 1, kSourceNumbered = 2, kSourceSampler = 3 };

enum StreamEnd { kEndNone = 0, kEndRingFull = 1, kEndSamplesLost = 2 };

enum { kCommandHeaderBytes = 4, kEndReasonCounter = 7 };

#endif
