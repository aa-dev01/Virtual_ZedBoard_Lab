if(NOT VZLAB_ARM)
  message(FATAL_ERROR "The Linux profile requires VZLAB_ARM; PL-only stays independent")
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/bootstrap_linux.py" --verify-only COMMAND_ERROR_IS_FATAL ANY)
file(GLOB linux_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/guest/linux/*" "${CMAKE_SOURCE_DIR}/boards/zedboard/phase2b/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${linux_sources}
  "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" "${CMAKE_SOURCE_DIR}/linux-dependencies.lock.json" "${CMAKE_SOURCE_DIR}/.deps/phase2b/receipt.json")
set(linux_out "${CMAKE_BINARY_DIR}/linux_generated")
add_custom_command(OUTPUT "${linux_out}/receipt.json"
  BYPRODUCTS "${linux_out}/boot.elf" "${linux_out}/init" "${linux_out}/initramfs.cpio.gz"
    "${linux_out}/guest.dtb" "${linux_out}/guest-bad-irq.dtb" "${linux_out}/guest-bad-mmio.dtb" "${linux_out}/hardware.dtb"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" image linux --output "${linux_out}"
  DEPENDS ${linux_sources} tools/_gen_common.py designs/arm/registers.json "${CMAKE_SOURCE_DIR}/.deps/phase2b/receipt.json" VERBATIM)
add_custom_target(vzlab-linux-images ALL DEPENDS "${linux_out}/receipt.json")
add_dependencies(vzlabctl vzlab-linux-images)
target_compile_definitions(vzlabctl PRIVATE VZLAB_LINUX_ENABLED=1
  VZLAB_LINUX_BOOT="${linux_out}/boot.elf" VZLAB_LINUX_HARDWARE="${linux_out}/hardware.dtb"
  VZLAB_LINUX_IMAGE="${CMAKE_SOURCE_DIR}/.deps/phase2b/install/Image"
  VZLAB_LINUX_GUEST_DTB="${linux_out}/guest.dtb" VZLAB_LINUX_INITRAMFS="${linux_out}/initramfs.cpio.gz")

vzlab_gen_provenance(DOMAIN linux TIMEOUT 90
  TARGETS vzlabctl vzlab-plsim DEPS vzlab-linux-images vzlab-arm-provenance
  SETTINGS "build_type=${CMAKE_BUILD_TYPE}" "ubsan=${VZLAB_UBSAN}" "bench=${VZLAB_BENCH}")

if(BUILD_TESTING)
  add_executable(vzlab-arm-console-tests tests/control/arm_console.cpp src/control/arm_pair.cpp)
  vzlab_library(vzlab-arm-console-tests)
  target_link_libraries(vzlab-arm-console-tests PRIVATE vzlab_ipc)
  add_dependencies(vzlab-arm-console-tests vzlab-linux-images)
  vzlab_add_tests(PREFIX linux.console- TIMEOUT 15 COMMAND vzlab-arm-console-tests
    CASES burst split-markers sticky generation-reset resume-confirmation EXTRA_ARGS "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}")
  vzlab_add_py_cases(PREFIX linux.gdb- SCRIPT tests/linux/debugger_checks.py TIMEOUT 210 CASES unavailable premature-exit)
  vzlab_add_py_cases(PREFIX linux. SCRIPT tests/linux/boot.py TIMEOUT 200 CASES boot broken-mmio broken-irq)
  vzlab_add_py_cases(PREFIX linux.control- SCRIPT tests/arm/control.py TIMEOUT 600 CASES ordering startup-rollback EXTRA_ARGS --linux)
  vzlab_add_py_cases(PREFIX linux. SCRIPT tests/linux/lifecycle.py TIMEOUT 1000 CASES lifecycle gdb)
endif()
