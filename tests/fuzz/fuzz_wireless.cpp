// SPDX-License-Identifier: GPL-3.0-or-later
#include "sensors/wireless.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): fuzzer bytes as text
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    if (const auto w = qk::sensors::parseWireless(text)) {
        if (w->count > qk::sensors::Wireless::kMaxInterfaces) {
            std::abort();
        }
        for (std::size_t i = 0; i < w->count; ++i) {
            const auto name = w->interfaces.at(i).name();
            if (name.empty() || name.size() > qk::sensors::WirelessInterface::kMaxName ||
                w->find(name) != i) {
                std::abort();
            }
        }
    }
    return 0;
}
