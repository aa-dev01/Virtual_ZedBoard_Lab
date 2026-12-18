if(BUILD_TESTING)
  add_executable(vzlab-user-rtl-probe tests/user_rtl/probe.cpp)
  vzlab_library(vzlab-user-rtl-probe)
  target_link_libraries(vzlab-user-rtl-probe PRIVATE vzlab_ipc)
  add_dependencies(vzlab-user-rtl-probe vzlabctl vzlab-plsim)

  # GHDL-backed user-RTL tests (mixed-e2e, vhdl08-e2e, vhdl93c-e2e) require either the
  # pinned GHDL toolchain under .deps/install/ghdl/bin/ghdl or `ghdl` on PATH.
  set(_vzlab_pinned_ghdl "${CMAKE_SOURCE_DIR}/.deps/install/ghdl/bin/ghdl")
  unset(VZLAB_USER_RTL_GHDL CACHE)
  if(EXISTS "${_vzlab_pinned_ghdl}" AND NOT IS_DIRECTORY "${_vzlab_pinned_ghdl}")
    find_program(VZLAB_USER_RTL_GHDL
      NAMES ghdl
      PATHS "${CMAKE_SOURCE_DIR}/.deps/install/ghdl/bin"
      NO_DEFAULT_PATH
    )
  endif()
  if(NOT VZLAB_USER_RTL_GHDL)
    unset(VZLAB_USER_RTL_GHDL CACHE)
    find_program(VZLAB_USER_RTL_GHDL NAMES ghdl)
  endif()

  add_test(NAME user_rtl.xdc-parser
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case xdc-parser)
  set_tests_properties(user_rtl.xdc-parser PROPERTIES TIMEOUT 15)

  add_test(NAME user_rtl.verilog-e2e
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case verilog-e2e --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(user_rtl.verilog-e2e PROPERTIES TIMEOUT 90)

  if(VZLAB_USER_RTL_GHDL)
    add_test(NAME user_rtl.vivado
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case vivado --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_rtl.vivado PROPERTIES TIMEOUT 150 PROCESSORS 2)

    add_test(NAME user_rtl.mixed-e2e
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case mixed-e2e --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_rtl.mixed-e2e PROPERTIES TIMEOUT 90)

    add_test(NAME user_rtl.vhdl08-e2e
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case vhdl08-e2e --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_rtl.vhdl08-e2e PROPERTIES TIMEOUT 90)

    add_test(NAME user_rtl.vhdl93c-e2e
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case vhdl93c-e2e --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_rtl.vhdl93c-e2e PROPERTIES TIMEOUT 90)

    add_test(NAME user_rtl.vhdl-unused-lib
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case vhdl-unused-lib --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_rtl.vhdl-unused-lib PROPERTIES TIMEOUT 90)
  else()
    message(STATUS "UserRtl: ghdl not found; skipping user_rtl.mixed-e2e, user_rtl.vhdl08-e2e, user_rtl.vhdl93c-e2e, and user_rtl.vhdl-unused-lib")
  endif()

  add_test(NAME user_rtl.fast-path-perf
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case fast-path-perf --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(user_rtl.fast-path-perf PROPERTIES TIMEOUT 120)

  add_test(NAME user_rtl.error-diagnostics
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case error-diagnostics --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(user_rtl.error-diagnostics PROPERTIES TIMEOUT 60)

  if(TARGET vzlab_pmod_ssd)
    add_test(NAME user_rtl.pmod-ssd-e2e
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case pmod-ssd-e2e --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_rtl.pmod-ssd-e2e PROPERTIES
      TIMEOUT 90
      ENVIRONMENT "VZLAB_PMOD_PLUGIN_DIR=$<TARGET_FILE_DIR:vzlab_pmod_ssd>")

    add_test(NAME user_rtl.fast-path-vga-pmod-parity
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_rtl/test_user_rtl.py" --case fast-path-vga-pmod-parity --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_rtl.fast-path-vga-pmod-parity PROPERTIES
      TIMEOUT 120
      ENVIRONMENT "VZLAB_PMOD_PLUGIN_DIR=$<TARGET_FILE_DIR:vzlab_pmod_ssd>")
  endif()
endif()
