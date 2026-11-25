if(BUILD_TESTING)
  add_test(NAME phase6.source-integrity
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase6_provenance.py" verify-sources)
  set_tests_properties(phase6.source-integrity PROPERTIES TIMEOUT 10)

  add_test(NAME phase6.retained-evidence
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase6_provenance.py" verify-retained)
  set_tests_properties(phase6.retained-evidence PROPERTIES TIMEOUT 10)

  add_custom_target(test_phase6_provenance
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase6_provenance.py" verify-sources
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase6_provenance.py" verify-retained
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Verifying Phase 6 source-integrity and retained-sha256 manifests"
    VERBATIM)
endif()
