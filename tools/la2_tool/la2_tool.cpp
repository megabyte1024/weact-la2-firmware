/*
 * SPDX-License-Identifier: MIT
 */
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "firmware_link.h"
#include "pulse_check.h"
#include "stream_reader.h"

namespace {

using namespace la2;

const std::map<std::string_view, ClockSetting> kClocks{
    {"400/100", {16, 0, 2, 100}}, {"400/200", {16, 0, 1, 200}}, {"450/112", {18, 0, 2, 112}},
    {"480/120", {19, 0, 2, 119}}, {"500/125", {20, 0, 2, 125}}, {"550/137", {21, 8, 1, 137}},
    {"600/150", {22, 8, 1, 150}}, {"500/125half", {20, 8, 1, 125}}, {"300/150", {11, 0, 1, 150}},
    {"650/162", {23, 8, 1, 162}}, {"212/106", {4, 0, 1, 106}},  {"225/112", {5, 0, 1, 112}},
    {"250/125", {7, 0, 1, 125}},  {"275/137", {9, 0, 1, 137}},  {"325/162", {13, 0, 1, 162}},
    {"325/81", {13, 0, 2, 81}},   {"350/87", {14, 0, 2, 87}},   {"375/94", {15, 0, 2, 94}},
    {"425/106", {17, 0, 2, 106}},
};

template <typename... Values>
void print(std::format_string<const Values&...> text, const Values&... values) {
    std::fputs(std::format(text, values...).c_str(), stdout);
    std::fflush(stdout);
}

int fail(std::string_view message) {
    std::fputs(std::format("{}\n", message).c_str(), stderr);
    return 1;
}

class NumberedBlocks {
   public:
    NumberedBlocks(size_t blockBytes, size_t ringBlocks) : words_(blockBytes / 4), ringBlocks_(ringBlocks) {}

    bool check(std::span<const uint8_t> bytes) {
        for (size_t offset = 0; offset + 4 <= bytes.size(); offset += 4) {
            uint32_t word;
            std::memcpy(&word, bytes.data() + offset, 4);
            const auto expected = word_ == 0 ? block_ : static_cast<uint32_t>((block_ % ringBlocks_) << 16 | word_);
            if (word != expected) {
                print("WRONG word {} of block {}: {:#010x}, expected {:#010x}\n", word_, block_, word, expected);
                return false;
            }
            if (++word_ == words_) {
                word_ = 0;
                ++block_;
            }
        }
        return true;
    }

   private:
    size_t words_;
    size_t ringBlocks_;
    size_t word_ = 0;
    uint32_t block_ = 0;
};

int measureStream(FirmwareLink& link, double seconds, std::string_view clock, uint8_t source, uint8_t packets) {
    const auto setting = kClocks.find(clock);
    if (setting == kClocks.end()) {
        return fail("unknown clock");
    }
    if (const auto cleared = link.stopAndFlush(); !cleared) {
        return fail(cleared.error());
    }
    if (const auto set = link.setClock(setting->second); !set) {
        return fail(set.error());
    }
    const std::array<uint8_t, 2> arguments{source, packets};
    const size_t blockBytes = size_t{packets} * 1024;
    NumberedBlocks blocks(blockBytes, 0x78000 / blockBytes);
    const auto result = readStream(
        link, {.seconds = seconds}, [&] { return link.run(kCommandStartStream, arguments).has_value(); },
        [&](std::span<const uint8_t> bytes) { return source != 2 || blocks.check(bytes); });
    const auto counters = link.run(kCommandCounters);
    print("clock {:>8} source {} packets {:2}: {:8.3f} MB/s for {:.2f} s, longest gap {:.2f} ms {}", clock, source,
               packets, result.megabytesPerSecond(), result.seconds, result.longestGapSeconds * 1e3, result.error);
    if (counters) {
        print("| queued {} sent {} idle {} longest poll {} ticks, recoveries {}\n", counters->at(0), counters->at(1),
                     counters->at(2), counters->at(3), counters->at(4));
    } else {
        print("| {}\n", counters.error());
    }
    const auto stopped = link.stopAndFlush();
    return stopped && result.error.empty() ? 0 : 1;
}

int hammerStandardRequests(FirmwareLink& link, double seconds) {
    struct Request {
        const char* name;
        uint8_t code;
        uint16_t value;
        uint16_t index;
        uint16_t length;
    };
    if (!link.connection().hasStandardRequests()) {
        return fail("requests needs the WinUSB driver: it is not possible with WCH's driver");
    }
    constexpr uint8_t getStatus = 0;
    constexpr uint8_t getDescriptor = 6;
    constexpr uint8_t getConfiguration = 8;
    constexpr uint16_t english = 0x0409;
    constexpr unsigned timeoutMs = 1000;
    constexpr std::array requests{
        Request{"device descriptor", getDescriptor, 0x0100, 0, 18}, Request{"configuration head", getDescriptor, 0x0200, 0, 9},
        Request{"product name", getDescriptor, 0x0302, english, 34}, Request{"long string read", getDescriptor, 0x0302, english, 255},
        Request{"status", getStatus, 0, 0, 2},                      Request{"configuration", getConfiguration, 0, 0, 1},
    };
    std::array<std::vector<uint8_t>, requests.size()> firstAnswers;
    std::array<uint64_t, requests.size()> failures{};
    uint64_t rounds = 0;
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::duration<double>(seconds)) {
        for (size_t i = 0; i < requests.size(); ++i) {
            const auto& request = requests[i];
            std::vector<uint8_t> answer(request.length);
            const size_t received =
                link.connection().standardRequest(request.code, request.value, request.index, answer, timeoutMs).value_or(0);
            answer.resize(received);
            if (received > 0 && firstAnswers[i].empty()) {
                firstAnswers[i] = answer;
            }
            failures[i] += received == 0 || answer != firstAnswers[i] ? 1 : 0;
        }
        ++rounds;
    }
    uint64_t failed = 0;
    for (size_t i = 0; i < requests.size(); ++i) {
        failed += failures[i];
        print("{:20} {} of {} failed\n", requests[i].name, failures[i], rounds);
    }
    return failed == 0 ? 0 : 1;
}

