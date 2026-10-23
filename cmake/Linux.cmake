if(NOT VZLAB_ARM)
  message(FATAL_ERROR "The Linux profile requires VZLAB_ARM; PL-only stays independent")
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/bootstrap_linux.py" --verify-only
  COMMAND_ERROR_IS_FATAL ANY)
file(GLOB linux_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/guest/linux/*" "${CMAKE_SOURCE_DIR}/boards/zedboard/phase2b/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${linux_sources}
  "${CMAKE_SOURCE_DIR}/tools/linux_image.py" "${CMAKE_SOURCE_DIR}/tools/linux_provenance.py"
  "${CMAKE_SOURCE_DIR}/linux-dependencies.lock.json" "${CMAKE_SOURCE_DIR}/.deps/phase2b/receipt.json")
set(linux_out "${CMAKE_BINARY_DIR}/linux_generated")
add_custom_command(OUTPUT "${linux_out}/receipt.json"
  BYPRODUCTS "${linux_out}/boot.elf" "${linux_out}/init" "${linux_out}/initramfs.cpio.gz"
    "${linux_out}/guest.dtb" "${linux_out}/guest-bad-irq.dtb" "${linux_out}/guest-bad-mmio.dtb" "${linux_out}/hardware.dtb"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/linux_image.py" --output "${linux_out}"
  DEPENDS ${linux_sources} tools/linux_image.py tools/arm_registers.py designs/arm/registers.json
    "${CMAKE_SOURCE_DIR}/.deps/phase2b/receipt.json" VERBATIM)
add_custom_target(vzlab-linux-images ALL DEPENDS "${linux_out}/receipt.json")
add_dependencies(vzlabctl vzlab-linux-images)
target_compile_definitions(vzlabctl PRIVATE VZLAB_LINUX_ENABLED=1
  VZLAB_LINUX_BOOT="${linux_out}/boot.elf" VZLAB_LINUX_HARDWARE="${linux_out}/hardware.dtb"
  VZLAB_LINUX_IMAGE="${CMAKE_SOURCE_DIR}/.deps/phase2b/install/Image"
  VZLAB_LINUX_GUEST_DTB="${linux_out}/guest.dtb" VZLAB_LINUX_INITRAMFS="${linux_out}/initramfs.cpio.gz")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/linux_provenance.py" inputs
  --build "${CMAKE_BINARY_DIR}" --setting "build_type=${CMAKE_BUILD_TYPE}" --setting "ubsan=${VZLAB_UBSAN}"
  --setting "bench=${VZLAB_BENCH}" COMMAND_ERROR_IS_FATAL ANY)
set(linux_hosts vzlabctl vzlab-plsim)
if(TARGET vzlab-bench)
  list(APPEND linux_hosts vzlab-bench)
endif()
foreach(target IN LISTS linux_hosts)
  target_sources(${target} PRIVATE "${CMAKE_BINARY_DIR}/linux_receipts/identity.cpp")
endforeach()
add_custom_target(vzlab-linux-provenance ALL
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/linux_provenance.py" seal --build "${CMAKE_BINARY_DIR}"
  DEPENDS ${linux_hosts} vzlab-linux-images vzlab-arm-provenance VERBATIM)
if(BUILD_TESTING)
  foreach(case boot broken-mmio broken-irq)
    add_test(NAME linux.${case} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/linux/boot.py" --build "${CMAKE_BINARY_DIR}" --case ${case})
    set_tests_properties(linux.${case} PROPERTIES TIMEOUT 200)
  endforeach()
  foreach(case ordering startup-rollback)
    add_test(NAME linux.control-${case} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/arm/control.py" --build "${CMAKE_BINARY_DIR}" --case ${case} --linux)
    set_tests_properties(linux.control-${case} PROPERTIES TIMEOUT 600)
  endforeach()
  foreach(case lifecycle gdb)
    add_test(NAME linux.${case} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/linux/lifecycle.py" --build "${CMAKE_BINARY_DIR}" --case ${case})
    set_tests_properties(linux.${case} PROPERTIES TIMEOUT 1000)
  endforeach()
  add_test(NAME linux.build-provenance COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/linux_provenance.py" verify --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(linux.build-provenance PROPERTIES TIMEOUT 90)
endif()
