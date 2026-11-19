if(BUILD_TESTING)
  add_test(NAME phase4.source-integrity
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase4_provenance.py" verify-sources)
  set_tests_properties(phase4.source-integrity PROPERTIES TIMEOUT 10)

  add_test(NAME phase4.retained-evidence
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase4_provenance.py" verify-retained)
  set_tests_properties(phase4.retained-evidence PROPERTIES TIMEOUT 10)

  add_custom_target(test_phase4_provenance
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase4_provenance.py" verify-sources
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase4_provenance.py" verify-retained
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Verifying Phase 4/5 source-integrity and retained-sha256 manifests"
    VERBATIM)
endif()
