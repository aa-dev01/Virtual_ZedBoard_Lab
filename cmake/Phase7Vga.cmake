# Phase 7 M4a: Live Virtual VGA Monitor backend (companion SHM + VgaCapture).
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(vzlab-vga-tests tests/vga/test_vga_capture.cpp)
  vzlab_library(vzlab-vga-tests)
  target_link_libraries(vzlab-vga-tests PRIVATE vzlab_ipc vzlab_vga_capture Threads::Threads)
  vzlab_add_tests(PREFIX vga. FLAG --case TIMEOUT 15 COMMAND vzlab-vga-tests CASES
    layout seqlock decode-standard decode-oversample decode-rational decode-fast-presets decode-custom-raw
    decode-skew cpp-override signal-states black-frame zero-alloc bulk-parity throttle rgba-convert test-pattern)

  add_executable(vzlab-vga-probe tests/vga/vga_probe.cpp)
  vzlab_library(vzlab-vga-probe)
  target_link_libraries(vzlab-vga-probe PRIVATE vzlab_ipc)
  add_dependencies(vzlab-vga-probe vzlabctl vzlab-plsim)

  vzlab_add_py_cases(PREFIX vga. SCRIPT tests/vga/test_vga_e2e.py TIMEOUT 90 CASES e2e-verilog-fast160 e2e-verilog-custom-raw e2e-restart-retire)
  vzlab_add_py_cases(PREFIX vga. SCRIPT tests/vga/test_vga_e2e.py TIMEOUT 180 CASES e2e-verilog-640-div4)
  vzlab_add_py_cases(PREFIX vga. SCRIPT tests/vga/test_vga_e2e.py TIMEOUT 120 CASES e2e-verilog-640-div2)
  vzlab_add_py_cases(PREFIX vga. SCRIPT tests/vga/test_vga_e2e.py TIMEOUT 60 CASES e2e-no-vga-model)
  if(VZLAB_USER_RTL_GHDL)
    vzlab_add_py_cases(PREFIX vga. SCRIPT tests/vga/test_vga_e2e.py TIMEOUT 120 CASES e2e-vhdl-xdc-fast320)
  else()
    message(STATUS "Phase7Vga: ghdl not found; skipping vga.e2e-vhdl-xdc-fast320")
  endif()
  if(VZLAB_ARM)
    vzlab_add_py_cases(PREFIX vga. SCRIPT tests/vga/test_vga_e2e.py TIMEOUT 240 CASES e2e-arm-fast160)
  endif()
endif()
