# SPDX-License-Identifier: GPL-3.0-or-later
# Pure helpers (phase, text, drawing), also linked by tests/unit/tst_mooncore.
add_library(qkrellm_moon_core STATIC mooncore.c mooncore.h)
target_include_directories(qkrellm_moon_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(qkrellm_moon_core PUBLIC m)
set_target_properties(qkrellm_moon_core PROPERTIES
    AUTOMOC OFF
    POSITION_INDEPENDENT_CODE ON
    C_VISIBILITY_PRESET hidden)
qk_set_warnings(qkrellm_moon_core)
