if(BUILD_TESTING)
  set(phase_provenance "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/phase_provenance.py")
  foreach(phase 4 6 7)
    add_test(NAME phase${phase}.source-integrity COMMAND ${phase_provenance} verify-sources ${phase})
    add_test(NAME phase${phase}.retained-evidence COMMAND ${phase_provenance} verify-retained ${phase})
    set_tests_properties(phase${phase}.source-integrity phase${phase}.retained-evidence PROPERTIES TIMEOUT 10)
    add_custom_target(test_phase${phase}_provenance
      COMMAND ${phase_provenance} verify-sources ${phase}
      COMMAND ${phase_provenance} verify-retained ${phase}
      WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
      COMMENT "Verifying Phase ${phase} source-integrity and retained-sha256 manifests"
      VERBATIM)
  endforeach()
endif()
