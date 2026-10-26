# Compiled paths describe the selected build, rather than launcher path guesses.
target_compile_definitions(vzlabctl PRIVATE VZLAB_LAUNCH_SOURCE="${CMAKE_SOURCE_DIR}" VZLAB_LAUNCH_BUILD="${CMAKE_BINARY_DIR}"
 VZLAB_LAUNCH_ROM="$<TARGET_FILE:vzlab_device_rom>" VZLAB_LAUNCH_OD="$<TARGET_FILE:vzlab_device_open_drain>")
if(TARGET vzlab-bench)
 target_compile_definitions(vzlabctl PRIVATE VZLAB_LAUNCH_BENCH="$<TARGET_FILE:vzlab-bench>")
endif()
if(BUILD_TESTING)
 foreach(case preflight lifecycle supervisor-loss peer-loss ownership cancel partial-start parent-death logs report-identity command-timeout display-diagnostics spawn-rollback pidfd-cleanup report-io)
  add_test(NAME launch.${case} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/launch/lifecycle.py" --build "${CMAKE_BINARY_DIR}" --case ${case})
  set_tests_properties(launch.${case} PROPERTIES TIMEOUT 50)
 endforeach()
endif()
