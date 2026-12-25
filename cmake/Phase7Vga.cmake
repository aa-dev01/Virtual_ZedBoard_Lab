# Phase 7 M4a: Live Virtual VGA Monitor backend (companion SHM + VgaCapture).
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(vzlab-vga-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/vga/test_vga_capture.cpp")
  vzlab_library(vzlab-vga-tests)
  target_link_libraries(vzlab-vga-tests PRIVATE vzlab_ipc vzlab_vga_capture Threads::Threads)
  foreach(case
      layout
      seqlock
      decode-standard
      decode-oversample
      decode-rational
      decode-fast-presets
      decode-custom-raw
      decode-skew
      cpp-override
      signal-states
      black-frame
      zero-alloc
      bulk-parity
      throttle
      rgba-convert
      test-pattern)
    add_test(NAME vga.${case} COMMAND vzlab-vga-tests --case ${case})
    set_tests_properties(vga.${case} PROPERTIES TIMEOUT 15)
  endforeach()

  add_executable(vzlab-vga-probe "${CMAKE_CURRENT_LIST_DIR}/../tests/vga/vga_probe.cpp")
  vzlab_library(vzlab-vga-probe)
  target_link_libraries(vzlab-vga-probe PRIVATE vzlab_ipc)
  add_dependencies(vzlab-vga-probe vzlabctl vzlab-plsim)

  set(_vzlab_vga_e2e "${CMAKE_CURRENT_LIST_DIR}/../tests/vga/test_vga_e2e.py")
  foreach(spec
      "e2e-verilog-fast160|90"
      "e2e-verilog-640-div4|180"
      "e2e-verilog-640-div2|120"
      "e2e-verilog-custom-raw|90"
      "e2e-no-vga-model|60"
      "e2e-restart-retire|90")
    string(REPLACE "|" ";" _parts "${spec}")
    list(GET _parts 0 _case)
    list(GET _parts 1 _timeout)
    add_test(NAME vga.${_case}
      COMMAND "${Python3_EXECUTABLE}" "${_vzlab_vga_e2e}" --case ${_case} --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(vga.${_case} PROPERTIES TIMEOUT ${_timeout})
  endforeach()

  # VZLAB_USER_RTL_GHDL is resolved by cmake/UserRtl.cmake (pinned toolchain first, then PATH).
  if(VZLAB_USER_RTL_GHDL)
    add_test(NAME vga.e2e-vhdl-xdc-fast320
      COMMAND "${Python3_EXECUTABLE}" "${_vzlab_vga_e2e}" --case e2e-vhdl-xdc-fast320 --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(vga.e2e-vhdl-xdc-fast320 PROPERTIES TIMEOUT 120)
  else()
    message(STATUS "Phase7Vga: ghdl not found; skipping vga.e2e-vhdl-xdc-fast320")
  endif()

  if(VZLAB_ARM)
    add_test(NAME vga.e2e-arm-fast160
      COMMAND "${Python3_EXECUTABLE}" "${_vzlab_vga_e2e}" --case e2e-arm-fast160 --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(vga.e2e-arm-fast160 PROPERTIES TIMEOUT 240)
  endif()
  unset(_vzlab_vga_e2e)
endif()
