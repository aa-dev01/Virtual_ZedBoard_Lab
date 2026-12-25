if(NOT VZLAB_ARM OR NOT VZLAB_LINUX)
  message(FATAL_ERROR "VZLAB_UART qualification fixtures require ARM/Linux; PTY transport itself is optional at runtime")
endif()
set(uart_out "${CMAKE_BINARY_DIR}/uart_generated")
file(GLOB uart_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/guest/uart/*" "${CMAKE_SOURCE_DIR}/firmware/phase3a/*")
add_custom_command(OUTPUT "${uart_out}/receipt.json"
  BYPRODUCTS "${uart_out}/init" "${uart_out}/init-corrupt" "${uart_out}/initramfs-corrupt.cpio.gz" "${uart_out}/corrupt.dtb" "${uart_out}/initramfs.cpio.gz" "${uart_out}/single.dtb" "${uart_out}/smp.dtb" "${uart_out}/firmware.elf"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" image uart --output "${uart_out}"
  DEPENDS ${uart_sources} tools/_gen_common.py boards/zedboard/phase2b/guest.dts boards/zedboard/phase2d/guest.dts firmware/phase2a/start.S firmware/phase2a/link.ld VERBATIM)
add_custom_target(vzlab-uart-images ALL DEPENDS "${uart_out}/receipt.json")
add_dependencies(vzlabctl vzlab-uart-images)

vzlab_gen_provenance(DOMAIN uart TIMEOUT 60
  TARGETS vzlabctl vzlab-plsim DEPS vzlab-uart-images
  SETTINGS "build_type=${CMAKE_BUILD_TYPE}" "ubsan=${VZLAB_UBSAN}" "bench=${VZLAB_BENCH}" "dma=${VZLAB_DMA}" "smp=${VZLAB_SMP}")

if(BUILD_TESTING)
  vzlab_add_py_cases(PREFIX uart. SCRIPT tests/uart/integration.py TIMEOUT 600 CASES single bare observer pressure lifecycle gdb disabled startup)
  if(VZLAB_SMP)
    vzlab_add_py_cases(PREFIX uart. SCRIPT tests/uart/integration.py TIMEOUT 600 CASES smp smp-gdb)
  endif()
  vzlab_add_py_cases(PREFIX uart. SCRIPT tests/uart/integration.py TIMEOUT 210 CASES detect-corruption)
endif()
