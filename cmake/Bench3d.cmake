if(BUILD_TESTING)
  add_executable(vzlab-bench3d-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/bench3d/test_bench3d_headless.cpp")
  vzlab_library(vzlab-bench3d-tests)
  target_link_libraries(vzlab-bench3d-tests PRIVATE vzlab_ipc vzlab_trace vzlab_common)
  foreach(case
      board-model
      meshgen-golden
      silkscreen-golden
      scene-picking
      workbench-layout)
    add_test(NAME bench3d.${case} COMMAND vzlab-bench3d-tests --case ${case})
    set_tests_properties(bench3d.${case} PROPERTIES TIMEOUT 15)
  endforeach()
endif()

if(VZLAB_BENCH)
  add_library(vzlab_bench_3d_gl STATIC
    "${CMAKE_CURRENT_LIST_DIR}/../src/bench/3d/gl_renderer.cpp")
  vzlab_library(vzlab_bench_3d_gl)
  target_link_libraries(vzlab_bench_3d_gl PUBLIC SDL3::SDL3 OpenGL::GL vzlab_common)

  add_executable(vzlab-bench-3d "${CMAKE_CURRENT_LIST_DIR}/../apps/bench3d/main.cpp")
  vzlab_library(vzlab-bench-3d)
  target_link_libraries(vzlab-bench-3d PRIVATE
    vzlab_ipc
    vzlab_imgui
    vzlab_trace
    vzlab_plugin_api
    vzlab_bench_3d_gl
    vzlab_common)

  if(BUILD_TESTING)
    add_test(NAME bench3d.process-link-boundary
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/bench3d/check_boundary.py"
        --bin $<TARGET_FILE:vzlab-bench-3d>)
    set_tests_properties(bench3d.process-link-boundary PROPERTIES TIMEOUT 10)

    add_test(NAME bench3d.gl-smoke-llvmpipe
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/bench3d/gl_smoke.py"
        --bin $<TARGET_FILE:vzlab-bench-3d>
        --out "${CMAKE_BINARY_DIR}/bench3d-smoke")
    set_tests_properties(bench3d.gl-smoke-llvmpipe PROPERTIES TIMEOUT 30)
  endif()
endif()
