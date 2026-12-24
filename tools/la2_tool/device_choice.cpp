/*
 * SPDX-License-Identifier: MIT
 */
#include "device_choice.h"

#include <algorithm>
#include <format>

#include "own_firmware_protocol.h"

namespace la2 {

std::expected<std::size_t, std::string> chooseOwnFirmware(std::span<const std::string> products) {
    const auto matches = std::ranges::count(products, LA2_USB_PRODUCT);
    if (matches == 0) {
        return std::unexpected("no LA2 with own firmware found");
    }
    if (matches > 1) {
        return std::unexpected("several LA2 with own firmware found: connect only one");
    }
    return static_cast<std::size_t>(std::ranges::find(products, LA2_USB_PRODUCT) - products.begin());
}

std::string usbDeviceName(uint8_t bus, std::span<const uint8_t> ports) {
    std::string name = std::to_string(bus);
    char separator = '-';
    for (const uint8_t port : ports) {
        name += std::format("{}{}", separator, port);
        separator = '.';
    }
    return name;
}

}
