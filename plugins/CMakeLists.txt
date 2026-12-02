# SPDX-License-Identifier: GPL-3.0-or-later
# Plugins are built ONLY against include/qkrellm (the public ABI) — never against src/.
# Every plugin lands in <build>/plugins, so QKRELLM_PLUGIN_PATH can point there (tests).
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins")
add_subdirectory(example-c)
add_subdirectory(cpufreq)
add_subdirectory(ping)
add_subdirectory(moon)
