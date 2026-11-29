if(BUILD_TESTING)
  add_test(NAME user_fw.validate-errors
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_firmware/test_user_firmware.py"
      --case validate-errors --build "${CMAKE_BINARY_DIR}")
  set_tests_properties(user_fw.validate-errors PROPERTIES TIMEOUT 60)

  if(VZLAB_ARM)
    add_test(NAME user_fw.bare-c-and-elf
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_firmware/test_user_firmware.py"
        --case bare-c-and-elf --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_fw.bare-c-and-elf PROPERTIES TIMEOUT 120)

    add_test(NAME user_fw.bare-custom-rtl
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_firmware/test_user_firmware.py"
        --case bare-custom-rtl --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_fw.bare-custom-rtl PROPERTIES TIMEOUT 150)
  endif()

  if(VZLAB_LINUX)
    add_test(NAME user_fw.linux-app-c
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_firmware/test_user_firmware.py"
        --case linux-app-c --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_fw.linux-app-c PROPERTIES TIMEOUT 240)

    add_test(NAME user_fw.linux-app-custom-rtl
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/user_firmware/test_user_firmware.py"
        --case linux-app-custom-rtl --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(user_fw.linux-app-custom-rtl PROPERTIES TIMEOUT 240)
  endif()
endif()
