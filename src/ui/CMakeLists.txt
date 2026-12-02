# SPDX-License-Identifier: GPL-3.0-or-later
# qkrellm_ui: QWidgets + QPainter only (ADR 0003 — no QML/Quick).
add_library(qkrellm_ui STATIC
    aboutdialog.cpp
    aboutdialog.h
    bitmaptextrenderer.cpp
    bitmaptextrenderer.h
    chartwidget.cpp
    chartwidget.h
    mainwindow.cpp
    mainwindow.h
    panel.cpp
    panel.h
    preferencesdialog.cpp
    preferencesdialog.h
    systemfonttextrenderer.cpp
    systemfonttextrenderer.h
    textatlas.cpp
    textatlas.h
    textformat.cpp
    textformat.h
    textrenderer.h
    theme.h
    themeloader.cpp
    themeloader.h)
target_link_libraries(qkrellm_ui
    PUBLIC
        qkrellm_core
        Qt6::Gui
        Qt6::Widgets)
# The About dialog shows the plugin ABI version (QK_ABI_VERSION_*).
target_include_directories(qkrellm_ui PRIVATE "${PROJECT_SOURCE_DIR}/include")
qk_set_warnings(qkrellm_ui)

# Built-in themes (ADR 0016), available as :/qkrellm/themes/<name>.ini.
qt_add_resources(qkrellm_ui "qkrellm_themes"
    PREFIX "/qkrellm/themes"
    BASE themes
    FILES
        themes/dark.ini
        themes/light.ini)

# Bitmap glyph atlases (ADR 0011), available as :/qkrellm/fonts/<name>.{png,qkatlas}.
qt_add_resources(qkrellm_ui "qkrellm_fonts"
    PREFIX "/qkrellm/fonts"
    BASE fonts
    FILES
        fonts/default.png
        fonts/default.qkatlas
        fonts/default@2x.png
        fonts/default@2x.qkatlas)
