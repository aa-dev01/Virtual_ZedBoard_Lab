if(BUILD_TESTING)
  add_executable(vzlab-user-rtl-probe tests/user_rtl/probe.cpp)
  vzlab_library(vzlab-user-rtl-probe)
  target_link_libraries(vzlab-user-rtl-probe PRIVATE vzlab_ipc)
  add_dependencies(vzlab-user-rtl-probe vzlabctl vzlab-plsim)

  add_test(NAME user_rtl.xdc-parser
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case xdc-parser)
  set_tests_properties(user_rtl.xdc-parser PROPERTIES TIMEOUT 15)

  add_test(NAME user_rtl.verilog-e2e
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case verilog-e2e --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(user_rtl.verilog-e2e PROPERTIES TIMEOUT 90)

  add_test(NAME user_rtl.vhdl08-e2e
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case vhdl08-e2e --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(user_rtl.vhdl08-e2e PROPERTIES TIMEOUT 90)

  add_test(NAME user_rtl.vhdl93c-e2e
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case vhdl93c-e2e --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(user_rtl.vhdl93c-e2e PROPERTIES TIMEOUT 90)

  add_test(NAME user_rtl.error-diagnostics
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case error-diagnostics)
  set_tests_properties(user_rtl.error-diagnostics PROPERTIES TIMEOUT 60)
endif()
