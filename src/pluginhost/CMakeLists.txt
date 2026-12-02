# SPDX-License-Identifier: GPL-3.0-or-later
# qkrellm_pluginhost: finds, loads and samples plugins through the public C ABI
# (include/qkrellm, ADR 0004). QtCore only; drawing stays in ui/app.
add_library(qkrellm_pluginhost STATIC
    abisizes.h
    plugincontext.h
    plugininstances.cpp
    plugininstances.h
    pluginloader.cpp
    pluginloader.h
    pluginmonitor.cpp
    pluginmonitor.h
    pluginoptions.cpp
    pluginoptions.h
    utf8.cpp
    utf8.h)
target_include_directories(qkrellm_pluginhost PUBLIC "${PROJECT_SOURCE_DIR}/include")
find_package(Threads REQUIRED)
target_link_libraries(qkrellm_pluginhost PUBLIC qkrellm_core Threads::Threads PRIVATE ${CMAKE_DL_LIBS})
# <libdir>/qkrellm/plugins relative to <bindir> (works for absolute install dirs too).
file(RELATIVE_PATH qk_bin_to_lib "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
target_compile_definitions(qkrellm_pluginhost PRIVATE QK_PLUGIN_LIBDIR="${qk_bin_to_lib}")
set_target_properties(qkrellm_pluginhost PROPERTIES AUTOMOC OFF) # no QObject
qk_set_warnings(qkrellm_pluginhost)
