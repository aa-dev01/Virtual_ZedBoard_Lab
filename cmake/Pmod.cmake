add_library(vzlab_pmod_oled MODULE "${CMAKE_CURRENT_LIST_DIR}/../plugins/pmod_oled/oled.c")
target_link_libraries(vzlab_pmod_oled PRIVATE vzlab_plugin_api)
set_target_properties(vzlab_pmod_oled PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON
  C_EXTENSIONS OFF
  C_VISIBILITY_PRESET hidden
  PREFIX "")
target_compile_options(vzlab_pmod_oled PRIVATE -pedantic-errors -Wall -Wextra -Werror -fvisibility=hidden)
target_link_options(vzlab_pmod_oled PRIVATE "LINKER:--version-script=${CMAKE_SOURCE_DIR}/src/plugin/exports.map")
set_property(TARGET vzlab_pmod_oled APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/src/plugin/exports.map")

add_library(vzlab_pmod_acl MODULE "${CMAKE_CURRENT_LIST_DIR}/../plugins/pmod_acl/acl.c")
target_link_libraries(vzlab_pmod_acl PRIVATE vzlab_plugin_api m)
set_target_properties(vzlab_pmod_acl PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON
  C_EXTENSIONS OFF
  C_VISIBILITY_PRESET hidden
  PREFIX "")
target_compile_options(vzlab_pmod_acl PRIVATE -pedantic-errors -Wall -Wextra -Werror -fvisibility=hidden)
target_link_options(vzlab_pmod_acl PRIVATE "LINKER:--version-script=${CMAKE_SOURCE_DIR}/src/plugin/exports.map")
set_property(TARGET vzlab_pmod_acl APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/src/plugin/exports.map")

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

  add_executable(vzlab-pmod-oled-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/pmod/test_pmod_oled.cpp")
  if(COMMAND vzlab_library)
    vzlab_library(vzlab-pmod-oled-tests)
  else()
    target_include_directories(vzlab-pmod-oled-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_compile_options(vzlab-pmod-oled-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(vzlab-pmod-oled-tests PRIVATE vzlab_sim vzlab_trace vzlab_ipc vzlab_common ${CMAKE_DL_LIBS})
  add_dependencies(vzlab-pmod-oled-tests vzlab_pmod_oled)
  foreach(case
      oled-spi-commands
      oled-gddram-page-mode
      oled-gddram-horiz-vert
      oled-power-sequence
      oled-plugin-abi-isolation)
    add_test(NAME pmod.${case} COMMAND vzlab-pmod-oled-tests --plugin $<TARGET_FILE:vzlab_pmod_oled> --case ${case})
    set_tests_properties(pmod.${case} PROPERTIES TIMEOUT 10)
  endforeach()

  add_executable(vzlab-pmod-acl-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/pmod/test_pmod_acl.cpp")
  if(COMMAND vzlab_library)
    vzlab_library(vzlab-pmod-acl-tests)
  else()
    target_include_directories(vzlab-pmod-acl-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_compile_options(vzlab-pmod-acl-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(vzlab-pmod-acl-tests PRIVATE vzlab_sim vzlab_trace vzlab_ipc vzlab_common ${CMAKE_DL_LIBS})
  add_dependencies(vzlab-pmod-acl-tests vzlab_pmod_acl)
  foreach(case
      acl-spi-mode3-devid
      acl-i2c-access
      acl-kinematics-scale
      acl-tap-freefall-irq
      acl-fifo-modes)
    add_test(NAME pmod.${case} COMMAND vzlab-pmod-acl-tests --plugin $<TARGET_FILE:vzlab_pmod_acl> --case ${case})
    set_tests_properties(pmod.${case} PROPERTIES TIMEOUT 10)
  endforeach()

  add_executable(vzlab-pmod-widget-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/pmod/test_pmod_widgets.cpp")
  if(COMMAND vzlab_library)
    vzlab_library(vzlab-pmod-widget-tests)
  else()
    target_include_directories(vzlab-pmod-widget-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_compile_options(vzlab-pmod-widget-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(vzlab-pmod-widget-tests PRIVATE vzlab_common vzlab_plugin_api)
  add_test(NAME bench.pmod-widgets COMMAND vzlab-pmod-widget-tests)
  set_tests_properties(bench.pmod-widgets PROPERTIES TIMEOUT 10)
endif()
