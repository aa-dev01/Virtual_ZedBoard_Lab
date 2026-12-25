if(NOT VZLAB_ARM OR NOT VZLAB_LINUX)
  message(FATAL_ERROR "VZLAB_SPI requires ARM/Linux; normal PL builds remain independent")
endif()
file(GLOB spi_hdl CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/designs/spi/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${spi_hdl} "${CMAKE_SOURCE_DIR}/tools/_gen_common.py")

set(_spi_variants native edge corrupt premature)
foreach(_i RANGE 0 3)
  list(GET _spi_variants ${_i} variant)
  set(output "${CMAKE_BINARY_DIR}/spi_generated/${variant}")
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" model spi --output "${output}" --defect ${_i} COMMAND_ERROR_IS_FATAL ANY)
  vzlab_verilated_module(TARGET vzlab_spi_${variant} SOURCE src/spi/model.cpp
    VERILOG "${output}/model.v" PREFIX Vlab_spi TOP lab_spi EXPORTS src/spi/exports.map)
endforeach()
foreach(variant native corrupt)
  add_library(vzlab_spi_device_${variant} MODULE plugins/spi/eeprom.c)
  target_link_libraries(vzlab_spi_device_${variant} PRIVATE vzlab_plugin_api)
  target_compile_options(vzlab_spi_device_${variant} PRIVATE -pedantic-errors -Wall -Wextra -Werror -fvisibility=hidden)
  target_link_options(vzlab_spi_device_${variant} PRIVATE "LINKER:--version-script=${CMAKE_SOURCE_DIR}/src/plugin/exports.map")
  set_target_properties(vzlab_spi_device_${variant} PROPERTIES PREFIX "")
  if(variant STREQUAL "corrupt")
    target_compile_definitions(vzlab_spi_device_${variant} PRIVATE VZLAB_SPI_BAD_DEVICE=1)
  endif()
endforeach()

target_sources(vzlab_arm_platform PRIVATE src/spi/engine.cpp)
target_link_libraries(vzlab_arm_platform PUBLIC vzlab_sim)
target_include_directories(vzlab_arm_platform PUBLIC "${CMAKE_BINARY_DIR}/spi_generated/native")
target_compile_definitions(vzlab_arm_platform PUBLIC VZLAB_SPI_ENABLED=1)
target_compile_definitions(vzlabctl PRIVATE VZLAB_SPI_ENABLED=1 VZLAB_SPI_MODEL="$<TARGET_FILE:vzlab_spi_native>" VZLAB_SPI_DEVICE="$<TARGET_FILE:vzlab_spi_device_native>")
add_dependencies(vzlabctl vzlab_spi_native vzlab_spi_device_native)

set(spi_out "${CMAKE_BINARY_DIR}/spi_generated/linux")
add_custom_command(OUTPUT "${spi_out}/receipt.json"
  BYPRODUCTS "${spi_out}/init" "${spi_out}/initramfs.cpio.gz" "${spi_out}/single.dtb" "${spi_out}/smp.dtb"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" image spi --output "${spi_out}"
  DEPENDS designs/arm/registers.json guest/spi/init.c tools/_gen_common.py designs/spi/registers.json boards/zedboard/phase2b/guest.dts boards/zedboard/phase2d/guest.dts VERBATIM)
add_custom_target(vzlab-spi-images ALL DEPENDS "${spi_out}/receipt.json")
add_dependencies(vzlabctl vzlab-spi-images)
target_compile_definitions(vzlabctl PRIVATE VZLAB_SPI_SINGLE_DTB="${spi_out}/single.dtb" VZLAB_SPI_SMP_DTB="${spi_out}/smp.dtb" VZLAB_SPI_INITRAMFS="${spi_out}/initramfs.cpio.gz")

