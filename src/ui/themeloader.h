// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ui/theme.h"

#include <QString>

#include <string>
#include <vector>

namespace qk::ui {

struct ThemeLoad
{
    Theme theme;
    std::vector<std::string> warnings;
};

/// Reads a theme.ini (docs/themes.md): [Colors] windowBackground chartBackground chartGrid
/// text dimText seriesPrimary seriesSecondary seriesMuted (#rrggbb or #aarrggbb); [Sizes]
/// panelWidth (40-400), chartHeight (4-200), panelPadding (0-10). Missing or invalid keys
/// keep `base`'s values (one warning per invalid one). No images: ADR 0016.
[[nodiscard]] ThemeLoad loadTheme(const QString& path, const Theme& base = Theme{});

/// "dark", "light", then the user's themes ($XDG_DATA_HOME/qkrellm/themes/<name>/theme.ini),
/// sorted, without duplicates.
[[nodiscard]] std::vector<std::string> themeNames();

/// The theme.ini of `name` (built-in resource or user directory; a user theme named like a
/// built-in one replaces it), or an empty string when there is none.
[[nodiscard]] QString themePath(const std::string& name);

/// themePath() + loadTheme(); an unknown name gives the default theme and a warning.
[[nodiscard]] ThemeLoad themeNamed(const std::string& name);

} // namespace qk::ui
