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
console_test(tst_commandline)
console_test(tst_systemtheme)

# Runs the real app.
console_test(tst_update)
add_dependencies(tst_update dconsole)
target_compile_definitions(tst_update PRIVATE
    DUX_CONSOLE_TEST_BINARY="$<TARGET_FILE:dconsole>"
    DUX_CONSOLE_TEST_SHELL="${CMAKE_SOURCE_DIR}/quickshell")
