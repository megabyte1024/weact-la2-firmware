/*
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>

namespace la2 {

inline constexpr uint16_t kVendorId = 0x1A86;
inline constexpr uint16_t kProductId = 0x5537;

std::expected<std::size_t, std::string> chooseOwnFirmware(std::span<const std::string> products);

std::string usbDeviceName(uint8_t bus, std::span<const uint8_t> ports);

}
