// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"

#include <array>
#include <cstdint>

class QWidget;

namespace qk::app {

/// An X11 ClientMessage event as sent on the wire (32 bytes): the layout of
/// xcb_client_message_event_t with 32-bit data.
struct X11StateMessage
{
    std::uint8_t responseType = 0;
    std::uint8_t format = 0;
    std::uint16_t sequence = 0;
    std::uint32_t window = 0;
    std::uint32_t type = 0;
    std::array<std::uint32_t, 5> data{};
};

/// The EWMH request to add or remove up to two _NET_WM_STATE atoms (`second` may be 0) on a
/// mapped `window`, as an application (source indication 1). Pure: for tests.
[[nodiscard]] X11StateMessage netWmStateMessage(std::uint32_t window, std::uint32_t netWmState,
                                                bool add, std::uint32_t first,
                                                std::uint32_t second);

/// Asks the X11 window manager to keep `window` out of the taskbar and/or above the others
/// (_NET_WM_STATE_SKIP_TASKBAR, _NET_WM_STATE_ABOVE + _NET_WM_STATE_STAYS_ON_TOP), adding or
/// removing each per `config`, the way GKrellM does: window managers such as Fluxbox honour
/// these requests on a mapped window but not the initial property Qt writes. Call after the
/// window is mapped (and again after it is re-shown: withdrawing it drops the states).
/// Uses the libxcb that Qt's xcb platform plugin already loaded (dlopen RTLD_NOLOAD): no link
/// dependency. Returns false, doing nothing, off X11 or when libxcb is not available.
bool requestX11WindowStates(const QWidget& window, const core::WindowConfig& config);

} // namespace qk::app
