# SPDX-License-Identifier: GPL-3.0-or-later
# qk_add_unit_test(<name> SOURCES ... [LIBS ...]) — one Qt Test executable per test file.
function(qk_add_unit_test name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})
    qt_add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE Qt6::Test ${ARG_LIBS})
    target_compile_definitions(${name} PRIVATE
        QK_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures")
    qk_set_warnings(${name})
    add_test(NAME unit.${name} COMMAND ${name})
    set_tests_properties(unit.${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

qk_add_unit_test(tst_version
    SOURCES tst_version.cpp
    LIBS qkrellm_core)
set(qk_expected_version "${PROJECT_VERSION}")
if(QKRELLM_BUILD_COMMIT)
    string(APPEND qk_expected_version "+git.${QKRELLM_BUILD_COMMIT}")
endif()
target_compile_definitions(tst_version PRIVATE QK_EXPECTED_VERSION="${qk_expected_version}")

qk_add_unit_test(tst_textatlas
    SOURCES tst_textatlas.cpp
    LIBS qkrellm_ui)
target_compile_definitions(tst_textatlas PRIVATE QK_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# ENABLE_EXPORTS lets the test's FcFontList() interpose libfontconfig's (ADR 0011 probe).
qk_add_unit_test(tst_bitmaptext
    SOURCES tst_bitmaptext.cpp
    LIBS qkrellm_ui ${CMAKE_DL_LIBS})
set_target_properties(tst_bitmaptext PROPERTIES ENABLE_EXPORTS ON)

qk_add_unit_test(tst_procstat
    SOURCES tst_procstat.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_diskstats
    SOURCES tst_diskstats.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_hwmon
    SOURCES tst_hwmon.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_loadavg
    SOURCES tst_loadavg.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_meminfo
    SOURCES tst_meminfo.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_mounts
    SOURCES tst_mounts.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_netdev
    SOURCES tst_netdev.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_wireless
    SOURCES tst_wireless.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_powersupply
    SOURCES tst_powersupply.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_procfile
    SOURCES tst_procfile.cpp
    LIBS qkrellm_sensors Qt6::Core)

qk_add_unit_test(tst_config
    SOURCES tst_config.cpp
    LIBS qkrellm_core)

qk_add_unit_test(tst_layout
    SOURCES tst_layout.cpp
    LIBS qkrellm_app)
set_target_properties(tst_layout PROPERTIES ENABLE_EXPORTS ON) # allocprobe.h

qk_add_unit_test(tst_window
    SOURCES tst_window.cpp
    LIBS qkrellm_app)

qk_add_unit_test(tst_singleinstance
    SOURCES tst_singleinstance.cpp
    LIBS qkrellm_app)

qk_add_unit_test(tst_session
    SOURCES tst_session.cpp
    LIBS qkrellm_app)
set_target_properties(tst_session PROPERTIES ENABLE_EXPORTS ON) # allocprobe.h

qk_add_unit_test(tst_devicecatalog
    SOURCES tst_devicecatalog.cpp
    LIBS qkrellm_core)

qk_add_unit_test(tst_preferences
    SOURCES tst_preferences.cpp
    LIBS qkrellm_ui)
target_compile_definitions(tst_preferences PRIVATE QK_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

qk_add_unit_test(tst_clockformat
    SOURCES tst_clockformat.cpp
    LIBS qkrellm_core)
set_target_properties(tst_clockformat PROPERTIES ENABLE_EXPORTS ON) # allocprobe.h

qk_add_unit_test(tst_theme
    SOURCES tst_theme.cpp
    LIBS qkrellm_ui)

qk_add_unit_test(tst_ringbuffer
    SOURCES tst_ringbuffer.cpp
    LIBS qkrellm_core)

# ENABLE_EXPORTS: allocprobe.h interposes malloc for the Qt libraries too.
qk_add_unit_test(tst_sampling
    SOURCES tst_sampling.cpp
    LIBS qkrellm_core)
set_target_properties(tst_sampling PROPERTIES ENABLE_EXPORTS ON)

qk_add_unit_test(tst_panels
    SOURCES tst_panels.cpp
    LIBS qkrellm_ui ${CMAKE_DL_LIBS})
set_target_properties(tst_panels PROPERTIES ENABLE_EXPORTS ON)

qk_add_unit_test(tst_utf8
    SOURCES tst_utf8.cpp
    LIBS qkrellm_pluginhost)

# QK_HAVE_PLUGINS: the example and test plugins are built (QKRELLM_BUILD_PLUGINS), else tests
# skip them; QK_HAVE_CPUFREQ: so is cpufreq (QKRELLM_PLUGIN_CPUFREQ).
foreach(test tst_layout tst_session)
    if(NOT QKRELLM_BUILD_PLUGINS)
        target_compile_definitions(${test} PRIVATE QK_HAVE_PLUGINS=0)
    endif()
endforeach()

# Plugin host against real plugins: the bundled ones (<build>/plugins) and misbehaving test
# plugins (tests/unit/plugins).
if(QKRELLM_BUILD_PLUGINS)
    add_subdirectory(plugins)
    if(QKRELLM_PLUGIN_MOON)
        qk_add_unit_test(tst_mooncore
            SOURCES tst_mooncore.cpp
            LIBS qkrellm_moon_core)
    endif()
    if(QKRELLM_PLUGIN_PING)
        qk_add_unit_test(tst_pingcore
            SOURCES tst_pingcore.cpp
            LIBS qkrellm_ping_core)
    endif()
endif()
if(QKRELLM_BUILD_PLUGINS)
    # The bundled plugins that are built (QKRELLM_PLUGIN_*): tests of the others are skipped
    # (QK_HAVE_CPUFREQ/MOON/PING = 0), the host's own tests always run.
    set(qk_bundled_plugins "")
    set(qk_have_bundled "")
    foreach(plugin cpufreq moon ping)
        string(TOUPPER "${plugin}" option)
        if(QKRELLM_PLUGIN_${option})
            list(APPEND qk_bundled_plugins qkrellm_plugin_${plugin})
            list(APPEND qk_have_bundled QK_HAVE_${option}=1)
        else()
            list(APPEND qk_have_bundled QK_HAVE_${option}=0)
        endif()
    endforeach()
    qk_add_unit_test(tst_pluginhost
        SOURCES tst_pluginhost.cpp
        LIBS qkrellm_pluginhost)
    set_target_properties(tst_pluginhost PROPERTIES ENABLE_EXPORTS ON) # allocprobe.h
    target_compile_definitions(tst_pluginhost PRIVATE ${qk_have_bundled})
    add_dependencies(tst_pluginhost qkrellm_example_hello ${qk_bundled_plugins} ${QK_TEST_PLUGINS})
    set_tests_properties(unit.tst_pluginhost PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QKRELLM_PLUGIN_PATH=${CMAKE_BINARY_DIR}/plugins:${CMAKE_BINARY_DIR}/tests/unit/plugins")
    foreach(test tst_layout tst_session)
        add_dependencies(${test} qkrellm_example_hello ${qk_bundled_plugins}
            qkrellm_testplugin_text_image)
        target_compile_definitions(${test} PRIVATE QK_HAVE_PLUGINS=1 ${qk_have_bundled})
        set_tests_properties(unit.${test} PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;QKRELLM_PLUGIN_PATH=${CMAKE_BINARY_DIR}/plugins:${CMAKE_BINARY_DIR}/tests/unit/plugins")
    endforeach()
endif()
