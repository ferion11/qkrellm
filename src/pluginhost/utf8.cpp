// SPDX-License-Identifier: GPL-3.0-or-later
#include "pluginhost/utf8.h"

#include <cstdint>

namespace qk::pluginhost {

namespace {

constexpr char32_t kReplacement = 0xFFFD;

/// Decodes one code point at `s[i]`, advancing `i` past it (or past one bad byte).
char32_t decode(std::string_view s, std::size_t& i) noexcept
{
    const auto lead = static_cast<std::uint8_t>(s[i++]);
    if (lead < 0x80U) {
        return lead;
    }
    int extra = 0;
    char32_t cp = 0;
    char32_t minimum = 0;
    if ((lead & 0xE0U) == 0xC0U) {
        extra = 1;
        cp = lead & 0x1FU;
        minimum = 0x80;
    } else if ((lead & 0xF0U) == 0xE0U) {
        extra = 2;
        cp = lead & 0x0FU;
        minimum = 0x800;
    } else if ((lead & 0xF8U) == 0xF0U) {
        extra = 3;
        cp = lead & 0x07U;
        minimum = 0x10000;
    } else {
        return kReplacement; // continuation byte or 0xF8..0xFF without a lead
    }
    for (int k = 0; k < extra; ++k) {
        if (i >= s.size() || (static_cast<std::uint8_t>(s[i]) & 0xC0U) != 0x80U) {
            return kReplacement; // cut short: the next byte starts over
        }
        cp = (cp << 6U) | (static_cast<std::uint8_t>(s[i++]) & 0x3FU);
    }
    if (cp < minimum || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        return kReplacement;
    }
    return cp;
}

} // namespace

std::size_t utf8ToUtf16(std::string_view utf8, std::span<char16_t> out) noexcept
{
    std::size_t n = 0;
    std::size_t i = 0;
    while (i < utf8.size()) {
        const char32_t cp = decode(utf8, i);
        if (cp >= 0x10000) {
            if (n + 2 > out.size()) {
                break;
            }
            const char32_t v = cp - 0x10000;
            out[n++] = static_cast<char16_t>(0xD800 + (v >> 10U));
            out[n++] = static_cast<char16_t>(0xDC00 + (v & 0x3FFU));
        } else {
            if (n + 1 > out.size()) {
                break;
            }
            out[n++] = static_cast<char16_t>(cp);
        }
    }
    return n;
}

} // namespace qk::pluginhost
