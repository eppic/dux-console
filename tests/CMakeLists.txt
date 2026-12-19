function(console_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE starch-console-core Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

console_test(tst_consolesettings)
console_test(tst_terminalitem)
