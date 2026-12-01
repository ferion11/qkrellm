# SPDX-License-Identifier: GPL-3.0-or-later
# qkrellm_pluginhost: finds, loads and samples plugins through the public C ABI
# (include/qkrellm, ADR 0004). QtCore only; drawing stays in ui/app.
add_library(qkrellm_pluginhost STATIC
    pluginloader.cpp
    pluginloader.h
    pluginmonitor.cpp
    pluginmonitor.h)
target_include_directories(qkrellm_pluginhost PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(qkrellm_pluginhost PUBLIC qkrellm_core PRIVATE ${CMAKE_DL_LIBS})
# <prefix>/<libdir>/qkrellm/plugins, relative to the executable's directory (bin/).
target_compile_definitions(qkrellm_pluginhost PRIVATE
    QK_PLUGIN_LIBDIR="${CMAKE_INSTALL_LIBDIR}")
set_target_properties(qkrellm_pluginhost PROPERTIES AUTOMOC OFF) # no QObject
qk_set_warnings(qkrellm_pluginhost)
