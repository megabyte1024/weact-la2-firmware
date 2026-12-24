/*
 * SPDX-License-Identifier: MIT
 */
#ifndef WEACT_LA2_LED_H
#define WEACT_LA2_LED_H

#include <stdbool.h>
#include <stdint.h>

#define LED_BRIGHTEST_PERCENT 100u

void led_start(uint32_t bus_ticks_per_microsecond);
void led_set_bus_ticks_per_microsecond(uint32_t bus_ticks_per_microsecond);
void led_set_brightness(uint32_t percent);
void led_poll(bool capturing);

#endif
