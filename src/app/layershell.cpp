// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/layershell.h"

#include "app/windowsetup.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWidget>

#include <algorithm>

#if QK_LAYER_SHELL
#include <QEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QWindow>

#include <string_view>

#include <LayerShellQt/window.h>
#include <wayland-client.h>
#endif

namespace qk::app {

QPoint clampMargin(QPoint margin, QSize size, QSize screen)
{
    return {std::max(0, std::min(margin.x(), screen.width() - size.width())),
            std::max(0, std::min(margin.y(), screen.height() - size.height()))};
}

std::optional<LayerPlace> placeLayer(std::optional<QPoint> saved, QSize size,
                                     const QList<QRect>& screens)
{
    if (screens.isEmpty()) {
        return std::nullopt;
    }
    if (saved) {
        if (const auto placed = placeOnScreens(*saved, size, screens)) {
            for (const QRect& screen : screens) {
                if (screen.contains(*placed)) {
                    return LayerPlace{.screen = screen, .margin = *placed - screen.topLeft()};
                }
            }
        }
    }
    const QRect& first = screens.front();
    return LayerPlace{
        .screen = first,
        .margin = clampMargin({first.width(), 0}, size, first.size()),
    };
}

bool wantsLayerShell(const core::WindowConfig& config)
{
    return !config.decorations && config.alwaysOnTop && config.skipTaskbar;
}

#if QK_LAYER_SHELL

namespace {

bool compositorHasLayerShell()
{
    wl_display* display = wl_display_connect(nullptr);
    if (display == nullptr) {
        return false;
    }
    bool found = false;
    static constexpr wl_registry_listener kListener{
        .global =
            [](void* data, wl_registry* /*registry*/, std::uint32_t /*name*/, const char* interface,
               std::uint32_t /*version*/) {
                if (std::string_view(interface) == "zwlr_layer_shell_v1") {
                    *static_cast<bool*>(data) = true;
                }
            },
        .global_remove = [](void* /*data*/, wl_registry* /*registry*/, std::uint32_t /*name*/) {},
    };
    wl_registry* registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &kListener, &found);
    wl_display_roundtrip(display);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return found;
}

/// Keeps a window on the top layer: its place, moving it, and screens that come and go.
class TopLayer final : public QObject
{
public:
    TopLayer(QWidget& window, QString statePath)
        : QObject(&window)
        , m_window(window)
        , m_statePath(std::move(statePath))
        , m_saved(loadWindowPosition(m_statePath, [](QPoint) { return true; }))
    {
        window.installEventFilter(this);
        // Not shown yet: until its layout runs the window has Qt's default size.
        window.adjustSize();
        place();
        attach();
        // Queued: Qt finishes with the screen first.
        for (const QList<QScreen*> all = QGuiApplication::screens(); const QScreen* screen : all) {
            watch(screen);
        }
        connect(qGuiApp, &QGuiApplication::screenAdded, this, &TopLayer::watch);
        connect(qGuiApp, &QGuiApplication::screenAdded, this, &TopLayer::screensChanged,
                Qt::QueuedConnection);
        connect(qGuiApp, &QGuiApplication::screenRemoved, this, &TopLayer::screensChanged,
                Qt::QueuedConnection);
    }
    ~TopLayer() override { cancelSync(); }
    TopLayer(const TopLayer&) = delete;
    TopLayer& operator=(const TopLayer&) = delete;
    TopLayer(TopLayer&&) = delete;
    TopLayer& operator=(TopLayer&&) = delete;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        switch (event->type()) {
        case QEvent::Show:
            attach(); // new window flags may have made a new native window
            break;
        case QEvent::Resize:
            moveTo(m_place.margin); // back inside the screen
            break;
        case QEvent::MouseButtonPress: {
            const auto* mouse = dynamic_cast<QMouseEvent*>(event);
            if (mouse != nullptr && mouse->button() == Qt::LeftButton) {
                m_grab = mouse->position().toPoint();
                return true; // a layer surface has no interactive move to ask for
            }
            break;
        }
        case QEvent::MouseMove:
            if (const auto* mouse = dynamic_cast<QMouseEvent*>(event); mouse != nullptr && m_grab) {
                drag(mouse->position().toPoint() - *m_grab);
                return true;
            }
            break;
        case QEvent::MouseButtonRelease:
            if (const auto* mouse = dynamic_cast<QMouseEvent*>(event);
                mouse != nullptr && m_grab && mouse->button() == Qt::LeftButton) {
                m_grab.reset();
                save();
                return true;
            }
            break;
        default:
            break;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void watch(const QScreen* screen) const
    {
        connect(screen, &QScreen::geometryChanged, this, &TopLayer::screensChanged,
                Qt::QueuedConnection);
    }

    void attach()
    {
        m_window.winId(); // creates the QWindow
        QWindow* handle = m_window.windowHandle();
        auto* layer = LayerShellQt::Window::get(handle);
        if (layer == m_layer) {
            return;
        }
        using Layer = LayerShellQt::Window;
        layer->setScope(QStringLiteral("qkrellm"));
        layer->setLayer(Layer::LayerTop);
        layer->setAnchors({Layer::AnchorTop, Layer::AnchorLeft});
        // -1: measured from the screen's edges, not from those of other panels; takes no space.
        layer->setExclusiveZone(-1);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityOnDemand); // Ctrl+Q, menu
        layer->setActivateOnShow(false);
        // The compositor closes the surface with its screen: that must not quit qkrellm.
        layer->setCloseOnDismissed(false);
        m_layer = layer;
        applyPlace();
    }

