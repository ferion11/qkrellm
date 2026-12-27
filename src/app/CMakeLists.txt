# SPDX-License-Identifier: GPL-3.0-or-later
# qkrellm_app: wiring shared by the executable and its tests (layout builder, probes).
add_library(qkrellm_app STATIC
    layout.cpp
    layout.h
    layershell.cpp
    layershell.h
    session.cpp
    session.h
    singleinstance.cpp
    singleinstance.h
    startupprobe.cpp
    startupprobe.h
    windowsetup.cpp
    windowsetup.h
    x11windowstate.cpp
    x11windowstate.h)
target_link_libraries(qkrellm_app PUBLIC qkrellm_ui qkrellm_pluginhost)
target_compile_definitions(qkrellm_app PRIVATE QK_LAYER_SHELL=$<BOOL:${QKRELLM_WAYLAND}>)
if(QKRELLM_WAYLAND)
    target_link_libraries(qkrellm_app PRIVATE LayerShellQt::Interface PkgConfig::WAYLAND_CLIENT)
endif()
# App icon for the window and the tray, pre-rendered from packaging/*.svg (no QtSvg).
qt_add_resources(qkrellm_app "qkrellm_icons"
    PREFIX "/qkrellm/icons"
    BASE resources
    FILES
        resources/qkrellm-64.png)
qk_set_warnings(qkrellm_app)

qt_add_executable(qkrellm main.cpp)
target_link_libraries(qkrellm PRIVATE qkrellm_app)
qk_set_warnings(qkrellm)

install(TARGETS qkrellm RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