if(BUILD_TESTING)
  add_executable(vzlab-spi-adapter tests/spi/adapter.cpp)
  target_link_libraries(vzlab-spi-adapter PRIVATE vzlab_arm_platform)
  vzlab_add_tests(PREFIX spi.adapter- TIMEOUT 30 COMMAND vzlab-spi-adapter $<TARGET_FILE:vzlab_spi_native> $<TARGET_FILE:vzlab_spi_device_native>
    CASES data framing cancel reset contention unknown release access)
  foreach(_spec
      "edge|vzlab_spi_edge|vzlab_spi_device_native|ASSERT SPI samples only on rising SCLK"
      "corrupt|vzlab_spi_corrupt|vzlab_spi_device_native|ASSERT SPI complete EEPROM data and guards"
      "premature|vzlab_spi_premature|vzlab_spi_device_native|ASSERT SPI completion after eighth falling edge"
      "device|vzlab_spi_native|vzlab_spi_device_corrupt|ASSERT SPI complete EEPROM data and guards")
    string(REPLACE "|" ";" _p "${_spec}")
    list(GET _p 0 _c)
    list(GET _p 1 _m)
    list(GET _p 2 _d)
    list(GET _p 3 _diag)
    add_test(NAME spi.detect-${_c} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/verify.py" reject
      --contains "${_diag}" -- $<TARGET_FILE:vzlab-spi-adapter> $<TARGET_FILE:${_m}> $<TARGET_FILE:${_d}> data)
    set_tests_properties(spi.detect-${_c} PROPERTIES TIMEOUT 30)
  endforeach()

  add_executable(vzlab-spi-model-probe tests/spi/model_probe.cpp)
  target_include_directories(vzlab-spi-model-probe PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(vzlab-spi-model-probe PRIVATE ${CMAKE_DL_LIBS})
  vzlab_add_py_cases(PREFIX spi.vhdl- SCRIPT tests/spi/peripheral.py FLAG --defect TIMEOUT 100 CASES native edge corrupt premature)
  vzlab_add_py_cases(PREFIX spi. SCRIPT tests/spi/integration.py TIMEOUT 1000 CASES single gdb lifecycle startup production-corrupt)
  if(VZLAB_SMP)
    vzlab_add_py_cases(PREFIX spi. SCRIPT tests/spi/integration.py TIMEOUT 360 CASES smp)
  endif()
  add_test(NAME spi.public-boundary COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/spi/boundary.py" --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(spi.public-boundary PROPERTIES TIMEOUT 60)

  add_executable(vzlab-spi-capture tests/spi/capture.cpp)
  target_link_libraries(vzlab-spi-capture PRIVATE vzlab_arm_platform)
  add_executable(vzlab-spi-capture-reviewed tests/spi/capture.cpp tests/spi/fixtures/reviewed_engine.cpp)
  target_link_libraries(vzlab-spi-capture-reviewed PRIVATE vzlab_arm_platform)
  add_executable(vzlab-spi-capture-policy tests/spi/capture_policy.cpp)
  target_include_directories(vzlab-spi-capture-policy PRIVATE "${CMAKE_SOURCE_DIR}/src")
  foreach(_spec "production|spi.capture-quota" "reviewed|spi.detect-reviewed-capture" "policy|spi.capture-policy")
    string(REPLACE "|" ";" _p "${_spec}")
    list(GET _p 0 _c)
    list(GET _p 1 _n)
    add_test(NAME ${_n} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/spi/capture.py" --build "${CMAKE_BINARY_DIR}" --case ${_c})
    set_tests_properties(${_n} PROPERTIES TIMEOUT 45)
  endforeach()
endif()

vzlab_gen_provenance(DOMAIN spi TIMEOUT 60
  TARGETS vzlabctl vzlab-plsim vzlab_spi_native vzlab_spi_edge vzlab_spi_corrupt vzlab_spi_premature vzlab_spi_device_native vzlab_spi_device_corrupt
  DEPS vzlab-spi-images
  SETTINGS "build_type=${CMAKE_BUILD_TYPE}" "ubsan=${VZLAB_UBSAN}" "bench=${VZLAB_BENCH}" "dma=${VZLAB_DMA}" "smp=${VZLAB_SMP}")
