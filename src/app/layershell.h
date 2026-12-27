// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"

#include <QByteArray>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>

#include <optional>

class QObject;
class QWidget;

namespace qk::app {

/// Where a layer surface goes: a screen (by its geometry) and the distance of the window's top
/// left corner from that screen's.
struct LayerPlace
{
    QRect screen;
    QPoint margin;

    /// The same coordinates as the position saved on X11.
    [[nodiscard]] QPoint position() const { return screen.topLeft() + margin; }
    bool operator==(const LayerPlace&) const = default;
};

/// `margin` moved the least so that a window of `size` lies inside a screen of `screen` size
/// (its top left corner, when it is larger).
[[nodiscard]] QPoint clampMargin(QPoint margin, QSize size, QSize screen);

/// The place of a window of `size` saved at `saved`: on the screen it overlaps most, or, with
/// nothing saved or on a screen that is gone, at the top right corner of the first of
/// `screens` (the primary one). std::nullopt without screens.
[[nodiscard]] std::optional<LayerPlace> placeLayer(std::optional<QPoint> saved, QSize size,
                                                   const QList<QRect>& screens);

/// The window options describe a desktop panel: no decorations, above the others and not in the
/// taskbar. That is what a layer surface is; any other combination needs a normal window.
[[nodiscard]] bool wantsLayerShell(const core::WindowConfig& config);

/// Built with QKRELLM_WAYLAND, QT_QPA_PLATFORM (`requested`) lets Qt use Wayland, and the
/// compositor offers wlr-layer-shell (asked over a connection of its own, so that it can be
/// known before QApplication exists).
[[nodiscard]] bool layerShellAvailable(const QByteArray& requested);

/// Makes `window` (not shown yet) a surface of the top layer: above the windows, below
/// fullscreen ones, on every workspace. It is placed at the position saved in `statePath`,
/// moved by dragging it with the left button, and saved when dropped (ADR 0019). Owned by
/// `window`; nullptr when built without QKRELLM_WAYLAND or not on Wayland.
QObject* keepOnTopLayer(QWidget& window, const QString& statePath);

} // namespace qk::app
