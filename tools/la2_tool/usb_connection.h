/*
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace la2 {

struct Received {
    std::span<const uint8_t> bytes;
    std::size_t requested = 0;
    std::string error;
};

class UsbStream {
   public:
    virtual ~UsbStream() = default;
    virtual std::size_t inFlight() const = 0;
    virtual void handleEvents(unsigned timeoutMs) = 0;
};

class UsbConnection {
   public:
    using ReadAgain = std::function<bool(const Received&)>;

    virtual ~UsbConnection() = default;
    virtual std::expected<std::size_t, std::string> bulk(uint8_t endpoint, std::span<uint8_t> data,
                                                         unsigned timeoutMs) = 0;
    virtual std::expected<std::size_t, std::string> standardRequest(uint8_t request, uint16_t value, uint16_t index,
                                                                    std::span<uint8_t> data, unsigned timeoutMs) = 0;
    virtual bool hasStandardRequests() const = 0;
    virtual std::expected<void, std::string> clearHalt(uint8_t endpoint) = 0;
    virtual std::unique_ptr<UsbStream> stream(uint8_t endpoint, std::size_t transfers, std::size_t transferBytes,
                                              ReadAgain onReceived) = 0;
};

std::expected<std::unique_ptr<UsbConnection>, std::string> openOwnFirmware();

std::expected<std::unique_ptr<UsbConnection>, std::string> openOwnFirmwareWithLibusb();

}
