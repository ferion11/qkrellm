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

# moon.so and its pictures (<plugins>/moon/moon-NN.png, read through plugin_dir()).
add_library(qkrellm_plugin_moon MODULE moon.c)
target_include_directories(qkrellm_plugin_moon PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(qkrellm_plugin_moon PRIVATE _POSIX_C_SOURCE=200809L)
target_link_libraries(qkrellm_plugin_moon PRIVATE qkrellm_moon_core)
set_target_properties(qkrellm_plugin_moon PROPERTIES
    AUTOMOC OFF  # pure C: keep Qt's autogen from injecting a C++ TU (and libstdc++)
    PREFIX ""
    OUTPUT_NAME "moon"
    C_VISIBILITY_PRESET hidden)
qk_set_warnings(qkrellm_plugin_moon)
file(GLOB qk_moon_frames CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/frames/moon-*.png")
add_custom_command(TARGET qkrellm_plugin_moon POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/moon"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${qk_moon_frames}
            "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/moon"
    VERBATIM)

install(TARGETS qkrellm_plugin_moon
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/qkrellm/plugins
    COMPONENT plugins)
install(FILES ${qk_moon_frames}
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/qkrellm/plugins/moon
    COMPONENT plugins)
