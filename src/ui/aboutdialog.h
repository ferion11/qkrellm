// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDialog>

class QIcon;

namespace qk::ui {

/// "About qkrellm": name, icon and version (with the commit on development builds), the Qt
/// runtime and plugin ABI versions, the licence and the project page. Labels named "version"
/// and "details" (tests). Built only when opened: nothing of it costs at start.
class AboutDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit AboutDialog(const QIcon& icon, QWidget* parent = nullptr);
};

} // namespace qk::ui
