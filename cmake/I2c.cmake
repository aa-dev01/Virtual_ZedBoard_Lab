if(NOT VZLAB_ARM OR NOT VZLAB_LINUX)
  message(FATAL_ERROR "VZLAB_I2C requires ARM/Linux; normal PL builds remain independent")
endif()
file(GLOB i2c_hdl CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/designs/i2c/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${i2c_hdl} "${CMAKE_SOURCE_DIR}/tools/_gen_common.py")

set(_i2c_variants native edge high stretch premature)
foreach(_i RANGE 0 4)
  list(GET _i2c_variants ${_i} variant)
  set(output "${CMAKE_BINARY_DIR}/i2c_generated/${variant}")
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" model i2c --output "${output}" --defect ${_i} COMMAND_ERROR_IS_FATAL ANY)
  vzlab_verilated_module(TARGET vzlab_i2c_${variant} SOURCE src/i2c/model.cpp
    VERILOG "${output}/model.v" PREFIX Vlab_i2c TOP lab_i2c EXPORTS src/i2c/exports.map)
endforeach()
foreach(variant native corrupt)
  add_library(vzlab_i2c_device_${variant} MODULE plugins/i2c/register_device.c)
  target_link_libraries(vzlab_i2c_device_${variant} PRIVATE vzlab_plugin_api)
  target_compile_options(vzlab_i2c_device_${variant} PRIVATE -pedantic-errors -Wall -Wextra -Werror -fvisibility=hidden)
  target_link_options(vzlab_i2c_device_${variant} PRIVATE "LINKER:--version-script=${CMAKE_SOURCE_DIR}/src/plugin/exports.map")
  set_target_properties(vzlab_i2c_device_${variant} PROPERTIES PREFIX "")
  if(variant STREQUAL "corrupt")
    target_compile_definitions(vzlab_i2c_device_${variant} PRIVATE VZLAB_I2C_BAD_DATA=1)
  endif()
endforeach()

target_sources(vzlab_arm_platform PRIVATE src/i2c/engine.cpp)
target_link_libraries(vzlab_arm_platform PUBLIC vzlab_sim)
target_include_directories(vzlab_arm_platform PUBLIC "${CMAKE_BINARY_DIR}/i2c_generated/native")
target_compile_definitions(vzlab_arm_platform PUBLIC VZLAB_I2C_ENABLED=1)
target_compile_definitions(vzlabctl PRIVATE VZLAB_I2C_ENABLED=1 VZLAB_I2C_MODEL="$<TARGET_FILE:vzlab_i2c_native>" VZLAB_I2C_DEVICE="$<TARGET_FILE:vzlab_i2c_device_native>")
add_dependencies(vzlabctl vzlab_i2c_native vzlab_i2c_device_native)

set(i2c_out "${CMAKE_BINARY_DIR}/i2c_generated/linux")
add_custom_command(OUTPUT "${i2c_out}/receipt.json"
  BYPRODUCTS "${i2c_out}/init" "${i2c_out}/initramfs.cpio.gz" "${i2c_out}/single.dtb" "${i2c_out}/smp.dtb"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" image i2c --output "${i2c_out}"
  DEPENDS designs/arm/registers.json guest/i2c/init.c tools/_gen_common.py designs/i2c/registers.json boards/zedboard/phase2b/guest.dts boards/zedboard/phase2d/guest.dts VERBATIM)
add_custom_target(vzlab-i2c-images ALL DEPENDS "${i2c_out}/receipt.json")
add_dependencies(vzlabctl vzlab-i2c-images)
target_compile_definitions(vzlabctl PRIVATE VZLAB_I2C_SINGLE_DTB="${i2c_out}/single.dtb" VZLAB_I2C_SMP_DTB="${i2c_out}/smp.dtb" VZLAB_I2C_INITRAMFS="${i2c_out}/initramfs.cpio.gz")

