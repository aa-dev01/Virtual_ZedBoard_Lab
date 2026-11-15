add_library(vzlab_gem STATIC "${CMAKE_CURRENT_LIST_DIR}/../src/gem/cadence_gem.cpp")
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
      irq-assertion-clear)
    add_test(NAME gem.${case} COMMAND vzlab-gem-dma-tests --case ${case})
    set_tests_properties(gem.${case} PROPERTIES TIMEOUT 10)
  endforeach()
endif()
