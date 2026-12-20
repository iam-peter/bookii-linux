cmake_minimum_required(VERSION 3.21)

project(Bookii VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.9 REQUIRED COMPONENTS Core DBus Gui Network Qml Quick QuickControls2 Svg)
qt_standard_project_setup(REQUIRES 6.8)

# An installed BOOKii (cmake --install, e.g. into ~/.local) finds the Qt it
# was built against
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)

# Lay QML modules out by URI so qmllint and qmlls find them (as igitt does)
set(QT_QML_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml)

# The controls' style, taken from igitt with only its light and dark themes
# (IgittStyle, see style/ and docs/THEMES.md there).
add_subdirectory(style)

# The pen, the server and Bluetooth: no window, so the tests and the command
# line use it as well
qt_add_library(bookii_core STATIC
    src/core/common.h src/core/common.cpp
    src/core/title.h src/core/title.cpp
    src/core/server.h src/core/server.cpp
    src/core/pen.h src/core/pen.cpp
    src/core/backup.h src/core/backup.cpp
    src/core/drive.h src/core/drive.cpp
    src/core/videolink.h src/core/videolink.cpp
    src/cli.h src/cli.cpp
)
target_include_directories(bookii_core PUBLIC src)
target_link_libraries(bookii_core PUBLIC Qt6::Core Qt6::DBus Qt6::Network)
target_compile_definitions(bookii_core PRIVATE PROJECT_VERSION_STRING="${PROJECT_VERSION}")
target_compile_options(bookii_core PRIVATE -Wall -Wextra)

qt_add_executable(bookii src/main.cpp)
target_compile_definitions(bookii PRIVATE PROJECT_VERSION_STRING="${PROJECT_VERSION}")
target_compile_options(bookii PRIVATE -Wall -Wextra)

file(GLOB icon_files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS icons/*.svg)
file(GLOB font_files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS fonts/Inter-*.ttf)

set_source_files_properties(qml/Theme.qml qml/Icons.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(bookii
    URI Bookii
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/PenPage.qml
        qml/CataloguePage.qml
        qml/AudioPage.qml
        qml/VideoPage.qml
        qml/RowList.qml
        qml/RowDelegate.qml
        qml/ColumnTitle.qml
        qml/TitleList.qml
        qml/TitleDetails.qml
        qml/StatusBar.qml
        qml/ConfirmDialog.qml
        qml/DialogButtons.qml
        qml/RestoreDialog.qml
        qml/SettingsDialog.qml
        qml/EmptyNote.qml
        qml/Hint.qml
        qml/Line.qml
        qml/Panel.qml
        qml/Toast.qml
        qml/Theme.qml
        qml/Icons.qml
        qml/Icon.qml
        qml/IconButton.qml
    SOURCES
        src/penmanager.h src/penmanager.cpp
        src/rowmodel.h src/rowmodel.cpp
        src/Fonts.h src/Fonts.cpp
    RESOURCES
        ${icon_files}
        ${font_files}
        logo/bookii.svg
)
target_include_directories(bookii PRIVATE src)
target_link_libraries(bookii PRIVATE
    bookii_core
    igitt_style
    igitt_styleplugin
    Qt6::Gui
    Qt6::Quick
    Qt6::QuickControls2
    # Not called directly: it brings the SVG image plugin the icons need
    Qt6::Svg
)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(tst_pen tests/tst_pen.cpp tests/fakeserver.h)
    target_link_libraries(tst_pen PRIVATE bookii_core Qt6::Test)
    add_test(NAME tst_pen COMMAND tst_pen)

    # The pen's Bluetooth, with a stand-in for BlueZ on a bus of its own
    qt_add_executable(tst_videolink tests/tst_videolink.cpp)
    target_link_libraries(tst_videolink PRIVATE bookii_core Qt6::Test)
    add_test(NAME tst_videolink COMMAND tst_videolink)

    qt_add_executable(tst_window tests/tst_window.cpp tests/fakeserver.h
        src/penmanager.h src/penmanager.cpp src/rowmodel.h src/rowmodel.cpp)
    target_link_libraries(tst_window PRIVATE bookii_core Qt6::Gui Qt6::Qml Qt6::Test)
    add_test(NAME tst_window COMMAND tst_window -platform offscreen)
endif()

include(GNUInstallDirs)
install(TARGETS bookii RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# Desktop environments find the icon by the desktop file's Icon= name
install(FILES logo/bookii.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES logo/bookii.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
# Running menus look at an icon folder again only when its time changes
install(CODE "file(TOUCH_NOCREATE \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/icons/hicolor\")")
