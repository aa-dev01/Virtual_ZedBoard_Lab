add_library(vzlab_gem STATIC
  "${CMAKE_CURRENT_LIST_DIR}/../src/gem/cadence_gem.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../src/gem/tap_bridge.cpp")
if(COMMAND vzlab_library)
  vzlab_library(vzlab_gem)
else()
  target_include_directories(vzlab_gem PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src")
  target_compile_options(vzlab_gem PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
target_compile_features(vzlab_gem PUBLIC cxx_std_20)
target_link_libraries(vzlab_gem PUBLIC SystemC::systemc)

if(BUILD_TESTING)
  add_executable(vzlab-gem-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/gem/test_gem_regs.cpp")
  if(COMMAND vzlab_library)
    vzlab_library(vzlab-gem-tests)
  else()
    target_include_directories(vzlab-gem-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_compile_options(vzlab-gem-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(vzlab-gem-tests PRIVATE vzlab_gem)
  foreach(case
      regs-reset-rw
      regs-ier-idr-imr
      regs-w1c-status
      mdio-phy-id
      mdio-autoneg-link
      regs-invalid-access)
    add_test(NAME gem.${case} COMMAND vzlab-gem-tests --case ${case})
    set_tests_properties(gem.${case} PROPERTIES TIMEOUT 10)
  endforeach()

  add_executable(vzlab-gem-dma-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/gem/test_gem_dma.cpp")
  if(COMMAND vzlab_library)
    vzlab_library(vzlab-gem-dma-tests)
  else()
    target_include_directories(vzlab-gem-dma-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_compile_options(vzlab-gem-dma-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(vzlab-gem-dma-tests PRIVATE vzlab_gem)
  foreach(case
      dma-tx-single
      dma-tx-scatter-wrap
      dma-rx-single-flags
      dma-rx-buffna-drop
      dma-ddr-oob-hresp
      irq-assertion-clear
      dma-rx-multi-bd-split
      dma-tx-inflight-abort)
    add_test(NAME gem.${case} COMMAND vzlab-gem-dma-tests --case ${case})
    set_tests_properties(gem.${case} PROPERTIES TIMEOUT 10)
  endforeach()

  add_executable(vzlab-gem-tap-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/gem/test_gem_tap.cpp")
  if(COMMAND vzlab_library)
    vzlab_library(vzlab-gem-tap-tests)
  else()
    target_include_directories(vzlab-gem-tap-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_compile_options(vzlab-gem-tap-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(vzlab-gem-tap-tests PRIVATE vzlab_gem)
  foreach(case
      tap-socketpair-fallback
      tap-tx-rx-loopback
      tap-virtual-switch
      tap-nonblocking-drain)
    add_test(NAME gem.${case} COMMAND vzlab-gem-tap-tests --case ${case})
    set_tests_properties(gem.${case} PROPERTIES TIMEOUT 15)
  endforeach()

  add_executable(vzlab-gem-platform-tests "${CMAKE_CURRENT_LIST_DIR}/../tests/gem/test_gem_platform.cpp")
  if(COMMAND vzlab_library)
    vzlab_library(vzlab-gem-platform-tests)
  else()
    target_include_directories(vzlab-gem-platform-tests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_compile_options(vzlab-gem-platform-tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(vzlab-gem-platform-tests PRIVATE vzlab_gem)
  add_test(NAME gem.platform-mmio-irq COMMAND vzlab-gem-platform-tests)
  set_tests_properties(gem.platform-mmio-irq PROPERTIES TIMEOUT 15)
endif()

if(TARGET vzlab_arm_platform)
  target_link_libraries(vzlab_arm_platform PUBLIC vzlab_gem)
  target_compile_definitions(vzlab_arm_platform PUBLIC VZLAB_GEM_ENABLED=1)
endif()

if(VZLAB_GEM_LINUX)
  if(NOT VZLAB_ARM OR NOT VZLAB_LINUX)
    message(FATAL_ERROR "VZLAB_GEM_LINUX requires the optional ARM and Linux profiles")
  endif()
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/bootstrap_gem.py" --verify-only
    COMMAND_ERROR_IS_FATAL ANY)
  file(READ "${CMAKE_SOURCE_DIR}/.deps/phase5a/receipt.json" gem_kernel_receipt)
  string(JSON gem_image GET "${gem_kernel_receipt}" image)
  file(GLOB gem_guest_sources CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/guest/gem/*"
    "${CMAKE_SOURCE_DIR}/boards/zedboard/phase5a/*")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${gem_guest_sources}
    "${CMAKE_SOURCE_DIR}/.deps/phase5a/receipt.json"
    "${CMAKE_SOURCE_DIR}/tools/gem_image.py"
    "${CMAKE_SOURCE_DIR}/tools/gem_provenance.py")
  set(gem_out "${CMAKE_BINARY_DIR}/gem_generated")
  add_custom_command(OUTPUT "${gem_out}/receipt.json"
    BYPRODUCTS "${gem_out}/init" "${gem_out}/initramfs.cpio.gz" "${gem_out}/guest.dts" "${gem_out}/guest.dtb" "${gem_out}/hardware.dtb"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/gem_image.py" --output "${gem_out}"
    DEPENDS ${gem_guest_sources} tools/gem_image.py "${CMAKE_SOURCE_DIR}/.deps/phase5a/receipt.json" VERBATIM)
  add_custom_target(vzlab-gem-images ALL DEPENDS "${gem_out}/receipt.json")
  add_dependencies(vzlabctl vzlab-gem-images)
  target_compile_definitions(vzlabctl PRIVATE
    VZLAB_GEM_LINUX_ENABLED=1
    VZLAB_GEM_HARDWARE="${gem_out}/hardware.dtb"
    VZLAB_GEM_IMAGE="${gem_image}"
    VZLAB_GEM_GUEST_DTB="${gem_out}/guest.dtb"
    VZLAB_GEM_INITRAMFS="${gem_out}/initramfs.cpio.gz")

  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/gem_provenance.py" inputs
    --build "${CMAKE_BINARY_DIR}"
    --setting "build_type=${CMAKE_BUILD_TYPE}"
    --setting "ubsan=${VZLAB_UBSAN}"
    --setting "bench=${VZLAB_BENCH}"
    COMMAND_ERROR_IS_FATAL ANY)
  set(gem_receipt_targets vzlabctl vzlab-plsim)
  if(TARGET vzlab-bench)
    list(APPEND gem_receipt_targets vzlab-bench)
  endif()
  foreach(target IN LISTS gem_receipt_targets)
    target_sources(${target} PRIVATE "${CMAKE_BINARY_DIR}/gem_receipts/identity.cpp")
  endforeach()
  add_custom_target(vzlab-gem-provenance ALL
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/gem_provenance.py" seal --build "${CMAKE_BINARY_DIR}"
    DEPENDS ${gem_receipt_targets} vzlab-gem-images vzlab-linux-provenance VERBATIM)

  if(BUILD_TESTING)
    add_test(NAME gem.build-provenance
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/gem_provenance.py" verify --build "${CMAKE_BINARY_DIR}")
    set_tests_properties(gem.build-provenance PROPERTIES TIMEOUT 90)
    foreach(case probe-macb ping-loopback)
      add_test(NAME gem.linux-${case}
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/gem/integration.py" --build "${CMAKE_BINARY_DIR}" --case ${case})
      set_tests_properties(gem.linux-${case} PROPERTIES TIMEOUT 210)
    endforeach()
  endif()
endif()
