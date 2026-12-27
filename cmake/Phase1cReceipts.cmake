file(GLOB_RECURSE phase1c_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*" "${CMAKE_SOURCE_DIR}/apps/*"
  "${CMAKE_SOURCE_DIR}/include/*" "${CMAKE_SOURCE_DIR}/tests/*.cpp" "${CMAKE_SOURCE_DIR}/tests/*.hpp"
  "${CMAKE_SOURCE_DIR}/tests/*.py" "${CMAKE_SOURCE_DIR}/tools/*.py" "${CMAKE_SOURCE_DIR}/scripts/*.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${phase1c_sources}
  "${CMAKE_SOURCE_DIR}/tools/phase1c_provenance.py" "${CMAKE_SOURCE_DIR}/desktop-dependencies.lock.json")
set(_phase1c_targets)
set(_phase1c_target_args)
foreach(target vzlab-plsim vzlabctl vzlab_bench_native vzlab_bench_broken vzlab-bench vzlab-bench-3d)
  if(TARGET ${target})
    list(APPEND _phase1c_targets ${target})
    list(APPEND _phase1c_target_args --target "${target}")
  endif()
endforeach()
if(_phase1c_targets)
  string(TOUPPER "${CMAKE_BUILD_TYPE}" build_upper)
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase1c_provenance.py" inputs-batch
    --build "${CMAKE_BINARY_DIR}" ${_phase1c_target_args} --compiler "${CMAKE_CXX_COMPILER}"
    --setting "build_type=${CMAKE_BUILD_TYPE}" --setting "ubsan=${VZLAB_UBSAN}" --setting "bench=${VZLAB_BENCH}"
    --setting "arm=${VZLAB_ARM}"
    --setting "linux=${VZLAB_LINUX}"
    --setting "cxx_flags=${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${build_upper}}"
    --setting "executable_link_flags=${CMAKE_EXE_LINKER_FLAGS} ${CMAKE_EXE_LINKER_FLAGS_${build_upper}}"
    --setting "module_link_flags=${CMAKE_MODULE_LINKER_FLAGS} ${CMAKE_MODULE_LINKER_FLAGS_${build_upper}}"
    RESULT_VARIABLE status ERROR_VARIABLE error)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "Phase 1C receipt batch failed: ${error}")
  endif()
  foreach(target IN LISTS _phase1c_targets)
    target_sources(${target} PRIVATE "${CMAKE_BINARY_DIR}/phase1c_receipts/${target}/identity.cpp")
    add_custom_command(TARGET ${target} POST_BUILD COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase1c_provenance.py"
      seal --build "${CMAKE_BINARY_DIR}" --target "${target}" VERBATIM)
  endforeach()
endif()
if(BUILD_TESTING)
  add_test(NAME ipc.build-provenance COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase1c_provenance.py" verify --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(ipc.build-provenance PROPERTIES TIMEOUT 30)
endif()
