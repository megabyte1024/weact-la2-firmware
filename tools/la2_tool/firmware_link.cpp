/*
 * SPDX-License-Identifier: MIT
 */
#include "firmware_link.h"

#include <array>
#include <cstring>
#include <format>

namespace la2 {

namespace {

constexpr uint8_t kCommandOut = 0x01;
constexpr uint8_t kCommandIn = 0x81;
constexpr uint8_t kStreamIn = 0x82;
constexpr unsigned kTimeoutMs = 1000;

void append(std::vector<uint8_t>& bytes, uint32_t word) {
    for (int shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<uint8_t>(word >> shift));
    }
}

}

std::expected<std::unique_ptr<FirmwareLink>, std::string> FirmwareLink::open() {
    return openOwnFirmware().transform(
        [](std::unique_ptr<UsbConnection> connection) { return std::make_unique<FirmwareLink>(std::move(connection)); });
}

std::expected<std::vector<uint32_t>, std::string> FirmwareLink::run(Command command, std::span<const uint8_t> arguments) {
    std::vector<uint8_t> packet{static_cast<uint8_t>(command), ++tag_, 0, 0};
    packet.insert(packet.end(), arguments.begin(), arguments.end());
    if (const auto sent = connection_->bulk(kCommandOut, packet, kTimeoutMs); !sent) {
        return std::unexpected(std::format("command {:#04x} not sent: {}", packet[0], sent.error()));
    }
    std::array<uint8_t, 1024> reply;
    std::size_t received = 0;
    do {
        const auto answer = connection_->bulk(kCommandIn, reply, kTimeoutMs);
        if (!answer) {
            return std::unexpected(std::format("command {:#04x} not answered: {}", packet[0], answer.error()));
        }
        received = *answer;
    } while (received < 4 || reply[0] != packet[0] || reply[1] != tag_);
    if (reply[2] != 0) {
        return std::unexpected(std::format("command {:#04x} refused: result {}", packet[0], reply[2]));
    }
    std::vector<uint32_t> words((received - 4) / 4);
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
    if (const auto cleared = connection_->clearHalt(kStreamIn); !cleared) {
        return std::unexpected(std::format("stream not cleared: {}", cleared.error()));
    }
    return {};
}

void FirmwareLink::restart(uint8_t target) {
    std::array<uint8_t, 2> packet{kCommandRestart, target};
    (void)connection_->bulk(kCommandOut, packet, kTimeoutMs);
}

}
