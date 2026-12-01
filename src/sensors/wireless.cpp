// SPDX-License-Identifier: GPL-3.0-or-later
#include "sensors/wireless.h"

#include "sensors/textscan.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace qk::sensors {

namespace {

std::string_view trimSpaces(std::string_view s)
{
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = s.find_last_not_of(" \t");
    return s.substr(first, last - first + 1);
}

struct Quality
{
    int value = 0;
    bool updated = false;
};

/// "-70." / "40" / "-256": an int, optionally followed by the '.' update flag.
std::optional<Quality> parseQuality(std::string_view token)
{
    Quality q;
    if (token.ends_with('.')) {
        q.updated = true;
        token.remove_suffix(1);
    }
    const bool negative = token.starts_with('-');
    if (negative) {
        token.remove_prefix(1);
    }
    const auto magnitude = parseUnsigned(token);
    if (!magnitude || *magnitude > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    q.value = static_cast<int>(*magnitude) * (negative ? -1 : 1);
    return q;
}

bool parseInterfaceLine(std::string_view line, WirelessInterface& out)
{
    const auto colon = line.find(':');
    if (colon == std::string_view::npos) {
        return false;
    }
    const std::string_view name = trimSpaces(line.substr(0, colon));
    constexpr std::string_view kInvalid{" \t\n\v\f\r/\0", 8};
    if (name.empty() || name.size() > WirelessInterface::kMaxName ||
        name.find_first_of(kInvalid) != std::string_view::npos) {
        return false;
    }
    std::string_view rest = line.substr(colon + 1);
    if (nextToken(rest).empty()) { // status (hex), not used
        return false;
    }
    std::array<Quality, 3> values{};
    for (Quality& v : values) {
        const auto q = parseQuality(nextToken(rest));
        if (!q) {
            return false;
        }
        v = *q;
    }
    out = WirelessInterface{};
    std::ranges::copy(name, out.nameStorage.begin());
    out.quality = values[0].value;
    out.qualityUpdated = values[0].updated;
    out.level = values[1].value;
    out.levelUpdated = values[1].updated;
    out.noise = values[2].value;
    out.noiseUpdated = values[2].updated;
    return true;
}

} // namespace

std::optional<std::size_t> Wireless::find(std::string_view name) const
{
    for (std::size_t i = 0; i < count; ++i) {
        if (interfaces.at(i).name() == name) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<Wireless> parseWireless(std::string_view text)
{
    // Header: "Inter-| sta-|   Quality ..." and " face | tus | link level noise ...".
    if (!text.starts_with("Inter-|")) {
        return std::nullopt;
    }
    (void)nextLine(text);
    (void)nextLine(text);

    Wireless w;
    while (!text.empty()) {
        const std::string_view line = nextLine(text);
        WirelessInterface parsed;
        if (!parseInterfaceLine(line, parsed) || w.find(parsed.name())) {
            continue; // a bad or repeated line must not hide the others
        }
        if (w.count == Wireless::kMaxInterfaces) {
            w.truncated = true;
            continue;
        }
        w.interfaces.at(w.count++) = parsed;
    }
    return w;
}

} // namespace qk::sensors