if(BUILD_TESTING)
  add_executable(vzlab-i2c-adapter tests/i2c/adapter.cpp)
  target_link_libraries(vzlab-i2c-adapter PRIVATE vzlab_arm_platform)
  vzlab_add_tests(PREFIX i2c.adapter- TIMEOUT 45 COMMAND vzlab-i2c-adapter $<TARGET_FILE:vzlab_i2c_native> $<TARGET_FILE:vzlab_i2c_device_native>
    CASES data nack stuck unknown cancel reset access stretch-cancel pause incomplete bounds)
  add_test(NAME i2c.adapter-contention COMMAND vzlab-i2c-adapter $<TARGET_FILE:vzlab_i2c_native> $<TARGET_FILE:vzlab_i2c_device_native> contention)
  foreach(_spec
      "edge|vzlab_i2c_edge|vzlab_i2c_device_native|45|ASSERT I2C sampling only on resolved SCL high"
      "high|vzlab_i2c_high|vzlab_i2c_device_native|45|ASSERT I2C open-drain output must be zero"
      "stretch|vzlab_i2c_stretch|vzlab_i2c_device_native|45|ASSERT I2C high phase waits for resolved SCL"
      "premature|vzlab_i2c_premature|vzlab_i2c_device_native|45|ASSERT I2C completion after ninth falling edge"
      "device|vzlab_i2c_native|vzlab_i2c_device_corrupt|60|ASSERT I2C complete register data and guards")
    string(REPLACE "|" ";" _p "${_spec}")
    list(GET _p 0 _c)
    list(GET _p 1 _m)
    list(GET _p 2 _d)
    list(GET _p 3 _t)
    list(GET _p 4 _diag)
    add_test(NAME i2c.detect-${_c} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/verify.py" reject
      --contains "${_diag}" -- $<TARGET_FILE:vzlab-i2c-adapter> $<TARGET_FILE:${_m}> $<TARGET_FILE:${_d}> data)
    set_tests_properties(i2c.detect-${_c} PROPERTIES TIMEOUT ${_t})
  endforeach()
  add_test(NAME i2c.public-boundary COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/i2c/boundary.py" --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(i2c.adapter-contention i2c.public-boundary PROPERTIES TIMEOUT 60)
  vzlab_add_py_cases(PREFIX i2c. SCRIPT tests/i2c/integration.py TIMEOUT 1000 CASES single gdb lifecycle startup production-corrupt)
  if(VZLAB_SMP)
    vzlab_add_py_cases(PREFIX i2c. SCRIPT tests/i2c/integration.py TIMEOUT 600 CASES smp smp-gdb)
  endif()

  add_executable(vzlab-i2c-model-probe tests/i2c/model_probe.cpp)
  target_include_directories(vzlab-i2c-model-probe PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(vzlab-i2c-model-probe PRIVATE ${CMAKE_DL_LIBS})
  vzlab_add_py_cases(PREFIX i2c.vhdl- SCRIPT tests/i2c/peripheral.py FLAG --defect TIMEOUT 120 CASES native edge high stretch premature)

  if(VZLAB_SPI)
    foreach(_tgt vzlab-analyzer-tests vzlab-decoder-tests)
      if(TARGET ${_tgt})
        target_link_libraries(${_tgt} PRIVATE vzlab_arm_platform)
        target_include_directories(${_tgt} PRIVATE "${CMAKE_BINARY_DIR}/spi_generated/native" "${CMAKE_BINARY_DIR}/i2c_generated/native")
        target_compile_definitions(${_tgt} PRIVATE VZLAB_SPI_ENABLED=1 VZLAB_I2C_ENABLED=1
          VZLAB_SPI_MODEL="$<TARGET_FILE:vzlab_spi_native>" VZLAB_SPI_DEVICE="$<TARGET_FILE:vzlab_spi_device_native>"
          VZLAB_I2C_MODEL="$<TARGET_FILE:vzlab_i2c_native>" VZLAB_I2C_DEVICE="$<TARGET_FILE:vzlab_i2c_device_native>")
        add_dependencies(${_tgt} vzlab_spi_native vzlab_spi_device_native vzlab_i2c_native vzlab_i2c_device_native)
      endif()
    endforeach()
    if(TARGET vzlab-analyzer-tests)
      add_test(NAME analyzer.arm-spi-i2c-pin-capture COMMAND vzlab-analyzer-tests arm-spi-i2c-pin-capture "${CMAKE_BINARY_DIR}")
      set_tests_properties(analyzer.arm-spi-i2c-pin-capture PROPERTIES TIMEOUT 20)
    endif()
  endif()
endif()

vzlab_gen_provenance(DOMAIN i2c TIMEOUT 60
  TARGETS vzlabctl vzlab-plsim vzlab_i2c_native vzlab_i2c_edge vzlab_i2c_high vzlab_i2c_stretch vzlab_i2c_premature vzlab_i2c_device_native vzlab_i2c_device_corrupt
  DEPS vzlab-i2c-images
  SETTINGS "build_type=${CMAKE_BUILD_TYPE}" "ubsan=${VZLAB_UBSAN}" "bench=${VZLAB_BENCH}" "dma=${VZLAB_DMA}" "smp=${VZLAB_SMP}")
