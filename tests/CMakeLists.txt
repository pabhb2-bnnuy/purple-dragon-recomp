function(ember_add_test name)
  add_executable(test_${name} test_${name}.cpp)
  target_link_libraries(test_${name} PRIVATE ${ARGN} ember_warnings)
  add_test(NAME ${name} COMMAND test_${name})
endfunction()

ember_add_test(formats ember_formats)
ember_add_test(models ember_formats)
ember_add_test(timing ember_core)
