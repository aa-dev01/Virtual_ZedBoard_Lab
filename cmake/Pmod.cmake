if(BUILD_TESTING)
  add_executable(vzlab-pmod-mux-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/pmod/test_pmod_mux.cpp")
  if(COMMAND vzlab_library)
    vzlab_library(vzlab-pmod-mux-tests)
  else()
    target_include_directories(vzlab-pmod-mux-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_compile_options(vzlab-pmod-mux-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(vzlab-pmod-mux-tests PRIVATE vzlab_sim vzlab_trace vzlab_ipc vzlab_common)
  foreach(case
      mux-net-mapping
      mux-four-state-resolution
      mux-fault-injection
      mux-analyzer-capture)
    add_test(NAME pmod.${case} COMMAND vzlab-pmod-mux-tests ${case})
    set_tests_properties(pmod.${case} PROPERTIES TIMEOUT 10)
  endforeach()
endif()
