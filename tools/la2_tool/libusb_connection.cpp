/*
 * SPDX-License-Identifier: MIT
 */
#include "usb_connection.h"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#endif

#include <libusb.h>

#include "device_choice.h"

namespace la2 {

namespace {

constexpr uint8_t kDeviceToHost = 0x80;

#ifdef __linux__
std::string productOf(libusb_device* device) {
    std::array<uint8_t, 8> ports{};
    const int depth = libusb_get_port_numbers(device, ports.data(), static_cast<int>(ports.size()));
    if (depth <= 0) {
        return {};
    }
    const auto name =
        usbDeviceName(libusb_get_bus_number(device), std::span(ports).first(static_cast<std::size_t>(depth)));
    std::ifstream file(std::format("/sys/bus/usb/devices/{}/product", name));
    std::string product;
    std::getline(file, product);
    return product;
}
#else
std::string productOf(libusb_device* device) {
    libusb_device_descriptor descriptor;
    libusb_device_handle* handle = nullptr;
    if (libusb_get_device_descriptor(device, &descriptor) != 0 || libusb_open(device, &handle) != 0) {
        return {};
    }
    std::array<unsigned char, 64> product{};
    const int size = libusb_get_string_descriptor_ascii(handle, descriptor.iProduct, product.data(),
                                                        static_cast<int>(product.size()));
    libusb_close(handle);
    return size > 0 ? std::string(product.begin(), product.begin() + size) : std::string();
}
#endif

std::expected<libusb_device_handle*, std::string> openAmong(std::span<libusb_device* const> connected) {
    std::vector<libusb_device*> candidates;
    std::vector<std::string> products;
    for (libusb_device* device : connected) {
        libusb_device_descriptor descriptor;
        if (libusb_get_device_descriptor(device, &descriptor) == 0 && descriptor.idVendor == kVendorId &&
            descriptor.idProduct == kProductId) {
            candidates.push_back(device);
            products.push_back(productOf(device));
        }
    }
    const auto chosen = chooseOwnFirmware(products);
    if (!chosen) {
        return std::unexpected(chosen.error());
    }
    libusb_device_handle* handle = nullptr;
    if (const int error = libusb_open(candidates[*chosen], &handle); error != 0) {
        return std::unexpected(std::format("LA2 cannot be opened: {}", libusb_error_name(error)));
    }
    return handle;
}

// WHY: Without WinUSB's RAW_IO the pauses between transfers leave too little speed for 400 MB/s.
bool setRawIo([[maybe_unused]] libusb_device_handle* handle, [[maybe_unused]] uint8_t endpoint,
              [[maybe_unused]] bool on, [[maybe_unused]] std::size_t transferBytes) {
#if defined(_WIN32) && LIBUSB_API_VERSION >= 0x0100010C
    if (libusb_endpoint_supports_raw_io(handle, endpoint) != 1) {
        return false;
    }
    const int limit = libusb_get_max_raw_io_transfer_size(handle, endpoint);
    if (limit > 0 && transferBytes > static_cast<std::size_t>(limit)) {
        return false;
    }
    return libusb_endpoint_set_raw_io(handle, endpoint, on ? 1 : 0) == 0;
#else
    return false;
#endif
}

class LibusbStream final : public UsbStream {
   public:
    LibusbStream(libusb_context* context, libusb_device_handle* handle, uint8_t endpoint, std::size_t transfers,
                 std::size_t transferBytes, UsbConnection::ReadAgain onReceived)
        : context_(context),
          handle_(handle),
          endpoint_(endpoint),
          onReceived_(std::move(onReceived)),
          buffers_(transfers, std::vector<uint8_t>(transferBytes)),
          rawIo_(setRawIo(handle, endpoint, true, transferBytes)) {
        for (auto& buffer : buffers_) {
            auto* transfer = libusb_alloc_transfer(0);
            libusb_fill_bulk_transfer(transfer, handle, endpoint, buffer.data(), static_cast<int>(buffer.size()),
                                      onTransfer, this, 0);
            transfers_.push_back(transfer);
            if (libusb_submit_transfer(transfer) == 0) {
                ++inFlight_;
            }
        }
    }
    LibusbStream(const LibusbStream&) = delete;
    LibusbStream& operator=(const LibusbStream&) = delete;
    ~LibusbStream() override {
        cancelled_ = true;
        for (auto* transfer : transfers_) {
            libusb_cancel_transfer(transfer);
        }
        while (inFlight_ > 0) {
            handleEvents(10);
        }
        for (auto* transfer : transfers_) {
            libusb_free_transfer(transfer);
        }
        if (rawIo_) {
            setRawIo(handle_, endpoint_, false, 0);
        }
    }

