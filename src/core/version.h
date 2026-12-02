// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

namespace qk::core {

/// Application version as "MAJOR.MINOR.PATCH", or "MAJOR.MINOR.PATCH+git.<commit>" for a
/// development build (independent from the plugin ABI version).
[[nodiscard]] QString versionString();

/// `version`, with "+git.<commit>" (SemVer build metadata) appended when `commit` is not empty.
[[nodiscard]] QString versionWithCommit(const char* version, const char* commit);

} // namespace qk::core
