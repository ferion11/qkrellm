# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 REQUIRED COMPONENTS Test)

add_subdirectory(unit)
add_subdirectory(abi)

if(QKRELLM_ENABLE_FUZZ)
    add_subdirectory(fuzz)
endif()

# --- Smoke test: the real binary starts, paints once and exits (offscreen platform). ---
# XDG_CONFIG_HOME/XDG_STATE_HOME point to an empty directory: the developer's own qkrellm.conf
# must not change what is tested, nor the tests overwrite their saved window position.
set(QK_EMPTY_XDG "${CMAKE_BINARY_DIR}/empty-xdg")
file(MAKE_DIRECTORY "${QK_EMPTY_XDG}")
add_test(NAME app.first_paint COMMAND qkrellm --exit-after-first-paint)
# Every panel disabled: the window still starts, paints and exits.
add_test(NAME app.first_paint_all_disabled
    COMMAND qkrellm --config "${PROJECT_SOURCE_DIR}/tests/fixtures/config/all-disabled.conf"
                    --exit-after-first-paint)
set_tests_properties(app.first_paint app.first_paint_all_disabled PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;XDG_CONFIG_HOME=${QK_EMPTY_XDG};XDG_STATE_HOME=${QK_EMPTY_XDG}/state"
    PASS_REGULAR_EXPRESSION "first-paint-ms=[0-9]+"
    TIMEOUT 20)

# --- Single instance: a second launch of the real binary exits; singleInstance=false allows
#     several; benchmarks (--exit-after-first-paint) always run. ---
add_test(NAME app.single_instance
    COMMAND "${PROJECT_SOURCE_DIR}/scripts/check-single-instance.sh" "$<TARGET_FILE:qkrellm>")
set_tests_properties(app.single_instance PROPERTIES TIMEOUT 60)

# --- Resource budget guard: only allowed Qt modules may be linked (ADR 0002). ---
add_test(NAME budget.qt_modules
    COMMAND "${PROJECT_SOURCE_DIR}/scripts/check-qt-modules.sh"
            "$<TARGET_FILE:qkrellm>" ${QKRELLM_ALLOWED_QT_MODULES})

# --- Packaging: the tag release checks (release.yml) refuse a wrong tag or missing notes. ---
add_test(NAME packaging.release_scripts
    COMMAND "${PROJECT_SOURCE_DIR}/scripts/check-release-scripts.sh")

# --- Packaging: the "plugins" install component holds the selected bundled plugins
#     (QKRELLM_PLUGIN_*; the AppImage ships it) and not the example. ---
if(QKRELLM_BUILD_PLUGINS)
    set(qk_installed_plugins "")
    foreach(plugin cpufreq moon ping)
        string(TOUPPER "${plugin}" option)
        if(QKRELLM_PLUGIN_${option})
            list(APPEND qk_installed_plugins "${plugin}")
        endif()
    endforeach()
    add_test(NAME packaging.plugins_install
        COMMAND "${PROJECT_SOURCE_DIR}/scripts/check-plugin-install.sh" "${CMAKE_BINARY_DIR}"
                "${CMAKE_INSTALL_LIBDIR}" ${qk_installed_plugins})
endif()
