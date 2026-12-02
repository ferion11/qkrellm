# SPDX-License-Identifier: GPL-3.0-or-later
# Misbehaving plugins for tst_pluginhost, built from one source (see testplugin.c).
set(variants bad-version no-entry null-sample create-fails no-rows errors newer-minor reserved
    bad-rows null-instance rows-then-fail null-id flags thread options old-major larger small
    advisory-flags tiny)
find_package(Threads REQUIRED)
set(index 1)
foreach(variant IN LISTS variants)
    set(target qkrellm_testplugin_${variant})
    add_library(${target} MODULE testplugin.c)
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(${target} PRIVATE VARIANT=${index})
    target_link_libraries(${target} PRIVATE Threads::Threads)
    qk_set_warnings(${target})
    set_target_properties(${target} PROPERTIES
        AUTOMOC OFF
        PREFIX ""
        OUTPUT_NAME "${variant}"
        C_VISIBILITY_PRESET hidden
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests/unit/plugins")
    list(APPEND QK_TEST_PLUGINS ${target})
    math(EXPR index "${index} + 1")
endforeach()
set(QK_TEST_PLUGINS ${QK_TEST_PLUGINS} PARENT_SCOPE)

# Text and picture rows (text-image.so).
add_library(qkrellm_testplugin_text_image MODULE textimageplugin.c)
target_include_directories(qkrellm_testplugin_text_image PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(qkrellm_testplugin_text_image PRIVATE Threads::Threads)
qk_set_warnings(qkrellm_testplugin_text_image)
set_target_properties(qkrellm_testplugin_text_image PROPERTIES
    AUTOMOC OFF
    PREFIX ""
    OUTPUT_NAME "text-image"
    C_VISIBILITY_PRESET hidden
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests/unit/plugins")
list(APPEND QK_TEST_PLUGINS qkrellm_testplugin_text_image)

# A QK_PLUGIN_SLOW plugin (slow.so): sample() on the host's worker thread.
add_library(qkrellm_testplugin_slow MODULE slowplugin.c)
target_include_directories(qkrellm_testplugin_slow PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(qkrellm_testplugin_slow PRIVATE _POSIX_C_SOURCE=200809L)
target_link_libraries(qkrellm_testplugin_slow PRIVATE Threads::Threads)
qk_set_warnings(qkrellm_testplugin_slow)
set_target_properties(qkrellm_testplugin_slow PROPERTIES
    AUTOMOC OFF
    PREFIX ""
    OUTPUT_NAME "slow"
    C_VISIBILITY_PRESET hidden
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests/unit/plugins")
list(APPEND QK_TEST_PLUGINS qkrellm_testplugin_slow)

# The same plugin as slow2.so: two slow instances side by side (PluginInstances).
add_library(qkrellm_testplugin_slow2 MODULE slowplugin.c)
target_include_directories(qkrellm_testplugin_slow2 PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(qkrellm_testplugin_slow2 PRIVATE _POSIX_C_SOURCE=200809L)
target_link_libraries(qkrellm_testplugin_slow2 PRIVATE Threads::Threads)
qk_set_warnings(qkrellm_testplugin_slow2)
set_target_properties(qkrellm_testplugin_slow2 PROPERTIES
    AUTOMOC OFF
    PREFIX ""
    OUTPUT_NAME "slow2"
    C_VISIBILITY_PRESET hidden
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests/unit/plugins")
list(APPEND QK_TEST_PLUGINS qkrellm_testplugin_slow2)
set(QK_TEST_PLUGINS ${QK_TEST_PLUGINS} PARENT_SCOPE)
