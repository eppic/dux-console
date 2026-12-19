cmake_minimum_required(VERSION 3.21)
project(starch-console LANGUAGES C CXX VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(DQR REQUIRED IMPORTED_TARGET dux-qt-runtime)

# Where the QML UI lives. Overridable at runtime with STARCH_CONSOLE_SHELL.
set(STARCH_CONSOLE_SHELL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/quickshell"
    CACHE PATH "Default QML shell directory")

add_executable(starch-console src/main.cpp)
target_compile_definitions(starch-console PRIVATE
    STARCH_CONSOLE_SHELL_DIR="${STARCH_CONSOLE_SHELL_DIR}")
target_link_libraries(starch-console PRIVATE PkgConfig::DQR)

install(TARGETS starch-console RUNTIME DESTINATION bin)
