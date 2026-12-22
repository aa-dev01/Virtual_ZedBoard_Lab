set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/designs/bench/native_bench.vhd" "${CMAKE_SOURCE_DIR}/designs/bench/contracts.json" "${CMAKE_SOURCE_DIR}/tools/bench_model.py")
foreach(variant native broken)
  set(extra)
  if(variant STREQUAL "broken")
    set(extra --broken)
  endif()
  set(directory "${CMAKE_BINARY_DIR}/bench_generated/${variant}")
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_model.py"
    --output "${directory}" ${extra} RESULT_VARIABLE status ERROR_VARIABLE error)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "Native bench synthesis failed: ${error}")
  endif()
  set(target vzlab_bench_${variant})
  add_library(${target} MODULE src/model/fixture.cpp)
  target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/src")
  set_target_properties(${target} PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON PREFIX "")
  target_compile_definitions(${target} PRIVATE VZLAB_MODEL_HEADER="Vbench_${variant}.h" VZLAB_MODEL_CLASS=Vbench_${variant}
    VZLAB_BENCH_MODEL=1 VZLAB_MODEL_IDENTITY="native_bench/ghdl-6.0.0/verilator-5.052/private-v2")
  target_link_options(${target} PRIVATE "LINKER:--version-script=${CMAKE_SOURCE_DIR}/src/model/exports.map")
  verilate(${target} SOURCES "${directory}/model.v" PREFIX Vbench_${variant} TOP_MODULE native_bench
    VERILATOR_ARGS --assert --threads 1 --x-assign unique --x-initial unique -Wall -Wno-DECLFILENAME
      -Wno-UNUSEDSIGNAL -Wno-SYNCASYNCNET -Wno-PINCONNECTEMPTY)
endforeach()
if(TARGET vzlab-batch-tests)
  add_dependencies(vzlab-batch-tests vzlab_bench_native)
  add_test(NAME batch.native-bench COMMAND vzlab-batch-tests $<TARGET_FILE:vzlab_bench_native>
    $<TARGET_FILE:vzlab_device_rom> $<TARGET_FILE:vzlab_device_open_drain>)
  set_tests_properties(batch.native-bench PROPERTIES TIMEOUT 60)
endif()