    void place()
    {
        QList<QRect> screens{QGuiApplication::primaryScreen()->geometry()};
        for (const QList<QScreen*> all = QGuiApplication::screens(); const QScreen* screen : all) {
            if (screen != QGuiApplication::primaryScreen()) {
                screens.append(screen->geometry());
            }
        }
        m_place = placeLayer(m_saved, m_window.size(), screens).value_or(LayerPlace{});
    }

    void applyPlace()
    {
        if (m_layer == nullptr) {
            return;
        }
        for (const QList<QScreen*> all = QGuiApplication::screens(); QScreen* screen : all) {
            if (screen->geometry() == m_place.screen) {
                m_window.windowHandle()->setScreen(screen); // read when the surface is made
            }
        }
        m_layer->setMargins({m_place.margin.x(), m_place.margin.y(), 0, 0});
    }

    void screensChanged()
    {
        if (QGuiApplication::primaryScreen() == nullptr) {
            return;
        }
        // A surface stays on the screen it was made for: map it again. Always, as the
        // compositor has closed it if that screen went away.
        const bool visible = m_window.isVisible();
        m_window.hide();
        place();
        applyPlace();
        m_window.setVisible(visible);
    }

    void moveTo(QPoint margin)
    {
        margin = clampMargin(margin, m_window.size(), m_place.screen.size());
        if (margin == m_place.margin || m_layer == nullptr) {
            return;
        }
        m_place.margin = margin;
        m_layer->setMargins({margin.x(), margin.y(), 0, 0});
        m_window.update(0, 0, 1, 1); // margins take effect with the next commit
    }

    /// The pointer is `offset` away from where it grabbed the window: move the window there.
    /// Positions are relative to where the compositor has the window, so the ones
    /// sent before it handled the last move are left out, or that move would count twice.
    void drag(QPoint offset)
    {
        if (m_sync != nullptr) {
            return;
        }
        const QPoint before = m_place.margin;
        moveTo(before + offset);
        const auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
        if (m_place.margin == before || wayland == nullptr) {
            return;
        }
        m_window.repaint(0, 0, 1, 1); // commits now, before the sync request
        static constexpr wl_callback_listener kDone{
            .done = [](void* data, wl_callback* /*callback*/,
                       std::uint32_t /*serial*/) { static_cast<TopLayer*>(data)->cancelSync(); },
        };
        m_sync = wl_display_sync(wayland->display());
        wl_callback_add_listener(m_sync, &kDone, this);
        wl_display_flush(wayland->display());
    }

    void cancelSync()
    {
        if (m_sync != nullptr) {
            wl_callback_destroy(m_sync);
            m_sync = nullptr;
        }
    }

    void save()
    {
        const QPoint position = m_place.position();
        if (m_saved != position && saveWindowPosition(m_statePath, position)) {
            m_saved = position;
        }
    }

    QWidget& m_window;
    QString m_statePath;
    std::optional<QPoint> m_saved;
    LayerPlace m_place;
    QPointer<LayerShellQt::Window> m_layer; // owned by the QWindow
    std::optional<QPoint> m_grab;           ///< where in the window the drag started
    wl_callback* m_sync = nullptr;          ///< the last move is not handled yet
};

} // namespace

bool layerShellAvailable(const QByteArray& requested)
{
    return (requested.isEmpty() || requested.startsWith("wayland")) && compositorHasLayerShell();
}

QObject* keepOnTopLayer(QWidget& window, const QString& statePath)
{
    return isWayland() ? new TopLayer(window, statePath) : nullptr;
}

#else

bool layerShellAvailable(const QByteArray& /*requested*/)
{
    return false;
}

QObject* keepOnTopLayer(QWidget& /*window*/, const QString& /*statePath*/)
{
    return nullptr;
}

#endif

} // namespace qk::app