int sample(FirmwareLink& link, double seconds, std::string_view clock, std::array<uint8_t, 3> widthSourceDivider,
           const std::string& file, size_t mostFileBytes) {
    const auto setting = kClocks.find(clock);
    if (setting == kClocks.end()) {
        return fail("unknown clock");
    }
    if (const auto cleared = link.stopAndFlush(); !cleared) {
        return fail(cleared.error());
    }
    if (const auto set = link.setClock(setting->second); !set) {
        return fail(set.error());
    }
    std::vector<uint8_t> kept;
    kept.reserve(mostFileBytes);
    const auto [width, source, divider] = widthSourceDivider;
    PulseCheck firstChannel(width, 0);
    const std::array<uint8_t, 5> arguments{3, 16, width, source, divider};
    std::expected<std::vector<uint32_t>, std::string> counters;
    const auto result = readStream(
        link, {.seconds = seconds}, [&] { return link.run(kCommandStartStream, arguments).has_value(); },
        [&](std::span<const uint8_t> bytes) {
            const auto kept_now = bytes.first(std::min(bytes.size(), mostFileBytes - kept.size()));
            firstChannel.add(bytes);
            kept.insert(kept.end(), kept_now.begin(), kept_now.end());
            return true;
        },
        [&] { counters = link.run(kCommandCounters); });
    print("clock {} width {} source {} divider {}: {:.3f} MB/s for {:.2f} s, longest gap {:.2f} ms {}\n", clock, width, source,
          divider, result.megabytesPerSecond(), result.seconds, result.longestGapSeconds * 1e3,
          result.ended ? "ENDED: ring full" : result.error);
    if (counters) {
        print("  queued {} sent {} idle {} longest poll {} ticks, recoveries {}, sampled {}, most waiting {}, overflowed {}, "
              "short {}, early {}\n",
              counters->at(0), counters->at(1), counters->at(2), counters->at(3), counters->at(4), counters->at(5),
              counters->at(6), counters->at(7), counters->at(8), counters->at(9));
    } else {
        print("  {}\n", counters.error());
    }
    print("  D0 {} samples, low pulses{}\n  high pulses{}\n", firstChannel.samples(),
          PulseCheck::summary(firstChannel.lowPulses()), PulseCheck::summary(firstChannel.highPulses()));
    if (!file.empty()) {
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(kept.data()),
                                                    static_cast<std::streamsize>(kept.size()));
    }
    const auto stopped = link.stopAndFlush();
    return stopped && result.error.empty() ? 0 : 1;
}

}

int main(int argumentCount, char** arguments) {
    const std::vector<std::string> words(arguments + 1, arguments + argumentCount);
    auto opened = FirmwareLink::open();
    if (!opened) {
        return fail(opened.error());
    }
    auto& link = **opened;
    if (words.size() == 1 && words[0] == "info") {
        const auto info = link.run(kCommandInfo);
        if (!info) {
            return fail(info.error());
        }
        print("version {} ring {} bytes, link recoveries {}\n", info->at(0), info->at(1), info->at(2));
        return 0;
    }
    if (words.size() == 2 && words[0] == "restart") {
        link.restart(static_cast<uint8_t>(std::stoi(words[1])));
        return 0;
    }
    if (words.size() == 2 && words[0] == "brightness") {
        const std::array percent{static_cast<uint8_t>(std::clamp(std::stoi(words[1]), 0, 255))};
        const auto set = link.run(kCommandSetLedBrightness, percent);
        return set ? 0 : fail(set.error());
    }
    if (words.size() == 2 && words[0] == "read") {
        const auto value = link.readWord(static_cast<uint32_t>(std::stoul(words[1], nullptr, 0)));
        return value ? (print("{:#010x}\n", *value), 0) : fail(value.error());
    }
    if (words.size() == 3 && words[0] == "write") {
        const auto written = link.writeWord(static_cast<uint32_t>(std::stoul(words[1], nullptr, 0)),
                                            static_cast<uint32_t>(std::stoul(words[2], nullptr, 0)));
        return written ? 0 : fail(written.error());
    }
    if (words.size() == 2 && words[0] == "requests") {
        return hammerStandardRequests(link, std::stod(words[1]));
    }
    if (words.size() == 5 && words[0] == "stream") {
        return measureStream(link, std::stod(words[1]), words[2], static_cast<uint8_t>(std::stoi(words[3])),
                             static_cast<uint8_t>(std::stoi(words[4])));
    }
    if (words.size() >= 6 && words[0] == "sample") {
        const auto byte = [&](size_t index) { return static_cast<uint8_t>(std::stoi(words[index])); };
        const std::string file = words.size() > 7 ? words[6] : "";
        const size_t bytes = words.size() > 7 ? std::stoul(words[7]) : 0;
        return sample(link, std::stod(words[1]), words[2], {byte(3), byte(4), byte(5)}, file, bytes);
    }
    return fail("usage: la2_tool info | restart TARGET | brightness PERCENT | read ADDRESS | write ADDRESS VALUE | "
                "requests SECONDS | stream SECONDS CLOCK SOURCE PACKETS | "
                "sample SECONDS CLOCK WIDTH CLOCK_SOURCE DIVIDER [FILE BYTES]");
}
