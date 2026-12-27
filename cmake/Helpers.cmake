# Shared CMake helpers for test registration, verilated modules, and provenance targets.

function(vzlab_add_tests)
  cmake_parse_arguments(ARG "" "PREFIX;TIMEOUT;FLAG" "COMMAND;CASES;EXTRA_ARGS;EXTRA_PROPS" ${ARGN})
  foreach(_c IN LISTS ARG_CASES)
    set(_cmd ${ARG_COMMAND})
    if(ARG_FLAG)
      list(APPEND _cmd ${ARG_FLAG})
    endif()
    list(APPEND _cmd ${_c} ${ARG_EXTRA_ARGS})
    add_test(NAME "${ARG_PREFIX}${_c}" COMMAND ${_cmd})
    set_tests_properties("${ARG_PREFIX}${_c}" PROPERTIES TIMEOUT ${ARG_TIMEOUT} ${ARG_EXTRA_PROPS})
  endforeach()
endfunction()

function(vzlab_add_py_cases)
  cmake_parse_arguments(ARG "" "PREFIX;SCRIPT;TIMEOUT;FLAG" "CASES;EXTRA_ARGS;EXTRA_PROPS" ${ARGN})
  if(NOT ARG_FLAG)
    set(ARG_FLAG --case)
  endif()
  vzlab_add_tests(PREFIX "${ARG_PREFIX}" TIMEOUT ${ARG_TIMEOUT} FLAG "${ARG_FLAG}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/${ARG_SCRIPT}" --build "${CMAKE_BINARY_DIR}"
    CASES ${ARG_CASES} EXTRA_ARGS ${ARG_EXTRA_ARGS} EXTRA_PROPS ${ARG_EXTRA_PROPS})
endfunction()

function(vzlab_add_phase_provenance phase label)
  if(BUILD_TESTING)
    set(_tool "${CMAKE_SOURCE_DIR}/tools/phase${phase}_provenance.py")
    add_test(NAME phase${phase}.source-integrity COMMAND "${Python3_EXECUTABLE}" "${_tool}" verify-sources)
    add_test(NAME phase${phase}.retained-evidence COMMAND "${Python3_EXECUTABLE}" "${_tool}" verify-retained)
    set_tests_properties(phase${phase}.source-integrity phase${phase}.retained-evidence PROPERTIES TIMEOUT 10)
    add_custom_target(test_phase${phase}_provenance
      COMMAND "${Python3_EXECUTABLE}" "${_tool}" verify-sources
      COMMAND "${Python3_EXECUTABLE}" "${_tool}" verify-retained
      WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
      COMMENT "Verifying ${label} source-integrity and retained-sha256 manifests" VERBATIM)
  endif()
endfunction()

function(vzlab_verilated_module)
  cmake_parse_arguments(ARG "" "TARGET;SOURCE;VERILOG;PREFIX;TOP;EXPORTS" "DEFS;EXTRA_ARGS" ${ARGN})
  add_library(${ARG_TARGET} MODULE "${ARG_SOURCE}")
  target_include_directories(${ARG_TARGET} PRIVATE "${CMAKE_SOURCE_DIR}/src")
  set_target_properties(${ARG_TARGET} PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON PREFIX "")
  if(ARG_DEFS)
    target_compile_definitions(${ARG_TARGET} PRIVATE ${ARG_DEFS})
  endif()
  target_link_options(${ARG_TARGET} PRIVATE "LINKER:--version-script=${CMAKE_SOURCE_DIR}/${ARG_EXPORTS}")
  set_property(TARGET ${ARG_TARGET} APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/${ARG_EXPORTS}")
  verilate(${ARG_TARGET} SOURCES "${ARG_VERILOG}" PREFIX ${ARG_PREFIX} TOP_MODULE ${ARG_TOP}
    VERILATOR_ARGS --assert --threads 1 --x-assign unique --x-initial unique -Wall -Wno-DECLFILENAME -Wno-UNUSEDSIGNAL ${ARG_EXTRA_ARGS})
endfunction()

function(vzlab_gen_provenance)
  cmake_parse_arguments(ARG "" "DOMAIN;TIMEOUT" "TARGETS;DEPS;SETTINGS" ${ARGN})
  if(NOT ARG_TIMEOUT)
    set(ARG_TIMEOUT 60)
  endif()
  set(_sargs)
  foreach(_s IN LISTS ARG_SETTINGS)
    list(APPEND _sargs --setting "${_s}")
  endforeach()
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py"
    provenance "${ARG_DOMAIN}" inputs --build "${CMAKE_BINARY_DIR}" ${_sargs} COMMAND_ERROR_IS_FATAL ANY)
  set(_targets ${ARG_TARGETS})
  if(TARGET vzlab-bench)
    list(APPEND _targets vzlab-bench)
  endif()
  foreach(_t IN LISTS _targets)
    target_sources(${_t} PRIVATE "${CMAKE_BINARY_DIR}/${ARG_DOMAIN}_receipts/identity.cpp")
  endforeach()
  add_custom_target(vzlab-${ARG_DOMAIN}-provenance ALL
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" provenance "${ARG_DOMAIN}" seal --build "${CMAKE_BINARY_DIR}"
    DEPENDS ${_targets} ${ARG_DEPS} VERBATIM)
  if(BUILD_TESTING)
    add_test(NAME ${ARG_DOMAIN}.build-provenance
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/_gen_common.py" provenance "${ARG_DOMAIN}" verify --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(${ARG_DOMAIN}.build-provenance PROPERTIES TIMEOUT ${ARG_TIMEOUT})
  endif()
endfunction()
