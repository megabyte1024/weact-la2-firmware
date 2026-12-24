/*
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace la2 {

inline constexpr std::size_t kWchHeaderBytes = 8;
inline constexpr std::size_t kWchMostTransferBytes = 0x400000;

bool isWchDriver(std::string_view service);

std::vector<uint8_t> wchReadRequest(uint8_t endpoint, std::size_t bytes);
std::vector<uint8_t> wchWriteRequest(uint8_t endpoint, std::span<const uint8_t> data);
std::vector<uint8_t> wchTimeoutRequest(uint32_t milliseconds);
std::vector<uint8_t> wchResetRequest(uint8_t endpoint);

std::expected<std::size_t, std::string> wchBytesMoved(std::span<const uint8_t> reply, std::size_t requested);

}
