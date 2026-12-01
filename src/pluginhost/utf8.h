// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <span>
#include <string_view>

namespace qk::pluginhost {

/// Longest plugin text the host keeps (set_text), in UTF-16 units: one header field.
inline constexpr std::size_t kMaxTextUnits = 31;

/// UTF-8 -> UTF-16 into `out`, without allocating. Invalid input (bad or overlong sequences,
/// encoded surrogates, values above U+10FFFF, a sequence cut short) becomes U+FFFD; stops
/// before a code point that would not fit whole. Returns the units written.
std::size_t utf8ToUtf16(std::string_view utf8, std::span<char16_t> out) noexcept;

} // namespace qk::pluginhost
