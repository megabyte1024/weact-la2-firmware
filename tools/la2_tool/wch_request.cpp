/*
 * SPDX-License-Identifier: MIT
 */
#include "wch_request.h"

#include <algorithm>
#include <array>
#include <format>

namespace la2 {

namespace {

constexpr uint32_t kRead = 0x10000;
constexpr uint32_t kWrite = 0x20000;
constexpr uint32_t kResetEndpoint = 0x0D;
constexpr uint32_t kSetTimeouts = 0x0F;
constexpr std::size_t kSettingBytes = 72;

void put(std::vector<uint8_t>& bytes, std::size_t offset, std::size_t word) {
    for (std::size_t i = 0; i < 4; ++i) {
        bytes[offset + i] = static_cast<uint8_t>(word >> (8 * i));
    }
}

uint32_t endpointNumber(uint8_t endpoint) { return endpoint & 0x0Fu; }

std::vector<uint8_t> request(std::size_t size, uint32_t function, std::size_t length) {
    std::vector<uint8_t> bytes(size);
    put(bytes, 0, function);
    put(bytes, 4, length);
    return bytes;
}

}

bool isWchDriver(std::string_view service) {
    constexpr std::array<std::string_view, 3> names{"ch375", "ch375_a64", "ch375_m64"};
    const auto lowerCase = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return std::ranges::any_of(
        names, [&](std::string_view name) { return std::ranges::equal(service, name, {}, lowerCase); });
}

std::vector<uint8_t> wchReadRequest(uint8_t endpoint, std::size_t bytes) {
    return request(kWchHeaderBytes, kRead | (endpointNumber(endpoint) - 1), bytes);
}

std::vector<uint8_t> wchWriteRequest(uint8_t endpoint, std::span<const uint8_t> data) {
    auto bytes = request(kWchHeaderBytes + data.size(), kWrite | (endpointNumber(endpoint) - 1), data.size());
    std::ranges::copy(data, bytes.begin() + kWchHeaderBytes);
    return bytes;
}

std::vector<uint8_t> wchTimeoutRequest(uint32_t milliseconds) {
    constexpr std::size_t timeouts = 4;
    auto bytes = request(kSettingBytes, kSetTimeouts, timeouts * 4);
    for (std::size_t i = 0; i < timeouts; ++i) {
        put(bytes, kWchHeaderBytes + 4 * i, milliseconds);
    }
    return bytes;
}

std::vector<uint8_t> wchResetRequest(uint8_t endpoint) {
    auto bytes = request(kSettingBytes, kResetEndpoint, 4);
    put(bytes, kWchHeaderBytes, 2 * endpointNumber(endpoint) + 14);
    return bytes;
}

std::expected<std::size_t, std::string> wchBytesMoved(std::span<const uint8_t> reply, std::size_t requested) {
    if (reply.size() < kWchHeaderBytes) {
        return std::unexpected(std::format("WCH driver answered only {} bytes", reply.size()));
    }
    std::size_t moved = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        moved |= std::size_t{reply[4 + i]} << (8 * i);
    }
    if (moved > requested) {
        return std::unexpected(std::format("WCH driver reported {} of {} bytes", moved, requested));
    }
    return moved;
}

}
