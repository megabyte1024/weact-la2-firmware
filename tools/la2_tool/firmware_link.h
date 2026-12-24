/*
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "own_firmware_protocol.h"
#include "usb_connection.h"

namespace la2 {

struct ClockSetting {
    uint8_t pllMultiplierCode;
    uint8_t corePrescalerCode;
    uint8_t busPrescalerCode;
    uint8_t busMegahertz;
};

class FirmwareLink {
   public:
    static std::expected<std::unique_ptr<FirmwareLink>, std::string> open();
    explicit FirmwareLink(std::unique_ptr<UsbConnection> connection) : connection_(std::move(connection)) {}

    std::expected<std::vector<uint32_t>, std::string> run(Command command, std::span<const uint8_t> arguments = {});
    std::expected<void, std::string> setClock(const ClockSetting& clock);
    std::expected<uint32_t, std::string> readWord(uint32_t address);
    std::expected<void, std::string> writeWord(uint32_t address, uint32_t value);
    std::expected<void, std::string> stopAndFlush();
    void restart(uint8_t target);

    UsbConnection& connection() const { return *connection_; }

   private:
    std::unique_ptr<UsbConnection> connection_;
    uint8_t tag_ = 0;
};

}
