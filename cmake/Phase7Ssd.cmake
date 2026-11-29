add_library(vzlab_pmod_ssd MODULE "${CMAKE_CURRENT_LIST_DIR}/../plugins/pmod_ssd/ssd.c")
target_link_libraries(vzlab_pmod_ssd PRIVATE vzlab_plugin_api m)
set_target_properties(vzlab_pmod_ssd PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON
  C_EXTENSIONS OFF
  C_VISIBILITY_PRESET hidden
  PREFIX "")
target_compile_options(vzlab_pmod_ssd PRIVATE -pedantic-errors -Wall -Wextra -Werror -fvisibility=hidden)
target_link_options(vzlab_pmod_ssd PRIVATE "LINKER:--version-script=${CMAKE_SOURCE_DIR}/src/plugin/exports.map")
set_property(TARGET vzlab_pmod_ssd APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/src/plugin/exports.map")

if(BUILD_TESTING)
  add_test(NAME pmod_ssd.symbols
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/../tests/pmod_ssd/check_symbols.py"
      --plugin $<TARGET_FILE:vzlab_pmod_ssd>)
  set_tests_properties(pmod_ssd.symbols PROPERTIES TIMEOUT 10)

  add_executable(vzlab-pmod-ssd-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/pmod_ssd/test_pmod_ssd.cpp")
  if(COMMAND vzlab_library)
    vzlab_library(vzlab-pmod-ssd-tests)
  else()
    target_include_directories(vzlab-pmod-ssd-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_compile_options(vzlab-pmod-ssd-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(vzlab-pmod-ssd-tests PRIVATE vzlab_sim vzlab_trace vzlab_ipc vzlab_common ${CMAKE_DL_LIBS})
  add_dependencies(vzlab-pmod-ssd-tests vzlab_pmod_ssd)
  foreach(case
      static-digits
      pov-mux
      pov-decay-timer)
    add_test(NAME pmod_ssd.${case}
      COMMAND vzlab-pmod-ssd-tests --plugin $<TARGET_FILE:vzlab_pmod_ssd> --case ${case})
    set_tests_properties(pmod_ssd.${case} PROPERTIES TIMEOUT 10)
  endforeach()
endif()
