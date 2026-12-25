# Parallel-safe CTest processor weights for heavy QEMU / SMP / GDB / Linux /
# GEM-Linux / software-GL (llvmpipe) tests.
#
# Included at the end of CMakeLists.txt so every optional profile's tests are
# already registered and guarded safely via if(TEST ...). Under `ctest -j4`,
# PROCESSORS 2 caps concurrent heavy VMs / rasterizers at 2 (protecting tight
# QMP/GDB timeouts) while allowing fast C++ / GHDL / headless tests to saturate
# remaining slots.

if(BUILD_TESTING)
  set(_vzlab_heavy_tests
    # ARM QEMU / Remote-Port / GDB tests (cmake/Arm.cmake)
    arm.control-ordering
    arm.control-startup-rollback
    arm.paired-firmware
    arm.paired-lifecycle
    arm.paired-gdb
    arm.boot
    arm.boot-bad-clock
    arm.boot-no-release
    # Linux QEMU / GDB / lifecycle tests (cmake/Linux.cmake)
    linux.gdb-unavailable
    linux.gdb-premature-exit
    linux.boot
    linux.broken-mmio
    linux.broken-irq
    linux.control-ordering
    linux.control-startup-rollback
    linux.lifecycle
    linux.gdb
    # DMA QEMU / Linux / GDB tests (cmake/Dma.cmake)
    dma.linux
    dma.managed
    dma.lifecycle
    dma.gdb
    dma.detect-production-premature
    dma.detect-production-corrupt
    # Dual-A9 SMP QEMU / GDB / PSCI tests (cmake/Smp.cmake)
    smp.linux
    smp.missing-secondary
    smp.corrupt-handoff
    smp.gdb
    smp.lifecycle
    smp.shutdown
    smp.gdb-count
    smp.startup-count
    smp.psci-probe
    smp.detect-no-release
    # UART QEMU integration tests (cmake/Uart.cmake)
    uart.single
    uart.bare
    uart.observer
    uart.pressure
    uart.lifecycle
    uart.gdb
    uart.disabled
    uart.startup
    uart.smp
    uart.smp-gdb
    uart.detect-corruption
    # SPI QEMU integration tests (cmake/Spi.cmake)
    spi.single
    spi.gdb
    spi.lifecycle
    spi.startup
    spi.production-corrupt
    spi.smp
    # I2C QEMU integration tests (cmake/I2c.cmake)
    i2c.single
    i2c.gdb
    i2c.lifecycle
    i2c.startup
    i2c.production-corrupt
    i2c.smp
    i2c.smp-gdb
    # GEM Linux QEMU tests (cmake/Gem.cmake — sealed; configured externally here)
    gem.linux-probe-macb
    gem.linux-ping-loopback
    # Mesa llvmpipe multi-threaded software OpenGL smoke test (cmake/Bench3d.cmake)
    bench3d.gl-smoke-llvmpipe
    bench3d.vga-demo-smoke
    # User RTL Verilator/GHDL compile & live e2e tests (cmake/UserRtl.cmake)
    user_rtl.verilog-e2e
    user_rtl.mixed-e2e
    user_rtl.vhdl08-e2e
    user_rtl.vhdl93c-e2e
    user_rtl.vhdl-unused-lib
    user_rtl.fast-path-perf
    user_rtl.fast-path-vga-pmod-parity
    user_rtl.error-diagnostics
    user_rtl.pmod-ssd-e2e
    # User firmware & Linux app QEMU co-sim tests (cmake/UserFirmware.cmake)
    user_fw.bare-c-and-elf
    user_fw.bare-custom-rtl
    user_fw.linux-app-c
    user_fw.linux-app-custom-rtl
    # Phase 7 M4a VGA capture E2E tests (cmake/Phase7Vga.cmake)
    vga.seqlock
    vga.e2e-verilog-fast160
    vga.e2e-verilog-640-div4
    vga.e2e-verilog-640-div2
    vga.e2e-verilog-custom-raw
    vga.e2e-vhdl-xdc-fast320
    vga.e2e-restart-retire
    vga.e2e-arm-fast160
  )

  foreach(_vzlab_test IN LISTS _vzlab_heavy_tests)
    if(TEST ${_vzlab_test})
      set_tests_properties(${_vzlab_test} PROPERTIES PROCESSORS 2)
    endif()
  endforeach()
  unset(_vzlab_heavy_tests)
  unset(_vzlab_test)
endif()
