file(GLOB_RECURSE plugin_bound_inputs CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/include/*.h" "${CMAKE_SOURCE_DIR}/plugins/*.c" "${CMAKE_SOURCE_DIR}/tests/plugins/*.c" "${CMAKE_SOURCE_DIR}/tests/plugins/*.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${plugin_bound_inputs}
  "${CMAKE_SOURCE_DIR}/tools/plugin_provenance.py" "${CMAKE_SOURCE_DIR}/tools/vhdl_provenance.py")

set(_plugin_specs
  "vzlab_device_rom|plugins/rom/rom.c|"
  "vzlab_device_open_drain|plugins/open_drain/open_drain.c|")
if(BUILD_TESTING)
  list(APPEND _plugin_specs
    "vzlab_device_probe|tests/plugins/probe.c|"
    "vzlab_device_timer_pool|tests/plugins/timer_pool.c|"
    "vzlab_probe_prefix|tests/plugins/probe.c|PROBE_PREFIX=1"
    "vzlab_device_bad_rom|plugins/rom/rom.c|VZLAB_BAD_ROM=1"
    "vzlab_device_bad_od|plugins/open_drain/open_drain.c|VZLAB_STUCK_LOW=1")
  foreach(_k RANGE 0 5)
    list(APPEND _plugin_specs "vzlab_bad_abi_${_k}|tests/plugins/bad_abi.c|BAD_KIND=${_k}")
  endforeach()
endif()

set(_plugin_item_args)
foreach(_spec IN LISTS _plugin_specs)
  list(APPEND _plugin_item_args --item "${_spec}")
endforeach()
string(TOUPPER "${CMAKE_BUILD_TYPE}" build_upper)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/plugin_provenance.py" inputs-batch
  --build "${CMAKE_BINARY_DIR}" --compiler "${CMAKE_C_COMPILER}" ${_plugin_item_args}
  --setting "build_type=${CMAKE_BUILD_TYPE}" --setting "c_flags=${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${build_upper}}"
  --setting "ubsan=${VZLAB_UBSAN}" --setting "c_standard=11"
  --setting "module_link_flags=${CMAKE_MODULE_LINKER_FLAGS} ${CMAKE_MODULE_LINKER_FLAGS_${build_upper}}"
  RESULT_VARIABLE receipt_status ERROR_VARIABLE receipt_error)
if(NOT receipt_status EQUAL 0)
  message(FATAL_ERROR "Plugin receipt batch failed: ${receipt_error}")
endif()

foreach(_spec IN LISTS _plugin_specs)
  string(REPLACE "|" ";" _p "${_spec}")
  list(GET _p 0 _target)
  list(GET _p 1 _source)
  list(GET _p 2 _defs)
  add_library(${_target} MODULE "${_source}" "${CMAKE_BINARY_DIR}/public_plugins/${_target}/build-identity.c")
  target_link_libraries(${_target} PRIVATE vzlab_plugin_api)
  set_target_properties(${_target} PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden C_EXTENSIONS OFF)
  target_compile_options(${_target} PRIVATE -Wall -Wextra -Wpedantic -Werror -pedantic-errors)
  if(_defs)
    target_compile_definitions(${_target} PRIVATE ${_defs})
  endif()
  target_link_options(${_target} PRIVATE "LINKER:--version-script=${CMAKE_SOURCE_DIR}/src/plugin/exports.map")
  set_property(TARGET ${_target} APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/src/plugin/exports.map")
  add_custom_command(TARGET ${_target} POST_BUILD COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_SOURCE_DIR}/tools/plugin_provenance.py" seal --target "${_target}" --build "${CMAKE_BINARY_DIR}" VERBATIM)
endforeach()

add_executable(vzlab-device-demo apps/plsim/plugin_demo.cpp)
vzlab_library(vzlab-device-demo)
target_link_libraries(vzlab-device-demo PRIVATE vzlab_sim)
add_dependencies(vzlab-device-demo vzlab_semantic_model vzlab_device_rom vzlab_device_open_drain)

if(BUILD_TESTING)
  add_executable(vzlab-plugin-tests tests/plugin_tests.cpp)
  vzlab_library(vzlab-plugin-tests)
  target_include_directories(vzlab-plugin-tests PRIVATE "${CMAKE_SOURCE_DIR}/tests")
  target_link_libraries(vzlab-plugin-tests PRIVATE vzlab_sim)
  add_dependencies(vzlab-plugin-tests vzlab_semantic_model vzlab_device_rom vzlab_device_open_drain vzlab_device_probe vzlab_device_timer_pool)
  foreach(_case loader negotiation create-failure rollback handles owner owner-thread cold feedback feedback.devices-first open-drain pause
      stale-events dispatch-failure fail-reset fail-start stop-failure unknown released contention oscillate
      batch reads capacity timer-limit publication-limit timers postedge dynamic-timer dynamic-zero
      timer-retirement timer-retirement-zero timer-retirement-full)
    add_test(NAME plugin.${_case} COMMAND vzlab-plugin-tests ${_case} $<TARGET_FILE:vzlab_semantic_model>
      $<TARGET_FILE:vzlab_device_rom> $<TARGET_FILE:vzlab_device_open_drain> $<TARGET_FILE:vzlab_device_probe> "${CMAKE_BINARY_DIR}")
    set_tests_properties(plugin.${_case} PROPERTIES TIMEOUT 15)
  endforeach()
  add_test(NAME plugin.detect.bad-rom COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/verify.py" reject
    --contains "ASSERT plugin ROM" -- $<TARGET_FILE:vzlab-plugin-tests> feedback $<TARGET_FILE:vzlab_semantic_model>
    $<TARGET_FILE:vzlab_device_bad_rom> $<TARGET_FILE:vzlab_device_open_drain> $<TARGET_FILE:vzlab_device_probe> "${CMAKE_BINARY_DIR}" "${CMAKE_BINARY_DIR}/plugin-traces-bad-rom")
  add_test(NAME plugin.detect.bad-od COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/verify.py" reject
    --contains "ASSERT plugin release" -- $<TARGET_FILE:vzlab-plugin-tests> open-drain $<TARGET_FILE:vzlab_semantic_model>
    $<TARGET_FILE:vzlab_device_rom> $<TARGET_FILE:vzlab_device_bad_od> $<TARGET_FILE:vzlab_device_probe> "${CMAKE_BINARY_DIR}" "${CMAKE_BINARY_DIR}/plugin-traces-bad-od")
  set_tests_properties(plugin.detect.bad-rom plugin.detect.bad-od PROPERTIES TIMEOUT 20)
  add_test(NAME plugin.symbols-and-order COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/plugin_boundary.py" symbols --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(plugin.symbols-and-order PROPERTIES DEPENDS "plugin.feedback;plugin.feedback.devices-first" TIMEOUT 15)
  add_test(NAME plugin.external-c11 COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/plugin_boundary.py" external --build "${CMAKE_BINARY_DIR}" --compiler "${CMAKE_C_COMPILER}" --ubsan "${VZLAB_UBSAN}")
  set_tests_properties(plugin.external-c11 PROPERTIES TIMEOUT 45)
  add_test(NAME plugin.provenance COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/plugin_boundary.py" provenance --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(plugin.provenance PROPERTIES TIMEOUT 20)
  add_executable(vzlab-abi-c tests/plugins/abi_c.c)
  target_link_libraries(vzlab-abi-c PRIVATE vzlab_plugin_api)
  set_target_properties(vzlab-abi-c PROPERTIES C_EXTENSIONS OFF)
  target_compile_options(vzlab-abi-c PRIVATE -Wall -Wextra -Wpedantic -Werror -pedantic-errors)
  add_executable(vzlab-abi-cpp tests/plugins/abi_cpp.cpp)
  target_link_libraries(vzlab-abi-cpp PRIVATE vzlab_plugin_api)
  target_compile_options(vzlab-abi-cpp PRIVATE -Wall -Wextra -Wpedantic -Werror -pedantic-errors)
  add_test(NAME plugin.abi-c11 COMMAND vzlab-abi-c)
  add_test(NAME plugin.abi-cxx20 COMMAND vzlab-abi-cpp)
  add_test(NAME plugin.demo COMMAND vzlab-device-demo $<TARGET_FILE:vzlab_semantic_model> $<TARGET_FILE:vzlab_device_rom> $<TARGET_FILE:vzlab_device_open_drain> "${CMAKE_BINARY_DIR}/device-demo.csv")
  set_tests_properties(plugin.abi-c11 plugin.abi-cxx20 plugin.demo PROPERTIES TIMEOUT 10)
endif()
