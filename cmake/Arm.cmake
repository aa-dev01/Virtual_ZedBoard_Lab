if(NOT VZLAB_VHDL)
  message(FATAL_ERROR "Phase 2A uses the qualified GHDL path; enable VZLAB_VHDL")
endif()
set(arm_deps "${CMAKE_SOURCE_DIR}/.deps/phase2a")
set(rp "${arm_deps}/src/libsystemctlm-soc")
if(NOT EXISTS "${rp}/libremote-port/remote-port-tlm.cc")
  message(FATAL_ERROR "Run scripts/bootstrap_arm.py explicitly; configuration never downloads")
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/bootstrap_arm.py" --verify-only
  RESULT_VARIABLE arm_status ERROR_VARIABLE arm_error)
if(NOT arm_status EQUAL 0)
  message(FATAL_ERROR "Pinned ARM dependencies failed verification; explicit bootstrap required: ${arm_error}")
endif()
file(GLOB_RECURSE arm_inputs CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/boards/*" "${CMAKE_SOURCE_DIR}/firmware/*" "${CMAKE_SOURCE_DIR}/patches/phase2a/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${arm_inputs} "${CMAKE_SOURCE_DIR}/arm-dependencies.lock.json"
  "${CMAKE_SOURCE_DIR}/scripts/bootstrap_arm.py" "${CMAKE_SOURCE_DIR}/designs/arm/lab_axil.vhd"
  "${CMAKE_SOURCE_DIR}/designs/arm/registers.json" "${CMAKE_SOURCE_DIR}/designs/arm/contracts.json" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py")

foreach(variant native broken)
  set(extra)
  if(variant STREQUAL "broken")
    set(extra --broken)
  endif()
  set(output "${CMAKE_BINARY_DIR}/arm_generated/${variant}")
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" model arm --output "${output}" ${extra} COMMAND_ERROR_IS_FATAL ANY)
  vzlab_verilated_module(TARGET vzlab_arm_${variant} SOURCE src/arm/model.cpp
    VERILOG "${output}/model.v" PREFIX Vlab_axil TOP lab_axil EXPORTS src/arm/exports.map)
endforeach()

add_library(vzlab_remote_port STATIC
  "${rp}/libremote-port/remote-port-tlm.cc" "${rp}/libremote-port/remote-port-tlm-wires.cc"
  "${rp}/libremote-port/remote-port-tlm-memory-master.cc" "${rp}/libremote-port/remote-port-tlm-memory-slave.cc"
  "${rp}/libremote-port/remote-port-tlm-ats.cc" "${rp}/libremote-port/remote-port-proto.c"
  "${rp}/libremote-port/remote-port-sk.c" "${rp}/libremote-port/safeio.c")
target_include_directories(vzlab_remote_port SYSTEM PUBLIC "${rp}" "${rp}/libremote-port")
target_compile_definitions(vzlab_remote_port PUBLIC SC_ALLOW_DEPRECATED_IEEE_API SC_INCLUDE_DYNAMIC_PROCESSES= PRIVATE _DEFAULT_SOURCE _POSIX_C_SOURCE=200809L)
target_link_libraries(vzlab_remote_port PUBLIC SystemC::systemc pthread)
add_library(vzlab_arm_platform STATIC src/arm/platform.cpp)
target_include_directories(vzlab_arm_platform PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(vzlab_arm_platform PUBLIC vzlab_remote_port vzlab_vga_capture ${CMAKE_DL_LIBS})
target_sources(vzlab-plsim PRIVATE src/arm/worker.cpp)
target_link_libraries(vzlab-plsim PRIVATE vzlab_arm_platform)
target_compile_definitions(vzlab-plsim PRIVATE VZLAB_ARM_ENABLED=1)
add_executable(vzlab-arm-entry tests/arm/entry.cpp)
target_link_libraries(vzlab-arm-entry PRIVATE vzlab_arm_platform)

find_program(ARM_GCC arm-none-eabi-gcc REQUIRED)
find_program(DTC dtc REQUIRED)
execute_process(COMMAND "${ARM_GCC}" -dumpfullversion OUTPUT_VARIABLE gcc_version OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
if(NOT gcc_version STREQUAL "15.2.0")
  message(FATAL_ERROR "Firmware compiler is pinned to 15.2.0, found ${gcc_version}")
endif()
set(_arm_fw_flags -mcpu=cortex-a9 -marm -mfloat-abi=soft -O2 -g -fdebug-prefix-map=${CMAKE_SOURCE_DIR}=/vzlab-source -fdebug-prefix-map=${CMAKE_BINARY_DIR}=/vzlab-build -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -Werror)
set(_arm_fw_srcs "${CMAKE_SOURCE_DIR}/firmware/phase2a/start.S" "${CMAKE_SOURCE_DIR}/firmware/phase2a/main.c")
set(_arm_fw_deps firmware/phase2a/start.S firmware/phase2a/main.c firmware/phase2a/link.ld designs/arm/registers.json)
set(firmware "${CMAKE_BINARY_DIR}/arm_generated/firmware.elf")
add_custom_command(OUTPUT "${firmware}"
  COMMAND "${ARM_GCC}" ${_arm_fw_flags} -I "${CMAKE_BINARY_DIR}/arm_generated/native" ${_arm_fw_srcs}
    -T "${CMAKE_SOURCE_DIR}/firmware/phase2a/link.ld" -Wl,--build-id=none -Wl,-Map=${CMAKE_BINARY_DIR}/arm_generated/firmware.map -o "${firmware}"
  DEPENDS ${_arm_fw_deps})
set(dtb "${CMAKE_BINARY_DIR}/arm_generated/hardware.dtb")
add_custom_command(OUTPUT "${dtb}" COMMAND "${DTC}" -I dts -O dtb -o "${dtb}" "${CMAKE_SOURCE_DIR}/boards/zedboard/phase2a/hardware.dts"
  DEPENDS boards/zedboard/phase2a/hardware.dts)
set(negative_firmware)
foreach(_spec "bad-clock|VZLAB_BAD_CLOCK" "no-release|VZLAB_NO_RELEASE")
  string(REPLACE "|" ";" _p "${_spec}")
  list(GET _p 0 case)
  list(GET _p 1 def)
  set(elf "${CMAKE_BINARY_DIR}/arm_generated/firmware-${case}.elf")
  add_custom_command(OUTPUT "${elf}"
    COMMAND "${ARM_GCC}" ${_arm_fw_flags} -D${def}=1 -I "${CMAKE_BINARY_DIR}/arm_generated/native" ${_arm_fw_srcs}
      -T "${CMAKE_SOURCE_DIR}/firmware/phase2a/link.ld" -Wl,--build-id=none -o "${elf}"
    DEPENDS ${_arm_fw_deps})
  list(APPEND negative_firmware "${elf}")
endforeach()
add_custom_target(vzlab-arm-firmware ALL DEPENDS "${firmware}" "${dtb}" ${negative_firmware})
add_dependencies(vzlabctl vzlab-arm-firmware vzlab_arm_native)
target_compile_definitions(vzlabctl PRIVATE VZLAB_ARM_ENABLED=1 VZLAB_ARM_MODEL="$<TARGET_FILE:vzlab_arm_native>"
  VZLAB_QEMU="${arm_deps}/install/qemu/bin/qemu-system-aarch64" VZLAB_ARM_FIRMWARE="${firmware}" VZLAB_ARM_HARDWARE="${dtb}")

if(BUILD_TESTING)
  add_executable(vzlab-arm-controls tests/arm/controls.cpp)
  vzlab_library(vzlab-arm-controls)
  target_link_libraries(vzlab-arm-controls PRIVATE vzlab_ipc)
  vzlab_add_py_cases(PREFIX arm.control- SCRIPT tests/arm/control.py TIMEOUT 90 CASES ordering startup-rollback)
  add_executable(vzlab-arm-pending tests/arm/pending.cpp)
  target_include_directories(vzlab-arm-pending PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(vzlab-arm-pending PRIVATE vzlab_ipc)
  vzlab_add_py_cases(PREFIX arm.paired- SCRIPT tests/arm/pair.py TIMEOUT 90 CASES firmware lifecycle gdb)
  add_executable(vzlab-arm-access tests/arm/access.cpp)
  target_link_libraries(vzlab-arm-access PRIVATE vzlab_arm_platform)
  add_test(NAME arm.access COMMAND vzlab-arm-access $<TARGET_FILE:vzlab_arm_native>)
  set_tests_properties(arm.access PROPERTIES TIMEOUT 10)
  add_test(NAME arm.boot COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/arm/boot.py" --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(arm.boot PROPERTIES TIMEOUT 50)
  vzlab_add_py_cases(PREFIX arm.boot- SCRIPT tests/arm/boot.py TIMEOUT 50 CASES bad-clock no-release)
  add_executable(vzlab-arm-model-probe tests/arm/model_probe.cpp)
  target_include_directories(vzlab-arm-model-probe PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(vzlab-arm-model-probe PRIVATE ${CMAKE_DL_LIBS})
  add_test(NAME arm.peripheral COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/arm/peripheral.py" --build "${CMAKE_BINARY_DIR}")
  add_test(NAME arm.detect-broken COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/arm/peripheral.py" --build "${CMAKE_BINARY_DIR}" --detect-broken)
  set_tests_properties(arm.peripheral arm.detect-broken PROPERTIES TIMEOUT 90)
  foreach(variant patched upstream)
    add_executable(vzlab-bridge-${variant} tests/arm/bridge.cpp)
    target_include_directories(vzlab-bridge-${variant} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    if(variant STREQUAL "upstream")
      target_include_directories(vzlab-bridge-${variant} BEFORE PRIVATE "${arm_deps}/upstream")
    endif()
    target_link_libraries(vzlab-bridge-${variant} PRIVATE vzlab_remote_port)
  endforeach()
  vzlab_add_tests(PREFIX arm.bridge-reset- TIMEOUT 10 COMMAND vzlab-bridge-patched CASES AW W B AR R)
  add_test(NAME arm.detect-upstream-reset-hang COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/verify.py" reject
    --contains "ASSERT reset completion and recovery" -- $<TARGET_FILE:vzlab-bridge-upstream> W)
  set_tests_properties(arm.detect-upstream-reset-hang PROPERTIES TIMEOUT 10)
endif()

vzlab_gen_provenance(DOMAIN arm TIMEOUT 30
  TARGETS vzlab-plsim vzlabctl vzlab_arm_native vzlab_arm_broken vzlab-arm-entry
  DEPS vzlab-arm-firmware
  SETTINGS "build_type=${CMAKE_BUILD_TYPE}" "ubsan=${VZLAB_UBSAN}" "cxx=${CMAKE_CXX_COMPILER}" "bench=${VZLAB_BENCH}" "linux=${VZLAB_LINUX}")
