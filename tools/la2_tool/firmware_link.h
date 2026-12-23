/*
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <libusb.h>

#include "own_firmware_protocol.h"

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
    ~FirmwareLink();
    FirmwareLink(const FirmwareLink&) = delete;
    FirmwareLink& operator=(const FirmwareLink&) = delete;

    std::expected<std::vector<uint32_t>, std::string> run(Command command, std::span<const uint8_t> arguments = {});
    std::expected<void, std::string> setClock(const ClockSetting& clock);
    std::expected<uint32_t, std::string> readWord(uint32_t address);
    std::expected<void, std::string> writeWord(uint32_t address, uint32_t value);
    std::expected<void, std::string> stopAndFlush();
    void restart(uint8_t target);

    libusb_device_handle* handle() const { return handle_; }
    libusb_context* context() const { return context_; }

   private:
    FirmwareLink(libusb_context* context, libusb_device_handle* handle) : context_(context), handle_(handle) {}

    libusb_context* context_;
    libusb_device_handle* handle_;
    uint8_t tag_ = 0;
};

}
