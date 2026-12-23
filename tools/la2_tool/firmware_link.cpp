/*
 * SPDX-License-Identifier: MIT
 */
#include "firmware_link.h"

#include <array>
#include <cstring>
#include <format>

namespace la2 {

namespace {

constexpr uint16_t kVendorId = 0x1A86;
constexpr uint16_t kProductId = 0x5537;
constexpr uint8_t kCommandOut = 0x01;
constexpr uint8_t kCommandIn = 0x81;
constexpr uint8_t kStreamIn = 0x82;
constexpr unsigned kTimeoutMs = 1000;

void append(std::vector<uint8_t>& bytes, uint32_t word) {
    for (int shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<uint8_t>(word >> shift));
    }
}

bool isOwnFirmware(libusb_device_handle* handle) {
    libusb_device_descriptor descriptor;
    std::array<unsigned char, 64> product{};
    return libusb_get_device_descriptor(libusb_get_device(handle), &descriptor) == 0 &&
           libusb_get_string_descriptor_ascii(handle, descriptor.iProduct, product.data(), product.size()) > 0 &&
           std::strcmp(reinterpret_cast<const char*>(product.data()), LA2_USB_PRODUCT) == 0;
}

}

std::expected<std::unique_ptr<FirmwareLink>, std::string> FirmwareLink::open() {
    libusb_context* context = nullptr;
    if (const int error = libusb_init(&context); error != 0) {
        return std::unexpected(std::format("USB initialization failed: {}", libusb_error_name(error)));
    }
    libusb_device_handle* handle = libusb_open_device_with_vid_pid(context, kVendorId, kProductId);
    if (handle == nullptr) {
        libusb_exit(context);
        return std::unexpected("no LA2 found");
    }
    if (!isOwnFirmware(handle)) {
        libusb_close(handle);
        libusb_exit(context);
        return std::unexpected("LA2 does not run own firmware");
    }
    if (const int error = libusb_claim_interface(handle, 0); error != 0) {
        libusb_close(handle);
        libusb_exit(context);
        return std::unexpected(std::format("LA2 is in use: {}", libusb_error_name(error)));
    }
    return std::unique_ptr<FirmwareLink>(new FirmwareLink(context, handle));
}

FirmwareLink::~FirmwareLink() {
    libusb_release_interface(handle_, 0);
    libusb_close(handle_);
    libusb_exit(context_);
}

std::expected<std::vector<uint32_t>, std::string> FirmwareLink::run(Command command, std::span<const uint8_t> arguments) {
    std::vector<uint8_t> packet{static_cast<uint8_t>(command), ++tag_, 0, 0};
    packet.insert(packet.end(), arguments.begin(), arguments.end());
    int transferred = 0;
    if (const int error = libusb_bulk_transfer(handle_, kCommandOut, packet.data(), static_cast<int>(packet.size()),
                                               &transferred, kTimeoutMs);
        error != 0) {
        return std::unexpected(std::format("command {:#04x} not sent: {}", packet[0], libusb_error_name(error)));
    }
    std::array<uint8_t, 1024> reply;
    do {
        if (const int error = libusb_bulk_transfer(handle_, kCommandIn, reply.data(), reply.size(), &transferred, kTimeoutMs);
            error != 0) {
            return std::unexpected(std::format("command {:#04x} not answered: {}", packet[0], libusb_error_name(error)));
        }
    } while (transferred < 4 || reply[0] != packet[0] || reply[1] != tag_);
    if (reply[2] != 0) {
        return std::unexpected(std::format("command {:#04x} refused: result {}", packet[0], reply[2]));
    }
    std::vector<uint32_t> words((static_cast<size_t>(transferred) - 4) / 4);
    std::memcpy(words.data(), reply.data() + 4, words.size() * 4);
    return words;
}

std::expected<void, std::string> FirmwareLink::setClock(const ClockSetting& clock) {
    const std::array arguments{clock.pllMultiplierCode, clock.corePrescalerCode, clock.busPrescalerCode, clock.busMegahertz};
    return run(kCommandSetClock, arguments).transform([](const auto&) {});
}

std::expected<uint32_t, std::string> FirmwareLink::readWord(uint32_t address) {
    std::vector<uint8_t> arguments;
    append(arguments, address);
    append(arguments, 1);
    return run(kCommandReadWords, arguments).transform([](const auto& words) { return words.at(0); });
}

std::expected<void, std::string> FirmwareLink::writeWord(uint32_t address, uint32_t value) {
    std::vector<uint8_t> arguments;
    append(arguments, address);
    append(arguments, value);
    return run(kCommandWriteWord, arguments).transform([](const auto&) {});
}

std::expected<void, std::string> FirmwareLink::stopAndFlush() {
    const auto stopped = run(kCommandStopStream);
    if (!stopped) {
        return std::unexpected(stopped.error());
    }
    if (const int error = libusb_clear_halt(handle_, kStreamIn); error != 0) {
        return std::unexpected(std::format("stream not cleared: {}", libusb_error_name(error)));
    }
    return {};
}

void FirmwareLink::restart(uint8_t target) {
    std::array<uint8_t, 2> packet{kCommandRestart, target};
    int transferred = 0;
    libusb_bulk_transfer(handle_, kCommandOut, packet.data(), packet.size(), &transferred, kTimeoutMs);
}

}
