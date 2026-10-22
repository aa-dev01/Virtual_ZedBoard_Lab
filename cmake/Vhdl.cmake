# GHDL export is an explicit local tool invocation, never a dependency download.
set(VZLAB_VHDL_TOOL "${CMAKE_SOURCE_DIR}/tools/vhdl.py")
set(VZLAB_VHDL_CONTRACTS "${CMAKE_SOURCE_DIR}/designs/vhdl/contracts.json")
set(VZLAB_VHDL_RECEIPTS "${CMAKE_SOURCE_DIR}/tools/vhdl_provenance.py")
file(READ "${VZLAB_VHDL_CONTRACTS}" vhdl_registry)
file(GLOB_RECURSE vhdl_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/designs/vhdl/*.vhd")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${vhdl_sources}
  "${VZLAB_VHDL_TOOL}" "${VZLAB_VHDL_RECEIPTS}" "${CMAKE_SOURCE_DIR}/tools/vhdl_attempt.py" "${VZLAB_VHDL_CONTRACTS}"
  "${CMAKE_SOURCE_DIR}/dependencies.lock.json" "${CMAKE_SOURCE_DIR}/src/model/fixture.cpp"
  "${CMAKE_SOURCE_DIR}/src/model/private_abi.h" "${CMAKE_SOURCE_DIR}/src/model/exports.map")
# Receipts include source/runtime inputs, generated C++, tool identities, build
# settings and the recipe. A changed receipt is compiled into the target before
# the post-link record connects that identity to the actual artifact bytes.
file(GLOB_RECURSE receipt_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.cpp"
  "${CMAKE_SOURCE_DIR}/src/*.hpp" "${CMAKE_SOURCE_DIR}/src/*.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${receipt_sources}
  "${CMAKE_SOURCE_DIR}/apps/plsim/vhdl_runner.cpp")
function(vhdl_receipt target model)
  string(TOUPPER "${CMAKE_BUILD_TYPE}" build_upper)
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_RECEIPTS}" inputs
    --model "${model}" --build "${CMAKE_BINARY_DIR}" --compiler "${CMAKE_CXX_COMPILER}"
    --verilator "${VERILATOR_BIN}"
    --setting "build_type=${CMAKE_BUILD_TYPE}" --setting "ubsan=${VZLAB_UBSAN}"
    --setting "cxx_flags=${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${build_upper}}"
    --setting "module_link_flags=${CMAKE_MODULE_LINKER_FLAGS} ${CMAKE_MODULE_LINKER_FLAGS_${build_upper}}"
    --setting "executable_link_flags=${CMAKE_EXE_LINKER_FLAGS} ${CMAKE_EXE_LINKER_FLAGS_${build_upper}}"
    --setting "cxx_standard=${CMAKE_CXX_STANDARD}" --setting "cmake=${CMAKE_VERSION}"
    --setting "generator=${CMAKE_GENERATOR}"
    RESULT_VARIABLE receipt_status OUTPUT_VARIABLE receipt_id ERROR_VARIABLE receipt_error
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT receipt_status EQUAL 0)
    message(FATAL_ERROR "Build receipt failed for ${model}: ${receipt_error}")
  endif()
  target_sources(${target} PRIVATE "${CMAKE_BINARY_DIR}/vhdl_generated/${model}/build-identity.cpp")
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_RECEIPTS}" seal --model "${model}" --build "${CMAKE_BINARY_DIR}"
    VERBATIM)
endfunction()
string(JSON vhdl_count LENGTH "${vhdl_registry}" models)
math(EXPR vhdl_last "${vhdl_count} - 1")
foreach(index RANGE 0 ${vhdl_last})
  string(JSON name MEMBER "${vhdl_registry}" models ${index})
  string(JSON top GET "${vhdl_registry}" models ${name} top)
  set(directory "${CMAKE_BINARY_DIR}/vhdl_generated/${name}")
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_TOOL}" prepare --model "${name}" --output "${directory}"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "GHDL ingestion failed for ${name}: ${output}\n${error}")
  endif()
  set(target vzlab_vhdl_${name})
  set(prefix Vhdl_${name})
  add_library(${target} MODULE src/model/fixture.cpp)
  target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/src")
  set_target_properties(${target} PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON PREFIX "")
  target_compile_definitions(${target} PRIVATE VZLAB_MODEL_HEADER="${prefix}.h" VZLAB_MODEL_CLASS=${prefix}
    VZLAB_MODEL_IDENTITY="${top}/ghdl-6.0.0/verilator-5.052/private-v2")
  target_link_options(${target} PRIVATE "LINKER:--version-script=${CMAKE_SOURCE_DIR}/src/model/exports.map")
  set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/src/model/exports.map")
  # GHDL's generated temporaries/file names are not source-style errors. The
  # fixture deliberately compares sync/async reset consumers of the same reset.
  verilate(${target} SOURCES "${directory}/model.v" PREFIX ${prefix} TOP_MODULE ${top}
    VERILATOR_ARGS --assert --threads 1 --x-assign unique --x-initial unique -Wall
      -Wno-DECLFILENAME -Wno-UNUSEDSIGNAL -Wno-SYNCASYNCNET -Wno-PINCONNECTEMPTY)
  vhdl_receipt(${target} ${name})
endforeach()

add_executable(vzlab-vhdl-runner apps/plsim/vhdl_runner.cpp)
vzlab_library(vzlab-vhdl-runner)
target_link_libraries(vzlab-vhdl-runner PRIVATE vzlab_sim)
vhdl_receipt(vzlab-vhdl-runner runner)
if(BUILD_TESTING)
  function(vhdl_case name scenario model)
    add_test(NAME vhdl.${name} COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_TOOL}" qualify
      --case "${scenario}" --model "${model}" --build "${CMAKE_BINARY_DIR}"
      --output "${CMAKE_BINARY_DIR}/vhdl_qualification" ${ARGN})
    set_tests_properties(vhdl.${name} PROPERTIES TIMEOUT 45)
  endfunction()
  vhdl_case(counter-debounce counter-debounce debounce)
  vhdl_case(initialization initialization initialization)
  vhdl_case(reset reset core)
  vhdl_case(feedback feedback core)
  vhdl_case(open-drain open-drain core)
  vhdl_case(detect.counter-step feedback bad_step --negative)
  vhdl_case(detect.combinational feedback bad_feedback --negative)
  vhdl_case(detect.open-drain open-drain bad_od --negative)
  vhdl_case(detect.reset reset bad_reset --negative)
  vhdl_case(detect.debounce counter-debounce bad_debounce --negative)
  vhdl_case(detect.initialization initialization bad_initializer --negative)
  vhdl_case(detect.reference-unknown unknown-reference unknown_reference --negative)
  add_test(NAME vhdl.diagnostics COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/vhdl_diagnostics.py"
    --output "${CMAKE_BINARY_DIR}/vhdl_qualification/diagnostics")
  set_tests_properties(vhdl.diagnostics PROPERTIES TIMEOUT 20)
  add_test(NAME vhdl.comparator-rules COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/vhdl_compare_tests.py")
  set_tests_properties(vhdl.comparator-rules PROPERTIES TIMEOUT 10)
  add_test(NAME vhdl.contention COMMAND "${Python3_EXECUTABLE}" "${VZLAB_VHDL_TOOL}" contention
    --build "${CMAKE_BINARY_DIR}" --output "${CMAKE_BINARY_DIR}/vhdl_qualification")
  set_tests_properties(vhdl.contention PROPERTIES TIMEOUT 20)
  foreach(group lifecycle provenance timing)
    add_test(NAME vhdl.hardening.${group} COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_SOURCE_DIR}/tests/vhdl_hardening_tests.py" --group "${group}" --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(vhdl.hardening.${group} PROPERTIES TIMEOUT 60)
  endforeach()
endif()
