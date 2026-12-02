// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <qkrellm/plugin.h>

#include <cstddef>
#include <cstdint>

namespace qk::pluginhost {

/// Sizes of the ABI 1.0 structs: what any 1.x plugin provides at least (later minors only
/// append, so a plugin's struct_size may be bigger; the host reads the 1.0 part and what it
/// checks with QK_HAS_FIELD). Offset of the last 1.0 field + its size, so these stay right
/// when fields are appended to the header.
inline constexpr std::size_t kDescriptorSizeV1 =
    offsetof(qk_plugin_descriptor, reserved1) + sizeof(std::uint32_t);
inline constexpr std::size_t kRowDescSizeV1 =
    offsetof(qk_row_desc, image_height) + sizeof(std::uint32_t);
inline constexpr std::size_t kOptionSizeV1 = offsetof(qk_option, reserved1) + sizeof(void*);

// At 1.0 the header's structs are exactly the 1.0 ones; when a later minor appends a field,
// turn these into ">=" and leave the 1.0 sizes above as they are.
static_assert(kDescriptorSizeV1 == sizeof(qk_plugin_descriptor));
static_assert(kRowDescSizeV1 == sizeof(qk_row_desc));
static_assert(kOptionSizeV1 == sizeof(qk_option));

} // namespace qk::pluginhost
