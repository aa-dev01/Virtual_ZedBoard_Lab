# Compiled paths describe the selected build, rather than launcher path guesses.
target_compile_definitions(vzlabctl PRIVATE VZLAB_LAUNCH_SOURCE="${CMAKE_SOURCE_DIR}" VZLAB_LAUNCH_BUILD="${CMAKE_BINARY_DIR}"
  VZLAB_LAUNCH_ROM="$<TARGET_FILE:vzlab_device_rom>" VZLAB_LAUNCH_OD="$<TARGET_FILE:vzlab_device_open_drain>")
if(TARGET vzlab-bench)
  target_compile_definitions(vzlabctl PRIVATE VZLAB_LAUNCH_BENCH="$<TARGET_FILE:vzlab-bench>")
endif()
if(TARGET vzlab-bench-3d)
  target_compile_definitions(vzlabctl PRIVATE VZLAB_LAUNCH_BENCH3D="$<TARGET_FILE:vzlab-bench-3d>")
endif()
if(BUILD_TESTING)
  add_executable(vzlab-installed-path-tests tests/launch/installed_path.cpp)
  vzlab_library(vzlab-installed-path-tests)
  add_test(NAME launch.installed-path COMMAND vzlab-installed-path-tests)
  add_test(NAME launch.download-start-script COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/launch/start_script.py")
  set_tests_properties(launch.installed-path launch.download-start-script PROPERTIES TIMEOUT 20)
  vzlab_add_py_cases(PREFIX launch. SCRIPT tests/launch/lifecycle.py TIMEOUT 50 CASES
    preflight bench-selection lifecycle timed-loss status-trust supervisor-loss peer-loss ownership
    cancel partial-start parent-death logs report-identity command-timeout display-diagnostics spawn-rollback pidfd-cleanup report-io)
  if(TEST launch.bench-selection)
    set_tests_properties(launch.bench-selection PROPERTIES ENVIRONMENT "VZLAB_EXPECT_BENCH=$<BOOL:${VZLAB_BENCH}>")
  endif()
endif()
