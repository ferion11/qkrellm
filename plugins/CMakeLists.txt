# SPDX-License-Identifier: GPL-3.0-or-later
# Plugins are built ONLY against include/qkrellm (the public ABI) — never against src/.
# Every plugin lands in <build>/plugins, so QKRELLM_PLUGIN_PATH can point there (tests).
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins")
add_subdirectory(example-c)
if(QKRELLM_PLUGIN_CPUFREQ)
    add_subdirectory(cpufreq)
endif()
if(QKRELLM_PLUGIN_PING)
    add_subdirectory(ping)
endif()
if(QKRELLM_PLUGIN_MOON)
    add_subdirectory(moon)
endif()
