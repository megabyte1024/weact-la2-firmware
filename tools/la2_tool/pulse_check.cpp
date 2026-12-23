/*
 * SPDX-License-Identifier: MIT
 */
#include "pulse_check.h"

#include <cstring>
#include <format>

namespace la2 {

namespace {

constexpr size_t kChunkBytes = 64;

}

PulseCheck::PulseCheck(unsigned channels, unsigned channel) : channels_(channels), channel_(channel) {}

template <typename Sample>
void PulseCheck::addSamples(std::span<const uint8_t> bytes) {
    const auto bit = static_cast<Sample>(1u << channel_);
    uint64_t mask = 0;
    for (size_t i = 0; i < 8 / sizeof(Sample); ++i) {
        mask |= uint64_t{bit} << (8 * sizeof(Sample) * i);
    }
    size_t offset = 0;
    while (offset + sizeof(Sample) <= bytes.size()) {
        const uint64_t steady = level_ ? mask : 0;
        while (offset + kChunkBytes <= bytes.size()) {
            uint64_t words[kChunkBytes / 8];
            std::memcpy(words, bytes.data() + offset, kChunkBytes);
            uint64_t different = 0;
            for (const uint64_t word : words) {
                different |= (word & mask) ^ steady;
            }
            if (different != 0) {
                break;
            }
            offset += kChunkBytes;
        }
        const size_t end = std::min(bytes.size(), offset + kChunkBytes);
        for (; offset + sizeof(Sample) <= end; offset += sizeof(Sample)) {
            Sample sample;
            std::memcpy(&sample, bytes.data() + offset, sizeof sample);
            const bool level = (sample & bit) != 0;
            if (level != level_) {
                const uint64_t position = samples_ + offset / sizeof(Sample);
                if (sawEdge_) {
                    ++pulses_[level_ ? 1 : 0][position - pulseStart_];
                }
                sawEdge_ = position != 0;
                pulseStart_ = position;
                level_ = level;
            }
        }
    }
    samples_ += bytes.size() / sizeof(Sample);
}

void PulseCheck::add(std::span<const uint8_t> bytes) {
    if (channels_ == 16) {
        addSamples<uint16_t>(bytes);
    } else {
        addSamples<uint8_t>(bytes);
    }
}

std::string PulseCheck::summary(const std::map<uint64_t, uint64_t>& pulses) {
    std::string text;
    size_t shown = 0;
    for (const auto& [length, count] : pulses) {
        if (++shown > 14) {
            return text + std::format(" ... longest {}", pulses.rbegin()->first);
        }
        text += std::format(" {}x{}", length, count);
    }
    return text;
}

}
