/*
 * SPDX-License-Identifier: MIT
 */
#include "usb_connection.h"

#include <windows.h>

#include <cfgmgr32.h>
#include <initguid.h>

#include <devpkey.h>

#include <algorithm>
#include <cwchar>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "device_choice.h"
#include "wch_request.h"

namespace la2 {

namespace {

constexpr DWORD kWchControlCode = 0x223CDC;
constexpr GUID kWchInterface = {0x5E7F6BDF, 0x1CE5, 0x4D78, {0xBB, 0xCF, 0xD2, 0x0C, 0x44, 0x32, 0x9F, 0x7D}};
constexpr DWORD kCancelLimitMs = 2000;
constexpr uint32_t kDriverTimeoutMs = 300'000;

struct WindowsDevice {
    std::wstring instance;
    std::string product;
    std::string service;
};

std::string windowsError(DWORD error) {
    switch (error) {
        case ERROR_SEM_TIMEOUT:
        case ERROR_TIMEOUT:
        case ERROR_OPERATION_ABORTED: return "timed out";
        case ERROR_FILE_NOT_FOUND:
        case ERROR_NO_SUCH_DEVICE:
        case ERROR_DEVICE_NOT_CONNECTED: return "device is gone";
        default: return std::format("Windows error {}", error);
    }
}

std::string textProperty(DEVINST node, const DEVPROPKEY& key) {
    std::wstring text(256, L'\0');
    DEVPROPTYPE type = 0;
    auto size = static_cast<ULONG>(text.size() * sizeof(wchar_t));
    if (CM_Get_DevNode_PropertyW(node, &key, &type, reinterpret_cast<PBYTE>(text.data()), &size, 0) != CR_SUCCESS ||
        type != DEVPROP_TYPE_STRING) {
        return {};
    }
    std::string ascii;
    for (std::size_t i = 0; i < text.size() && text[i] != L'\0'; ++i) {
        ascii.push_back(text[i] < 0x80 ? static_cast<char>(text[i]) : '?');
    }
    return ascii;
}

std::vector<WindowsDevice> connectedDevices() {
    constexpr ULONG present = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
    ULONG length = 0;
    if (CM_Get_Device_ID_List_SizeW(&length, L"USB", present) != CR_SUCCESS) {
        return {};
    }
    std::wstring instances(length + 1, L'\0');
    if (CM_Get_Device_ID_ListW(L"USB", instances.data(), length, present) != CR_SUCCESS) {
        return {};
    }
    const std::wstring wanted = std::format(L"USB\\VID_{:04X}&PID_{:04X}\\", kVendorId, kProductId);
    std::vector<WindowsDevice> devices;
    for (std::size_t at = 0; instances[at] != L'\0'; at += std::wcslen(&instances[at]) + 1) {
        std::wstring instance(&instances[at]);
        DEVINST node = 0;
        if (_wcsnicmp(instance.c_str(), wanted.c_str(), wanted.size()) == 0 &&
            CM_Locate_DevNodeW(&node, instance.data(), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS) {
            devices.push_back({std::move(instance), textProperty(node, DEVPKEY_Device_BusReportedDeviceDesc),
                               textProperty(node, DEVPKEY_Device_Service)});
        }
    }
    return devices;
}

std::wstring wchPath(std::wstring instance) {
    GUID guid = kWchInterface;
    ULONG length = 0;
    if (CM_Get_Device_Interface_List_SizeW(&length, &guid, instance.data(), CM_GET_DEVICE_INTERFACE_LIST_PRESENT) !=
        CR_SUCCESS) {
        return {};
    }
    std::wstring paths(length + 1, L'\0');
    if (CM_Get_Device_Interface_ListW(&guid, instance.data(), paths.data(), length,
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) {
        return {};
    }
    return paths.c_str();
}

class WchTransfer {
   public:
    explicit WchTransfer(HANDLE device) : device_(device) {
        overlapped_.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    WchTransfer(const WchTransfer&) = delete;
    WchTransfer& operator=(const WchTransfer&) = delete;
    ~WchTransfer() { CloseHandle(overlapped_.hEvent); }

    bool start(std::vector<uint8_t> request, std::size_t replyBytes) {
        request_ = std::move(request);
        reply_.resize(std::max(request_.size(), kWchHeaderBytes + replyBytes));
        return startAgain();
    }

    bool startAgain() {
        const HANDLE event = overlapped_.hEvent;
        overlapped_ = {};
        overlapped_.hEvent = event;
        ResetEvent(event);
        error_ = DeviceIoControl(device_, kWchControlCode, request_.data(), static_cast<DWORD>(request_.size()),
                                 reply_.data(), static_cast<DWORD>(reply_.size()), nullptr, &overlapped_)
                     ? ERROR_SUCCESS
                     : GetLastError();
        return error_ == ERROR_SUCCESS || error_ == ERROR_IO_PENDING;
    }

    bool finished(DWORD timeoutMs) { return WaitForSingleObject(overlapped_.hEvent, timeoutMs) == WAIT_OBJECT_0; }

    void cancel() { CancelIoEx(device_, &overlapped_); }

    std::expected<std::span<const uint8_t>, DWORD> reply() {
        if (error_ != ERROR_SUCCESS && error_ != ERROR_IO_PENDING) {
            return std::unexpected(error_);
        }
        DWORD bytes = 0;
        if (!GetOverlappedResult(device_, &overlapped_, &bytes, FALSE)) {
            return std::unexpected(GetLastError());
        }
        return std::span<const uint8_t>(reply_).first(std::min<std::size_t>(bytes, reply_.size()));
    }

   private:
    HANDLE device_;
    OVERLAPPED overlapped_{};
    std::vector<uint8_t> request_;
    std::vector<uint8_t> reply_;
    DWORD error_ = ERROR_SUCCESS;
};

// WHY: The driver still writes into the buffers of a transfer whose cancel it never finished: never free them.
void leaveToDriver(std::unique_ptr<WchTransfer> transfer) { (void)transfer.release(); }

class WchStream final : public UsbStream {
   public:
    WchStream(HANDLE device, uint8_t endpoint, std::size_t transfers, std::size_t transferBytes,
              UsbConnection::ReadAgain onReceived)
        : transferBytes_(transferBytes), onReceived_(std::move(onReceived)) {
        for (std::size_t i = 0; i < transfers; ++i) {
            auto transfer = std::make_unique<WchTransfer>(device);
            if (!transfer->start(wchReadRequest(endpoint, transferBytes), transferBytes)) {
                break;
            }
            waiting_.push_back(std::move(transfer));
        }
    }
    WchStream(const WchStream&) = delete;
    WchStream& operator=(const WchStream&) = delete;
    ~WchStream() override {
        for (auto& transfer : waiting_) {
            transfer->cancel();
        }
        for (auto& transfer : waiting_) {
            if (!transfer->finished(kCancelLimitMs)) {
                leaveToDriver(std::move(transfer));
            }
        }
    }

    std::size_t inFlight() const override { return waiting_.size(); }

    void handleEvents(unsigned timeoutMs) override {
        // WHY: Transfers of one endpoint finish in the order they were started, so only the oldest is waited for.
        // WHY: Each transfer is taken once: at full speed the next one is always finished, and the caller would never return.
        DWORD wait = timeoutMs;
        for (std::size_t left = waiting_.size(); left > 0 && waiting_.front()->finished(wait); --left, wait = 0) {
            auto transfer = std::move(waiting_.front());
            waiting_.erase(waiting_.begin());
            if (onReceived_(received(*transfer)) && transfer->startAgain()) {
                waiting_.push_back(std::move(transfer));
            }
        }
    }

   private:
    Received received(WchTransfer& transfer) const {
        const auto reply = transfer.reply();
        if (!reply) {
            return {.bytes = {}, .requested = transferBytes_, .error = windowsError(reply.error())};
        }
        const auto moved = wchBytesMoved(*reply, transferBytes_);
        if (!moved) {
            return {.bytes = {}, .requested = transferBytes_, .error = moved.error()};
        }
        return {.bytes = reply->subspan(kWchHeaderBytes, std::min(*moved, reply->size() - kWchHeaderBytes)),
                .requested = transferBytes_,
                .error = {}};
    }

    std::size_t transferBytes_;
    UsbConnection::ReadAgain onReceived_;
    std::vector<std::unique_ptr<WchTransfer>> waiting_;
};

class WchConnection final : public UsbConnection {
   public:
    explicit WchConnection(HANDLE device) : device_(device) {}
    WchConnection(const WchConnection&) = delete;
    WchConnection& operator=(const WchConnection&) = delete;
    ~WchConnection() override { CloseHandle(device_); }

    // WHY: The driver has one timeout for all transfers: make it long, exchange() ends each transfer in time.
    std::expected<void, std::string> setUp() {
        return exchange(wchTimeoutRequest(kDriverTimeoutMs), 0, kCancelLimitMs).transform([](const auto&) {});
    }

    std::expected<std::size_t, std::string> bulk(uint8_t endpoint, std::span<uint8_t> data,
                                                 unsigned timeoutMs) override {
        const bool in = (endpoint & 0x80) != 0;
        const auto reply = exchange(in ? wchReadRequest(endpoint, data.size()) : wchWriteRequest(endpoint, data),
                                    in ? data.size() : 0, timeoutMs);
        if (!reply) {
            return std::unexpected(reply.error());
        }
        const auto moved = wchBytesMoved(*reply, data.size());
        if (moved && in) {
            std::ranges::copy(std::span(*reply).subspan(kWchHeaderBytes,
                                                        std::min(*moved, reply->size() - kWchHeaderBytes)),
                              data.begin());
        }
        return moved;
    }

    std::expected<std::size_t, std::string> standardRequest(uint8_t, uint16_t, uint16_t, std::span<uint8_t>,
                                                            unsigned) override {
        return std::unexpected("not possible with WCH's driver");
    }

    bool hasStandardRequests() const override { return false; }

    std::expected<void, std::string> clearHalt(uint8_t endpoint) override {
        return exchange(wchResetRequest(endpoint), 0, kCancelLimitMs).transform([](const auto&) {});
    }

    std::unique_ptr<UsbStream> stream(uint8_t endpoint, std::size_t transfers, std::size_t transferBytes,
                                      ReadAgain onReceived) override {
        return std::make_unique<WchStream>(device_, endpoint, transfers, transferBytes, std::move(onReceived));
    }

   private:
    std::expected<std::vector<uint8_t>, std::string> exchange(std::vector<uint8_t> request, std::size_t replyBytes,
                                                              DWORD timeoutMs) {
        auto transfer = std::make_unique<WchTransfer>(device_);
        if (transfer->start(std::move(request), replyBytes) && !transfer->finished(timeoutMs)) {
            transfer->cancel();
            if (!transfer->finished(kCancelLimitMs)) {
                leaveToDriver(std::move(transfer));
                return std::unexpected("WCH's driver hangs: unplug analyzer and plug it in again");
            }
        }
        const auto reply = transfer->reply();
        if (!reply) {
            return std::unexpected(windowsError(reply.error()));
        }
        return std::vector<uint8_t>(reply->begin(), reply->end());
    }

    HANDLE device_;
};

std::expected<std::unique_ptr<UsbConnection>, std::string> openWithWchDriver(const std::wstring& instance) {
    const HANDLE device = CreateFileW(wchPath(instance).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                      OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (device == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return std::unexpected(error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED
                                   ? std::string("LA2 is in use")
                                   : std::format("LA2 cannot be opened: {}", windowsError(error)));
    }
    auto connection = std::make_unique<WchConnection>(device);
    if (const auto ready = connection->setUp(); !ready) {
        return std::unexpected(std::format("LA2 cannot be set up: {}", ready.error()));
    }
    return connection;
}

}

std::expected<std::unique_ptr<UsbConnection>, std::string> openOwnFirmware() {
    const auto devices = connectedDevices();
    std::vector<std::string> products;
    for (const auto& device : devices) {
        products.push_back(device.product);
    }
    const auto chosen = chooseOwnFirmware(products);
    if (!chosen) {
        return std::unexpected(chosen.error());
    }
    const auto& device = devices[*chosen];
    if (isWchDriver(device.service)) {
        return openWithWchDriver(device.instance);
    }
    if (_stricmp(device.service.c_str(), "WinUSB") != 0) {
        return std::unexpected("LA2 has neither the WinUSB driver nor WCH's driver");
    }
    return openOwnFirmwareWithLibusb();
}

}
