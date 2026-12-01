# SPDX-License-Identifier: GPL-3.0-or-later
# Misbehaving plugins for tst_pluginhost, built from one source (see testplugin.c).
set(variants bad-version no-entry null-sample create-fails no-rows errors)
set(index 1)
foreach(variant IN LISTS variants)
    set(target qkrellm_testplugin_${variant})
    add_library(${target} MODULE testplugin.c)
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(${target} PRIVATE VARIANT=${index})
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
