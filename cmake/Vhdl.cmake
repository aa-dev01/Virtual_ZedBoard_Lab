# GHDL export is an explicit local tool invocation, never a dependency download.
set(VZLAB_VHDL_TOOL "${CMAKE_SOURCE_DIR}/tools/vhdl.py")
set(VZLAB_VHDL_CONTRACTS "${CMAKE_SOURCE_DIR}/designs/vhdl/contracts.json")
set(VZLAB_VHDL_RECEIPTS "${CMAKE_SOURCE_DIR}/tools/vhdl_provenance.py")
file(READ "${VZLAB_VHDL_CONTRACTS}" vhdl_registry)
file(GLOB_RECURSE vhdl_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/designs/vhdl/*.vhd"
  "${CMAKE_SOURCE_DIR}/src/*.cpp" "${CMAKE_SOURCE_DIR}/src/*.hpp" "${CMAKE_SOURCE_DIR}/src/*.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${vhdl_sources}
  "${VZLAB_VHDL_TOOL}" "${VZLAB_VHDL_RECEIPTS}" "${CMAKE_SOURCE_DIR}/tools/vhdl_attempt.py" "${VZLAB_VHDL_CONTRACTS}"
  "${CMAKE_SOURCE_DIR}/dependencies.lock.json" "${CMAKE_SOURCE_DIR}/src/model/exports.map"
  "${CMAKE_SOURCE_DIR}/apps/plsim/vhdl_runner.cpp")

string(JSON vhdl_count LENGTH "${vhdl_registry}" models)
math(EXPR vhdl_last "${vhdl_count} - 1")
set(_vhdl_models)
set(_vhdl_model_args)
foreach(index RANGE 0 ${vhdl_last})
  string(JSON name MEMBER "${vhdl_registry}" models ${index})
  list(APPEND _vhdl_models "${name}")
  list(APPEND _vhdl_model_args --model "${name}")
endforeach()

execute_process(COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_TOOL}" prepare-batch
  --output-root "${CMAKE_BINARY_DIR}/vhdl_generated" ${_vhdl_model_args}
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "GHDL batch ingestion failed: ${output}\n${error}")
endif()

foreach(name IN LISTS _vhdl_models)
  string(JSON top GET "${vhdl_registry}" models ${name} top)
  set(target vzlab_vhdl_${name})
  vzlab_verilated_module(TARGET ${target} SOURCE src/model/fixture.cpp
    VERILOG "${CMAKE_BINARY_DIR}/vhdl_generated/${name}/model.v" PREFIX Vhdl_${name} TOP ${top}
    EXPORTS src/model/exports.map
    DEFS VZLAB_MODEL_HEADER="Vhdl_${name}.h" VZLAB_MODEL_CLASS=Vhdl_${name}
         VZLAB_MODEL_IDENTITY="${top}/ghdl-6.0.0/verilator-5.052/private-v2"
    EXTRA_ARGS -Wno-SYNCASYNCNET -Wno-PINCONNECTEMPTY)
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_RECEIPTS}" seal --model "${name}" --build "${CMAKE_BINARY_DIR}" VERBATIM)
endforeach()

add_executable(vzlab-vhdl-runner apps/plsim/vhdl_runner.cpp)
vzlab_library(vzlab-vhdl-runner)
target_link_libraries(vzlab-vhdl-runner PRIVATE vzlab_sim)
add_custom_command(TARGET vzlab-vhdl-runner POST_BUILD
  COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_RECEIPTS}" seal --model runner --build "${CMAKE_BINARY_DIR}" VERBATIM)

string(TOUPPER "${CMAKE_BUILD_TYPE}" build_upper)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_RECEIPTS}" inputs-batch
  ${_vhdl_model_args} --model runner --build "${CMAKE_BINARY_DIR}"
  --compiler "${CMAKE_CXX_COMPILER}" --verilator "${VERILATOR_BIN}"
  --setting "build_type=${CMAKE_BUILD_TYPE}" --setting "ubsan=${VZLAB_UBSAN}"
  --setting "cxx_flags=${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${build_upper}}"
  --setting "module_link_flags=${CMAKE_MODULE_LINKER_FLAGS} ${CMAKE_MODULE_LINKER_FLAGS_${build_upper}}"
  --setting "executable_link_flags=${CMAKE_EXE_LINKER_FLAGS} ${CMAKE_EXE_LINKER_FLAGS_${build_upper}}"
  --setting "cxx_standard=${CMAKE_CXX_STANDARD}" --setting "cmake=${CMAKE_VERSION}"
  --setting "generator=${CMAKE_GENERATOR}"
  RESULT_VARIABLE receipt_status ERROR_VARIABLE receipt_error)
if(NOT receipt_status EQUAL 0)
  message(FATAL_ERROR "VHDL build receipt batch failed: ${receipt_error}")
endif()
foreach(name IN LISTS _vhdl_models)
  target_sources(vzlab_vhdl_${name} PRIVATE "${CMAKE_BINARY_DIR}/vhdl_generated/${name}/build-identity.cpp")
endforeach()
target_sources(vzlab-vhdl-runner PRIVATE "${CMAKE_BINARY_DIR}/vhdl_generated/runner/build-identity.cpp")

if(BUILD_TESTING)
  foreach(_spec
      "counter-debounce|counter-debounce|debounce|" "initialization|initialization|initialization|"
      "reset|reset|core|" "feedback|feedback|core|" "open-drain|open-drain|core|"
      "detect.counter-step|feedback|bad_step|--negative" "detect.combinational|feedback|bad_feedback|--negative"
      "detect.open-drain|open-drain|bad_od|--negative" "detect.reset|reset|bad_reset|--negative"
      "detect.debounce|counter-debounce|bad_debounce|--negative"
      "detect.initialization|initialization|bad_initializer|--negative"
      "detect.reference-unknown|unknown-reference|unknown_reference|--negative")
    string(REPLACE "|" ";" _p "${_spec}")
    list(GET _p 0 _n)
    list(GET _p 1 _sc)
    list(GET _p 2 _m)
    list(GET _p 3 _neg)
    add_test(NAME vhdl.${_n} COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_TOOL}" qualify
      --case "${_sc}" --model "${_m}" --build "${CMAKE_BINARY_DIR}" --output "${CMAKE_BINARY_DIR}/vhdl_qualification" ${_neg})
    set_tests_properties(vhdl.${_n} PROPERTIES TIMEOUT 45)
  endforeach()
  add_test(NAME vhdl.diagnostics COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/vhdl_diagnostics.py" --output "${CMAKE_BINARY_DIR}/vhdl_qualification/diagnostics")
  add_test(NAME vhdl.comparator-rules COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/vhdl_compare_tests.py")
  add_test(NAME vhdl.contention COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_TOOL}" contention --build "${CMAKE_BINARY_DIR}" --output "${CMAKE_BINARY_DIR}/vhdl_qualification")
  set_tests_properties(vhdl.diagnostics vhdl.contention PROPERTIES TIMEOUT 20)
  set_tests_properties(vhdl.comparator-rules PROPERTIES TIMEOUT 10)
  vzlab_add_py_cases(PREFIX vhdl.hardening. SCRIPT tests/vhdl_hardening_tests.py FLAG --group TIMEOUT 60 CASES lifecycle provenance timing)
endif()