    std::size_t inFlight() const override { return inFlight_; }

    void handleEvents(unsigned timeoutMs) override {
        timeval timeout{0, static_cast<decltype(timeval::tv_usec)>(timeoutMs * 1000)};
        libusb_handle_events_timeout(context_, &timeout);
    }

   private:
    static void LIBUSB_CALL onTransfer(libusb_transfer* transfer) {
        auto& stream = *static_cast<LibusbStream*>(transfer->user_data);
        Received received{.bytes = {transfer->buffer, static_cast<std::size_t>(transfer->actual_length)},
                          .requested = static_cast<std::size_t>(transfer->length),
                          .error = {}};
        if (transfer->status != LIBUSB_TRANSFER_COMPLETED) {
            received.error = libusb_error_name(-static_cast<int>(transfer->status));
        }
        if (stream.onReceived_(received) && !stream.cancelled_ && libusb_submit_transfer(transfer) == 0) {
            return;
        }
        --stream.inFlight_;
    }

    libusb_context* context_;
    libusb_device_handle* handle_;
    uint8_t endpoint_;
    UsbConnection::ReadAgain onReceived_;
    std::vector<std::vector<uint8_t>> buffers_;
    bool rawIo_;
    std::vector<libusb_transfer*> transfers_;
    std::size_t inFlight_ = 0;
    bool cancelled_ = false;
};

class LibusbConnection final : public UsbConnection {
   public:
    LibusbConnection(libusb_context* context, libusb_device_handle* handle) : context_(context), handle_(handle) {}
    LibusbConnection(const LibusbConnection&) = delete;
    LibusbConnection& operator=(const LibusbConnection&) = delete;
    ~LibusbConnection() override {
        libusb_release_interface(handle_, 0);
        libusb_close(handle_);
        libusb_exit(context_);
    }

    std::expected<std::size_t, std::string> bulk(uint8_t endpoint, std::span<uint8_t> data,
                                                 unsigned timeoutMs) override {
        int transferred = 0;
        if (const int error = libusb_bulk_transfer(handle_, endpoint, data.data(), static_cast<int>(data.size()),
                                                   &transferred, timeoutMs);
            error != 0) {
            return std::unexpected(libusb_error_name(error));
        }
        return static_cast<std::size_t>(transferred);
    }

    std::expected<std::size_t, std::string> standardRequest(uint8_t request, uint16_t value, uint16_t index,
                                                            std::span<uint8_t> data, unsigned timeoutMs) override {
        const int received = libusb_control_transfer(handle_, kDeviceToHost, request, value, index, data.data(),
                                                     static_cast<uint16_t>(data.size()), timeoutMs);
        if (received < 0) {
            return std::unexpected(libusb_error_name(received));
        }
        return static_cast<std::size_t>(received);
    }

    bool hasStandardRequests() const override { return true; }

    std::expected<void, std::string> clearHalt(uint8_t endpoint) override {
        if (const int error = libusb_clear_halt(handle_, endpoint); error != 0) {
            return std::unexpected(libusb_error_name(error));
        }
        return {};
    }

    std::unique_ptr<UsbStream> stream(uint8_t endpoint, std::size_t transfers, std::size_t transferBytes,
                                      ReadAgain onReceived) override {
        return std::make_unique<LibusbStream>(context_, handle_, endpoint, transfers, transferBytes,
                                              std::move(onReceived));
    }

   private:
    libusb_context* context_;
    libusb_device_handle* handle_;
};

}

std::expected<std::unique_ptr<UsbConnection>, std::string> openOwnFirmwareWithLibusb() {
    libusb_context* context = nullptr;
    if (const int error = libusb_init(&context); error != 0) {
        return std::unexpected(std::format("USB initialization failed: {}", libusb_error_name(error)));
    }
    libusb_device** devices = nullptr;
    const auto count = libusb_get_device_list(context, &devices);
    const auto handle = openAmong(std::span(devices, count > 0 ? static_cast<std::size_t>(count) : 0));
    if (count >= 0) {
        libusb_free_device_list(devices, 1);
    }
    if (!handle) {
        libusb_exit(context);
        return std::unexpected(handle.error());
    }
    if (const int error = libusb_claim_interface(*handle, 0); error != 0) {
        libusb_close(*handle);
        libusb_exit(context);
        return std::unexpected(std::format("LA2 is in use: {}", libusb_error_name(error)));
    }
    return std::make_unique<LibusbConnection>(context, *handle);
}

#ifndef _WIN32
std::expected<std::unique_ptr<UsbConnection>, std::string> openOwnFirmware() { return openOwnFirmwareWithLibusb(); }
#endif

}
