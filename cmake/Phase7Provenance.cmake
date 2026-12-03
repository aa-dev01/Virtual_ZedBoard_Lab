if(BUILD_TESTING)
  add_test(NAME phase7.source-integrity
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase7_provenance.py" verify-sources)
  set_tests_properties(phase7.source-integrity PROPERTIES TIMEOUT 10)

  add_test(NAME phase7.retained-evidence
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase7_provenance.py" verify-retained)
  set_tests_properties(phase7.retained-evidence PROPERTIES TIMEOUT 10)

  add_custom_target(test_phase7_provenance
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase7_provenance.py" verify-sources
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase7_provenance.py" verify-retained
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Verifying Phase 7 source-integrity and retained-sha256 manifests"
    VERBATIM)
endif()
