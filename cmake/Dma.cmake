if(NOT VZLAB_ARM OR NOT VZLAB_LINUX)
  message(FATAL_ERROR "VZLAB_DMA requires the optional ARM and Linux profiles")
endif()
file(GLOB dma_hdl CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/designs/dma/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dma_hdl} "${CMAKE_SOURCE_DIR}/tools/_gen_common.py")

set(_dma_variants native premature corrupt)
foreach(_i RANGE 0 2)
  list(GET _dma_variants ${_i} variant)
  set(output "${CMAKE_BINARY_DIR}/dma_generated/${variant}")
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" model dma --output "${output}" --defect ${_i} COMMAND_ERROR_IS_FATAL ANY)
  vzlab_verilated_module(TARGET vzlab_dma_${variant} SOURCE src/dma/model.cpp
    VERILOG "${output}/model.v" PREFIX Vlab_dma TOP lab_dma EXPORTS src/dma/exports.map)
endforeach()

target_sources(vzlab_arm_platform PRIVATE src/dma/engine.cpp)
target_include_directories(vzlab_arm_platform PUBLIC "${CMAKE_BINARY_DIR}/dma_generated/native")
target_compile_definitions(vzlab_arm_platform PUBLIC VZLAB_DMA_ENABLED=1)
target_compile_definitions(vzlabctl PRIVATE VZLAB_DMA_ENABLED=1 VZLAB_DMA_MODEL="$<TARGET_FILE:vzlab_dma_native>")
add_dependencies(vzlabctl vzlab_dma_native)

execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/bootstrap_dma.py" --verify-only COMMAND_ERROR_IS_FATAL ANY)
file(READ "${CMAKE_SOURCE_DIR}/.deps/phase2c/receipt.json" dma_kernel_receipt)
string(JSON dma_image GET "${dma_kernel_receipt}" image)
file(GLOB dma_guest_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/guest/dma/*" "${CMAKE_SOURCE_DIR}/boards/zedboard/phase2c/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dma_guest_sources}
  "${CMAKE_SOURCE_DIR}/.deps/phase2c/receipt.json" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py")
set(dma_out "${CMAKE_BINARY_DIR}/dma_generated/linux")
add_custom_command(OUTPUT "${dma_out}/receipt.json"
  BYPRODUCTS "${dma_out}/init" "${dma_out}/initramfs.cpio.gz" "${dma_out}/guest.dtb" "${dma_out}/hardware.dtb" "${dma_out}/boot.elf"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" image dma --output "${dma_out}"
  DEPENDS ${dma_guest_sources} guest/linux/init.c guest/linux/boot.S guest/linux/boot.c guest/linux/boot.ld
    tools/_gen_common.py designs/dma/registers.json "${CMAKE_SOURCE_DIR}/.deps/phase2c/receipt.json" VERBATIM)
add_custom_target(vzlab-dma-images ALL DEPENDS "${dma_out}/receipt.json")
add_dependencies(vzlabctl vzlab-dma-images)
target_compile_definitions(vzlabctl PRIVATE VZLAB_DMA_HARDWARE="${dma_out}/hardware.dtb"
  VZLAB_DMA_IMAGE="${dma_image}" VZLAB_DMA_GUEST_DTB="${dma_out}/guest.dtb" VZLAB_DMA_INITRAMFS="${dma_out}/initramfs.cpio.gz")

set(dma_probe "${CMAKE_BINARY_DIR}/dma_generated/probe.elf")
set(dma_hole "${CMAKE_BINARY_DIR}/dma_generated/hardware-hole.dtb")
add_custom_command(OUTPUT "${dma_probe}"
  COMMAND "${ARM_GCC}" -mcpu=cortex-a9 -marm -mfloat-abi=soft -O2 -g -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -Werror
    -fdebug-prefix-map=${CMAKE_SOURCE_DIR}=/vzlab-source -I "${CMAKE_BINARY_DIR}/dma_generated/native"
    "${CMAKE_SOURCE_DIR}/firmware/phase2a/start.S" "${CMAKE_SOURCE_DIR}/firmware/phase2c/main.c"
    -T "${CMAKE_SOURCE_DIR}/firmware/phase2a/link.ld" -Wl,--build-id=none -o "${dma_probe}"
  DEPENDS firmware/phase2a/start.S firmware/phase2a/link.ld firmware/phase2c/main.c designs/dma/registers.json)
add_custom_command(OUTPUT "${dma_hole}" COMMAND "${DTC}" -I dts -O dtb -o "${dma_hole}" "${CMAKE_SOURCE_DIR}/boards/zedboard/phase2c/hardware-hole.dts"
  DEPENDS boards/zedboard/phase2c/hardware-hole.dts)
add_custom_target(vzlab-dma-probe ALL DEPENDS "${dma_probe}" "${dma_hole}")

if(BUILD_TESTING)
  add_executable(vzlab-dma-adapter tests/dma/adapter.cpp)
  target_link_libraries(vzlab-dma-adapter PRIVATE vzlab_arm_platform)
  vzlab_add_tests(PREFIX dma.adapter- TIMEOUT 15 COMMAND vzlab-dma-adapter $<TARGET_FILE:vzlab_dma_native>
    CASES copy range error error-read cancel reset-read reset-write forbidden)
  add_test(NAME dma.detect-premature COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/verify.py" reject
    --contains "ASSERT DMA premature completion" -- $<TARGET_FILE:vzlab-dma-adapter> $<TARGET_FILE:vzlab_dma_premature> premature)
  add_test(NAME dma.detect-corrupt COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/verify.py" reject
    --contains "ASSERT complete copied data and surrounding sentinels" -- $<TARGET_FILE:vzlab-dma-adapter> $<TARGET_FILE:vzlab_dma_corrupt> corrupt)
  add_executable(vzlab-dma-bypass tests/dma/adapter.cpp src/dma/engine.cpp)
  target_link_libraries(vzlab-dma-bypass PRIVATE vzlab_remote_port ${CMAKE_DL_LIBS})
  target_include_directories(vzlab-dma-bypass PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_BINARY_DIR}/dma_generated/native")
  target_compile_definitions(vzlab-dma-bypass PRIVATE VZLAB_DMA_BYPASS_GUARD=1)
  add_test(NAME dma.detect-bypass COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/verify.py" reject
    --contains "ASSERT forbidden request reached backend" -- $<TARGET_FILE:vzlab-dma-bypass> $<TARGET_FILE:vzlab_dma_native> forbidden)
  set_tests_properties(dma.detect-premature dma.detect-corrupt dma.detect-bypass PROPERTIES TIMEOUT 15)

  add_executable(vzlab-dma-model-probe tests/dma/model_probe.cpp)
  target_include_directories(vzlab-dma-model-probe PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(vzlab-dma-model-probe PRIVATE ${CMAKE_DL_LIBS})
  vzlab_add_py_cases(PREFIX dma.vhdl- SCRIPT tests/dma/peripheral.py FLAG --defect TIMEOUT 90 CASES native premature corrupt)

  add_test(NAME dma.linux COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/dma/linux.py" --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(dma.linux PROPERTIES TIMEOUT 210)
  add_test(NAME dma.managed COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/dma/managed.py" --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(dma.managed PROPERTIES TIMEOUT 55)
  vzlab_add_py_cases(PREFIX dma. SCRIPT tests/dma/lifecycle.py TIMEOUT 1000 CASES lifecycle gdb)
  vzlab_add_py_cases(PREFIX dma.detect-production- SCRIPT tests/dma/defects.py TIMEOUT 210 CASES premature corrupt)
  vzlab_add_py_cases(PREFIX dma.cancel- SCRIPT tests/dma/cancel.py FLAG --backend TIMEOUT 90 CASES native compiled)

  add_executable(vzlab-dma-range tests/dma/range.cpp)
  target_include_directories(vzlab-dma-range PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_BINARY_DIR}/dma_generated/native")
  add_executable(vzlab-dma-endpoint tests/dma/endpoint.cpp)
  target_link_libraries(vzlab-dma-endpoint PRIVATE vzlab_arm_platform)
  add_executable(vzlab-dma-cancel-adapter tests/dma/cancel_adapter.cpp)
  target_link_libraries(vzlab-dma-cancel-adapter PRIVATE vzlab_arm_platform)
  add_test(NAME dma.range-boundaries COMMAND vzlab-dma-range)
  add_test(NAME dma.endpoint-backpressure COMMAND vzlab-dma-endpoint)
  add_test(NAME dma.fixture-complete-records COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/dma/records.py")
  add_test(NAME dma.resource-observation COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/dma/resource_checks.py")
  set_tests_properties(dma.range-boundaries dma.resource-observation PROPERTIES TIMEOUT 10)
  set_tests_properties(dma.endpoint-backpressure PROPERTIES TIMEOUT 15)
  set_tests_properties(dma.fixture-complete-records PROPERTIES TIMEOUT 5)
  vzlab_add_tests(PREFIX dma.cancel-adapter- TIMEOUT 15 COMMAND vzlab-dma-cancel-adapter $<TARGET_FILE:vzlab_dma_native>
    CASES read-before read-coincident read-after write-before write-coincident write-after final-before final-coincident final-after)
endif()

vzlab_gen_provenance(DOMAIN dma TIMEOUT 120
  TARGETS vzlabctl vzlab-plsim vzlab_dma_native vzlab_dma_premature vzlab_dma_corrupt
  DEPS vzlab-dma-images vzlab-dma-probe
  SETTINGS "build_type=${CMAKE_BUILD_TYPE}" "ubsan=${VZLAB_UBSAN}" "bench=${VZLAB_BENCH}")
