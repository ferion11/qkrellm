// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/x11windowstate.h"

#include <QGuiApplication>
#include <QWidget>

#include <cstdlib>
#include <cstring>
#include <string_view>

#include <dlfcn.h>

// The xcb headers give the types and the X protocol constants; the functions come from the
// libxcb already loaded by Qt's xcb plugin, so nothing is linked. Without the headers (or Qt
// built without xcb) this file builds to the no-op fallback.
#if defined(__has_include) && __has_include(<xcb/xcb.h>) && QT_CONFIG(xcb)
#define QK_X11_STATES 1 // NOLINT(cppcoreguidelines-macro-usage)
#include <xcb/xcb.h>
#else
#define QK_X11_STATES 0 // NOLINT(cppcoreguidelines-macro-usage)
#endif

namespace qk::app {

X11StateMessage netWmStateMessage(std::uint32_t window, std::uint32_t netWmState, bool add,
                                  std::uint32_t first, std::uint32_t second)
{
    constexpr std::uint8_t kClientMessage = 33; // X protocol event code
    X11StateMessage m;
    m.responseType = kClientMessage;
    m.format = 32;
    m.window = window;
    m.type = netWmState;
    m.data = {add ? 1U : 0U, first, second, 1U, 0U}; // 1/0: _NET_WM_STATE_ADD/REMOVE
    return m;
}

#if QK_X11_STATES

namespace {

/// libxcb entry points, from the copy already in the process.
struct Xcb
{
    decltype(&xcb_intern_atom) internAtom = nullptr;
    decltype(&xcb_intern_atom_reply) internAtomReply = nullptr;
    decltype(&xcb_get_geometry) getGeometry = nullptr;
    decltype(&xcb_get_geometry_reply) getGeometryReply = nullptr;
    decltype(&xcb_send_event) sendEvent = nullptr;
    decltype(&xcb_flush) flush = nullptr;

    [[nodiscard]] bool complete() const
    {
        return internAtom != nullptr && internAtomReply != nullptr && getGeometry != nullptr &&
               getGeometryReply != nullptr && sendEvent != nullptr && flush != nullptr;
    }
};

template<typename F>
void load(void* lib, const char* name, F& out)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): dlsym returns void*
    out = reinterpret_cast<F>(::dlsym(lib, name));
}

const Xcb& xcb()
{
    static const Xcb functions = [] {
        Xcb f;
        // RTLD_NOLOAD: only if Qt's xcb plugin already brought libxcb in.
        void* lib = ::dlopen("libxcb.so.1", RTLD_NOW | RTLD_NOLOAD);
        if (lib == nullptr) {
            return f;
        }
        load(lib, "xcb_intern_atom", f.internAtom);
        load(lib, "xcb_intern_atom_reply", f.internAtomReply);
        load(lib, "xcb_get_geometry", f.getGeometry);
        load(lib, "xcb_get_geometry_reply", f.getGeometryReply);
        load(lib, "xcb_send_event", f.sendEvent);
        load(lib, "xcb_flush", f.flush);
        return f;
    }();
    return functions;
}

xcb_atom_t atom(const Xcb& f, xcb_connection_t* c, std::string_view name)
{
    const auto cookie = f.internAtom(c, 0, static_cast<std::uint16_t>(name.size()), name.data());
    xcb_intern_atom_reply_t* reply = f.internAtomReply(c, cookie, nullptr);
    const xcb_atom_t result = reply != nullptr ? reply->atom : xcb_atom_t{XCB_ATOM_NONE};
    std::free(reply); // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    return result;
}

} // namespace

bool requestX11WindowStates(const QWidget& window, const core::WindowConfig& config)
{
    const auto* x11 = qApp->nativeInterface<QNativeInterface::QX11Application>();
    const Xcb& f = xcb();
    if (x11 == nullptr || x11->connection() == nullptr || !f.complete()) {
        return false;
    }
    xcb_connection_t* c = x11->connection();
    const auto win = static_cast<xcb_window_t>(window.winId());
    xcb_get_geometry_reply_t* geometry = f.getGeometryReply(c, f.getGeometry(c, win), nullptr);
    if (geometry == nullptr) {
        return false;
    }
    const xcb_window_t root = geometry->root;
    std::free(geometry); // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)

    const xcb_atom_t state = atom(f, c, "_NET_WM_STATE");
    const auto send = [&](bool add, xcb_atom_t first, xcb_atom_t second) {
        const X11StateMessage m = netWmStateMessage(win, state, add, first, second);
        std::array<char, sizeof(m)> bytes{};
        std::memcpy(bytes.data(), &m, sizeof(m));
        f.sendEvent(c, 0, root,
                    XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT,
                    bytes.data());
    };
    send(config.skipTaskbar, atom(f, c, "_NET_WM_STATE_SKIP_TASKBAR"), xcb_atom_t{XCB_ATOM_NONE});
    // _NET_WM_STATE_STAYS_ON_TOP: the older name some window managers still use (as GKrellM).
    send(config.alwaysOnTop, atom(f, c, "_NET_WM_STATE_ABOVE"),
         atom(f, c, "_NET_WM_STATE_STAYS_ON_TOP"));
    f.flush(c);
    return true;
}

#else

bool requestX11WindowStates(const QWidget& /*window*/, const core::WindowConfig& /*config*/)
{
    return false;
}

#endif

} // namespace qk::app
