cmake_minimum_required(VERSION 3.21)
project(dux-console LANGUAGES C CXX VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core DBus Gui Network Qml Quick Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(DQR REQUIRED IMPORTED_TARGET dux-qt-runtime>=0.4.90)

# Where the QML UI lives. Overridable at runtime with DUX_CONSOLE_SHELL.
set(DUX_CONSOLE_SHELL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/quickshell"
    CACHE PATH "Default QML shell directory")

# libghostty-vt is a system dependency (Arch: `libghostty-vt`).
pkg_check_modules(GHOSTTY_VT REQUIRED IMPORTED_TARGET libghostty-vt>=1.1.0)

# The desktop's bell sound.
pkg_check_modules(CANBERRA REQUIRED IMPORTED_TARGET libcanberra)

# To ask the compositor whether it can blur.
pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client)

add_library(dux-console-core STATIC
    src/bell.cpp
    src/bell.hpp
    src/boxdrawing.cpp
    src/boxdrawing.hpp
    src/cellpainter.cpp
    src/cellpainter.hpp
    src/clipboardcache.cpp
    src/clipboardcache.hpp
    src/closeguard.cpp
    src/closeguard.hpp
    src/commandline.cpp
    src/commandline.hpp
    src/compositor.cpp
    src/compositor.hpp
    src/consolesettings.cpp
    src/consolesettings.hpp
    src/contrast.cpp
    src/contrast.hpp
    src/images.cpp
    src/images.hpp
    src/jsonedit.cpp
    src/jsonedit.hpp
    src/launchoptions.cpp
    src/launchoptions.hpp
    src/links.cpp
    src/localfile.cpp
    src/links.hpp
    src/minimap.cpp
    src/minimap.hpp
    src/notifier.cpp
    src/notifier.hpp
    src/places.cpp
    src/places.hpp
    src/programs.cpp
    src/programs.hpp
    src/programstatus.cpp
    src/programstatus.hpp
    src/pty.cpp
    src/pty.hpp
    src/remotecontrol.cpp
    src/remotecontrol.hpp
    src/systemtheme.cpp
    src/systemtheme.hpp
    src/terminalitem.cpp
    src/terminalitem.hpp
)
target_include_directories(dux-console-core PUBLIC src)
target_compile_definitions(dux-console-core PRIVATE DUX_CONSOLE_VERSION="${PROJECT_VERSION}")
target_link_libraries(dux-console-core PUBLIC Qt6::Core Qt6::DBus Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick PkgConfig::GHOSTTY_VT PkgConfig::CANBERRA PkgConfig::WAYLAND)

add_executable(dconsole src/main.cpp)
target_compile_definitions(dconsole PRIVATE
    DUX_CONSOLE_SHELL_DIR="${DUX_CONSOLE_SHELL_DIR}")
target_link_libraries(dconsole PRIVATE dux-console-core PkgConfig::DQR)

include(GNUInstallDirs)
# The command is a script that reports a failed start; the program itself is next to it in lib.
install(TARGETS dconsole RUNTIME DESTINATION ${CMAKE_INSTALL_LIBDIR}/dux-console)
set(DUX_CONSOLE_PROGRAM ${CMAKE_INSTALL_FULL_LIBDIR}/dux-console/dconsole)
configure_file(src/dconsole.sh.in launcher/dconsole @ONLY)
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/launcher/dconsole DESTINATION ${CMAKE_INSTALL_BINDIR})
# The QML UI sits at <prefix>/share/dux-console/quickshell, where the binary looks for it.
# quickshell/DCommon is a symlink into the submodule, so the real directory is installed instead.
install(DIRECTORY quickshell/ DESTINATION ${CMAKE_INSTALL_DATADIR}/dux-console/quickshell
    PATTERN "DCommon" EXCLUDE)
# Scripts for bash and zsh, one of them a dotfile.
install(DIRECTORY shell-integration DESTINATION ${CMAKE_INSTALL_DATADIR}/dux-console)
install(DIRECTORY dux-qml-common/DCommon/ DESTINATION ${CMAKE_INSTALL_DATADIR}/dux-console/quickshell/DCommon)
install(FILES data/io.github.eppic.dux-console.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/icons/hicolor/scalable/apps/io.github.eppic.dux-console.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
# Icon themes (Dux Icons) recolor this one-color version to the desktop colors.
install(FILES data/icons/hicolor/symbolic/apps/io.github.eppic.dux-console-symbolic.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/symbolic/apps)

enable_testing()
add_subdirectory(tests)
