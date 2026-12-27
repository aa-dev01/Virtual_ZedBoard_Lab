if(NOT VZLAB_DMA)
  message(FATAL_ERROR "VZLAB_SMP requires VZLAB_DMA/ARM/Linux; explicitly bootstrap_smp.py first")
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/bootstrap_smp.py" --verify-only COMMAND_ERROR_IS_FATAL ANY)
file(READ "${CMAKE_SOURCE_DIR}/.deps/phase2d/receipt.json" smp_kernel_receipt)
string(JSON smp_image GET "${smp_kernel_receipt}" image)
set(smp_out "${CMAKE_BINARY_DIR}/smp_generated")
file(GLOB smp_inputs CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/guest/smp/*" "${CMAKE_SOURCE_DIR}/boards/zedboard/phase2d/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${smp_inputs} "${CMAKE_SOURCE_DIR}/.deps/phase2d/receipt.json" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py")
add_custom_command(OUTPUT "${smp_out}/receipt.json"
  BYPRODUCTS "${smp_out}/init" "${smp_out}/initramfs.cpio.gz" "${smp_out}/hardware.dtb" "${smp_out}/guest.dtb" "${smp_out}/guest-no-secondary.dtb" "${smp_out}/guest-corrupt.dtb" "${smp_out}/init-corrupt" "${smp_out}/initramfs-corrupt.cpio.gz" "${smp_out}/boot.elf"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" image smp --output "${smp_out}"
  DEPENDS ${smp_inputs} guest/linux/init.c guest/linux/boot.S guest/linux/boot.c guest/linux/boot.ld guest/dma/driver.c guest/dma/uapi.h tools/_gen_common.py designs/dma/registers.json designs/arm/registers.json "${CMAKE_SOURCE_DIR}/.deps/phase2d/receipt.json" VERBATIM)
add_custom_target(vzlab-smp-images ALL DEPENDS "${smp_out}/receipt.json")
add_dependencies(vzlabctl vzlab-smp-images)
target_compile_definitions(vzlabctl PRIVATE VZLAB_SMP_ENABLED=1 VZLAB_SMP_HARDWARE="${smp_out}/hardware.dtb"
  VZLAB_SMP_BOOT="${smp_out}/boot.elf" VZLAB_SMP_IMAGE="${smp_image}" VZLAB_SMP_GUEST_DTB="${smp_out}/guest.dtb" VZLAB_SMP_INITRAMFS="${smp_out}/initramfs.cpio.gz")

vzlab_gen_provenance(DOMAIN smp TIMEOUT 120
  TARGETS vzlabctl vzlab-plsim vzlab_dma_native vzlab_dma_premature vzlab_dma_corrupt
  DEPS vzlab-smp-images vzlab-dma-probe
  SETTINGS "build_type=${CMAKE_BUILD_TYPE}" "ubsan=${VZLAB_UBSAN}" "bench=${VZLAB_BENCH}")

if(BUILD_TESTING)
  vzlab_add_py_cases(PREFIX smp. SCRIPT tests/smp/linux.py TIMEOUT 210 CASES linux missing-secondary corrupt-handoff)
  vzlab_add_py_cases(PREFIX smp. SCRIPT tests/smp/lifecycle.py TIMEOUT 1000 CASES gdb lifecycle shutdown)
  vzlab_add_py_cases(PREFIX smp. SCRIPT tests/smp/reject.py TIMEOUT 60 CASES gdb-count startup-count)
  add_test(NAME smp.psci-probe COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/smp/probe.py" --build "${CMAKE_BINARY_DIR}")
  add_test(NAME smp.detect-no-release COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/smp/probe.py" --build "${CMAKE_BINARY_DIR}" --missing-secondary)
  set_tests_properties(smp.psci-probe smp.detect-no-release PROPERTIES TIMEOUT 60)
endif()
