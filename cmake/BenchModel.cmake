set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/designs/bench/native_bench.vhd" "${CMAKE_SOURCE_DIR}/designs/bench/contracts.json" "${CMAKE_SOURCE_DIR}/tools/bench_model.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/bench_model.py"
  --output-root "${CMAKE_BINARY_DIR}/bench_generated" --variants native broken
  RESULT_VARIABLE status ERROR_VARIABLE error)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "Native bench synthesis failed: ${error}")
endif()
foreach(variant native broken)
  vzlab_verilated_module(TARGET vzlab_bench_${variant} SOURCE src/model/fixture.cpp
    VERILOG "${CMAKE_BINARY_DIR}/bench_generated/${variant}/model.v" PREFIX Vbench_${variant} TOP native_bench
    EXPORTS src/model/exports.map
    DEFS VZLAB_MODEL_HEADER="Vbench_${variant}.h" VZLAB_MODEL_CLASS=Vbench_${variant}
         VZLAB_BENCH_MODEL=1 VZLAB_MODEL_IDENTITY="native_bench/ghdl-6.0.0/verilator-5.052/private-v2"
    EXTRA_ARGS -Wno-SYNCASYNCNET -Wno-PINCONNECTEMPTY)
endforeach()
