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
