/*
 * SPDX-License-Identifier: MIT
 */
#include "stream_reader.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <vector>

namespace la2 {

namespace {

constexpr uint8_t kStreamIn = 0x82;
constexpr double kSilenceSeconds = 0.25;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Reader {
    const std::function<bool(std::span<const uint8_t>)>& onBytes;
    ReadResult result;
    double first = 0;
    double last = 0;
    size_t firstBytes = 0;
    size_t inFlight = 0;
    bool running = true;
};

void LIBUSB_CALL onTransfer(libusb_transfer* transfer) {
    auto& reader = *static_cast<Reader*>(transfer->user_data);
    const double time = now();
    if (reader.running && transfer->actual_length > 0) {
        const auto bytes = static_cast<size_t>(transfer->actual_length);
        if (reader.first == 0) {
            reader.first = time;
            reader.firstBytes = bytes;
        } else {
            reader.result.longestGapSeconds = std::max(reader.result.longestGapSeconds, time - reader.last);
        }
        reader.last = time;
        reader.result.bytes += bytes;
        if (!reader.onBytes({transfer->buffer, bytes})) {
            reader.running = false;
        }
    }
    if (reader.running && transfer->actual_length < transfer->length && transfer->status == LIBUSB_TRANSFER_COMPLETED) {
        reader.result.ended = true;
        reader.running = false;
    }
    if (reader.running && transfer->status != LIBUSB_TRANSFER_COMPLETED) {
        reader.result.error = std::format("transfer failed: {}", libusb_error_name(-static_cast<int>(transfer->status)));
        reader.running = false;
    }
    if (reader.running && libusb_submit_transfer(transfer) == 0) {
        return;
    }
    --reader.inFlight;
}

}

ReadResult readStream(FirmwareLink& link, const ReadPlan& plan, const std::function<bool()>& startDevice,
                      const std::function<bool(std::span<const uint8_t>)>& onBytes,
                      const std::function<void()>& whileStillReading) {
    Reader reader{.onBytes = onBytes, .result = {}};
    std::vector<std::vector<uint8_t>> buffers(plan.transfers, std::vector<uint8_t>(plan.transferBytes));
    std::vector<libusb_transfer*> transfers;
    for (auto& buffer : buffers) {
        auto* transfer = libusb_alloc_transfer(0);
        libusb_fill_bulk_transfer(transfer, link.handle(), kStreamIn, buffer.data(), static_cast<int>(buffer.size()),
                                  onTransfer, &reader, 0);
        transfers.push_back(transfer);
        if (libusb_submit_transfer(transfer) == 0) {
            ++reader.inFlight;
        }
    }
    const auto handleEvents = [&] {
        timeval timeout{0, 10'000};
        libusb_handle_events_timeout(link.context(), &timeout);
    };

    if (reader.inFlight != plan.transfers) {
        reader.result.error = std::format("only {} of {} transfers accepted", reader.inFlight, plan.transfers);
        reader.running = false;
    } else if (!startDevice()) {
        reader.result.error = "stream did not start";
        reader.running = false;
    }
    const double start = now();
    while (reader.running && now() - start < plan.seconds) {
        handleEvents();
        const double lastSign = std::max(start, reader.last);
        if (now() - lastSign > kSilenceSeconds) {
            reader.result.stoppedAfterSeconds = lastSign - start;
            reader.result.error = std::format("stream stopped after {:.4f} s", lastSign - start);
            break;
        }
    }
    whileStillReading();
    reader.running = false;
    for (auto* transfer : transfers) {
        libusb_cancel_transfer(transfer);
    }
    while (reader.inFlight > 0) {
        handleEvents();
    }
    for (auto* transfer : transfers) {
        libusb_free_transfer(transfer);
    }
    reader.result.seconds = reader.last - reader.first;
    reader.result.bytes -= reader.firstBytes;
    return reader.result;
}

}
