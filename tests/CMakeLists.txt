function(console_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE dux-console-core Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

console_test(tst_consolesettings)
console_test(tst_terminalitem)
console_test(tst_launchoptions)
console_test(tst_remotecontrol)
console_test(tst_links)
console_test(tst_minimap)
console_test(tst_commandline)
console_test(tst_contrast)
console_test(tst_places)
console_test(tst_programs)
console_test(tst_systemtheme)
console_test(tst_notifier)
console_test(tst_programstatus)

console_test(tst_shellintegration)
target_compile_definitions(tst_shellintegration PRIVATE
    DUX_CONSOLE_TEST_INTEGRATION="${CMAKE_SOURCE_DIR}/shell-integration")

# Runs the real app.
console_test(tst_update)
add_dependencies(tst_update dconsole)
target_compile_definitions(tst_update PRIVATE
    DUX_CONSOLE_TEST_BINARY="$<TARGET_FILE:dconsole>"
    DUX_CONSOLE_TEST_SHELL="${CMAKE_SOURCE_DIR}/quickshell")

# The start script, with a program from the test in place of the app.
set(DUX_CONSOLE_PROGRAM ${CMAKE_CURRENT_BINARY_DIR}/launcher/program)
configure_file(${CMAKE_SOURCE_DIR}/src/dconsole.sh.in launcher/dconsole @ONLY
    FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
console_test(tst_launcher)
target_compile_definitions(tst_launcher PRIVATE
    DUX_CONSOLE_TEST_LAUNCHER="${CMAKE_CURRENT_BINARY_DIR}/launcher/dconsole")
