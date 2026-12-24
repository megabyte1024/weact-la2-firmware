/*
 * SPDX-License-Identifier: MIT
 */
#include "stream_reader.h"

#include <algorithm>
#include <chrono>
#include <format>

namespace la2 {

namespace {

constexpr uint8_t kStreamIn = 0x82;
constexpr double kSilenceSeconds = 0.25;
constexpr unsigned kEventsMs = 10;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Reader {
    const std::function<bool(std::span<const uint8_t>)>& onBytes;
    ReadResult result;
    double first = 0;
    double last = 0;
    size_t firstBytes = 0;
    bool running = true;
};

bool take(Reader& reader, const Received& received) {
    const double time = now();
    if (reader.running && !received.bytes.empty()) {
        if (reader.first == 0) {
            reader.first = time;
            reader.firstBytes = received.bytes.size();
        } else {
            reader.result.longestGapSeconds = std::max(reader.result.longestGapSeconds, time - reader.last);
        }
        reader.last = time;
        reader.result.bytes += received.bytes.size();
        if (!reader.onBytes(received.bytes)) {
            reader.running = false;
        }
    }
    if (reader.running && received.error.empty() && received.bytes.size() < received.requested) {
        reader.result.ended = true;
        reader.running = false;
    }
    if (reader.running && !received.error.empty()) {
        reader.result.error = std::format("transfer failed: {}", received.error);
        reader.running = false;
    }
    return reader.running;
}

}

ReadResult readStream(FirmwareLink& link, const ReadPlan& plan, const std::function<bool()>& startDevice,
                      const std::function<bool(std::span<const uint8_t>)>& onBytes,
                      const std::function<void()>& whileStillReading) {
    Reader reader{.onBytes = onBytes, .result = {}};
    auto stream = link.connection().stream(kStreamIn, plan.transfers, plan.transferBytes,
                                                 [&](const Received& received) { return take(reader, received); });
    if (stream->inFlight() != plan.transfers) {
        reader.result.error = std::format("only {} of {} transfers accepted", stream->inFlight(), plan.transfers);
        reader.running = false;
    } else if (!startDevice()) {
        reader.result.error = "stream did not start";
        reader.running = false;
    }
    const double start = now();
    while (reader.running && now() - start < plan.seconds) {
        stream->handleEvents(kEventsMs);
        const double lastSign = std::max(start, reader.last);
        if (now() - lastSign > kSilenceSeconds) {
            reader.result.stoppedAfterSeconds = lastSign - start;
            reader.result.error = std::format("stream stopped after {:.4f} s", lastSign - start);
            break;
        }
    }
    whileStillReading();
    reader.running = false;
    stream.reset();
    reader.result.seconds = reader.last - reader.first;
    reader.result.bytes -= reader.firstBytes;
    return reader.result;
}

}
