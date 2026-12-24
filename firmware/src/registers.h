/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_REGISTERS_H
#define WEACT_LA2_REGISTERS_H

#include <stdint.h>

#define REG32(address) (*(volatile uint32_t*)(address))
#define REG16(address) (*(volatile uint16_t*)(address))
#define REG8(address) (*(volatile uint8_t*)(address))

#define WATCHDOG_KEY REG32(0x40003000u)
#define WATCHDOG_PRESCALER REG32(0x40003004u)
#define WATCHDOG_RELOAD REG32(0x40003008u)
#define POWER_CONTROL REG32(0x40007000u)
#define DAC_CONTROL REG32(0x40007400u)
#define DAC_CHANNEL2_DATA REG32(0x40007414u)
#define SWPMI_OPTIONS REG32(0x40008424u)
#define AFIO_CONFIG1 REG32(0x40010000u)
#define FLASH_CONTROL REG32(0x40022000u)
#define SYSTEM_CONFIG0 REG32(0x5003C000u)
#define SYSTEM_CONFIG6 REG32(0x5003C018u)
#define INTERRUPT_RESET_CONTROL REG32(0xE000E048u)
#define INTERRUPT_DISABLE(bank) REG32(0xE000E180u + 4u * (bank))
#define SYSTICK_CONTROL REG32(0xE000F000u)
#define SYSTICK_COUNT_LOW REG32(0xE000F008u)
#define SYSTICK_COUNT_HIGH REG32(0xE000F00Cu)
#define SYSTICK_COMPARE_LOW REG32(0xE000F010u)
#define SYSTICK_COMPARE_HIGH REG32(0xE000F014u)

enum {
  kPortA = 0x40010800u,
  kPortB = 0x40010C00u,
  kPortC = 0x40011000u,
  kPortD = 0x40011400u,
  kPortE = 0x40011800u,
  kPortF = 0x40011C00u,
};
#define PORT_CONFIG(port, pin) REG32((port) + (pin) / 8u * 4u)
#define PORT_INPUTS(port) REG32((port) + 0x08u)
#define PORT_SET(port) REG32((port) + 0x10u)
#define PORT_CLEAR(port) REG32((port) + 0x14u)
#define PORT_SPEED(port) REG32((port) + 0x1Cu)

#define RCC_CONTROL REG32(0x40021000u)
#define RCC_CONFIG0 REG32(0x40021004u)
#define RCC_PLL_CONFIG REG32(0x40021008u)
#define RCC_INTERRUPT REG32(0x4002100Cu)
#define RCC_HB_ENABLE REG32(0x40021018u)
#define RCC_HB2_ENABLE REG32(0x4002101Cu)
#define RCC_HB1_ENABLE REG32(0x40021020u)
#define RCC_HB_RESET REG32(0x4002102Cu)
#define RCC_UHSIF_CLOCK REG32(0x40021030u)
#define RCC_PLL_CONFIG2 REG32(0x40021034u)

enum {
  kHsiOn = 1u << 0,
  kHsiReady = 1u << 1,
  kHseOn = 1u << 16,
  kHseReady = 1u << 17,
  kUsbHsPllOn = 1u << 20,
  kUsbHsPllReady = 1u << 21,
  kUsbSsPllOn = 1u << 22,
  kUsbSsPllReady = 1u << 23,
  kPllOn = 1u << 24,
  kPllReady = 1u << 25,

  kSystemClockSwitch = 3u << 0,
  kSystemClockStatus = 3u << 2,
  kSystemClockIsPll = 2u << 2,
  kCorePrescalerShift = 4u,
  kBusPrescalerShift = 16u,
  kPipeOn = 1u << 22,
  kUtmiOn = 1u << 23,
  kPllSourceHse = 1u << 5,

  kDma1Clock = 1u << 0,
  kUsb2Clock = 1u << 11,
  kUsb3Clock = 1u << 12,
  kUhsifEnable = 1u << 18,
  kTimer5Clock = 1u << 3,
  kPowerClock = 1u << 28,
  kDacClock = 1u << 29,
};
static const uint32_t kSystemPllGate = 1u << 31;
static const uint32_t kSwpmiClock = 1u << 31;

static inline void memory_fence(void) {
  // WHY: "memory" stops the compiler from moving buffer accesses past the register writes that start DMA on them.
  __asm__ volatile("fence" : : : "memory");
}

#endif
