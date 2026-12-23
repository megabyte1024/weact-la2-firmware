/*
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "firmware_link.h"

namespace la2 {

struct ReadPlan {
    double seconds = 1;
    size_t transferBytes = 1u << 20;
    size_t transfers = 14;
};

struct ReadResult {
    uint64_t bytes = 0;
    double seconds = 0;
    double longestGapSeconds = 0;
    double stoppedAfterSeconds = 0;
    bool ended = false;
    std::string error;
    double megabytesPerSecond() const { return seconds > 0 ? static_cast<double>(bytes) / seconds / 1e6 : 0; }
};

ReadResult readStream(FirmwareLink& link, const ReadPlan& plan, const std::function<bool()>& startDevice,
                      const std::function<bool(std::span<const uint8_t>)>& onBytes,
                      const std::function<void()>& whileStillReading = [] {});

}
