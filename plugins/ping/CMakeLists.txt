# SPDX-License-Identifier: GPL-3.0-or-later
# Pure helpers (packets, replies, row keys), also linked by tests/unit/tst_pingcore.
add_library(qkrellm_ping_core STATIC pingcore.c pingcore.h)
target_include_directories(qkrellm_ping_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(qkrellm_ping_core PRIVATE _POSIX_C_SOURCE=200809L)
set_target_properties(qkrellm_ping_core PROPERTIES
    AUTOMOC OFF
    POSITION_INDEPENDENT_CODE ON
    C_VISIBILITY_PRESET hidden)
qk_set_warnings(qkrellm_ping_core)

# ping.so: round-trip time to the configured hosts (QK_PLUGIN_SLOW).
add_library(qkrellm_plugin_ping MODULE ping.c)
target_include_directories(qkrellm_plugin_ping PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(qkrellm_plugin_ping PRIVATE _GNU_SOURCE) # getaddrinfo, SOCK_*
target_link_libraries(qkrellm_plugin_ping PRIVATE qkrellm_ping_core)
set_target_properties(qkrellm_plugin_ping PROPERTIES
    AUTOMOC OFF  # pure C: keep Qt's autogen from injecting a C++ TU (and libstdc++)
    PREFIX ""
    OUTPUT_NAME "ping"
    C_VISIBILITY_PRESET hidden)
qk_set_warnings(qkrellm_plugin_ping)

install(TARGETS qkrellm_plugin_ping
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/qkrellm/plugins
    COMPONENT plugins)
