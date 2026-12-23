/*
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>

namespace la2 {

class PulseCheck {
   public:
    PulseCheck(unsigned channels, unsigned channel);

    void add(std::span<const uint8_t> bytes);

    uint64_t samples() const { return samples_; }
    const std::map<uint64_t, uint64_t>& lowPulses() const { return pulses_[0]; }
    const std::map<uint64_t, uint64_t>& highPulses() const { return pulses_[1]; }

    static std::string summary(const std::map<uint64_t, uint64_t>& pulses);

   private:
    template <typename Sample>
    void addSamples(std::span<const uint8_t> bytes);

    unsigned channels_;
    unsigned channel_;
    uint64_t samples_ = 0;
    uint64_t pulseStart_ = 0;
    bool level_ = false;
    bool sawEdge_ = false;
    std::map<uint64_t, uint64_t> pulses_[2];
};

}
