# SPDX-License-Identifier: GPL-3.0-or-later
add_library(qkrellm_plugin_cpufreq MODULE cpufreq.c)
target_include_directories(qkrellm_plugin_cpufreq PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(qkrellm_plugin_cpufreq PRIVATE _POSIX_C_SOURCE=200809L) # pread
set_target_properties(qkrellm_plugin_cpufreq PROPERTIES
    AUTOMOC OFF  # pure C: keep Qt's autogen from injecting a C++ TU (and libstdc++)
    PREFIX ""
    OUTPUT_NAME "cpufreq"
    C_VISIBILITY_PRESET hidden)
qk_set_warnings(qkrellm_plugin_cpufreq)

install(TARGETS qkrellm_plugin_cpufreq
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/qkrellm/plugins
    COMPONENT plugins)
