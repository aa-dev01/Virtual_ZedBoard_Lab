# Parallel-safe CTest processor weights (PROCESSORS 2 under `ctest -j4`) for heavy
# QEMU / SMP / GDB / Linux / GEM / software-GL / live-worker / Verilator-GHDL tests.
if(BUILD_TESTING)
  set(_vzlab_heavy_tests
    arm.control-ordering arm.control-startup-rollback arm.paired-firmware arm.paired-lifecycle
    arm.paired-gdb arm.boot arm.boot-bad-clock arm.boot-no-release
    linux.gdb-unavailable linux.gdb-premature-exit linux.boot linux.broken-mmio linux.broken-irq
    linux.control-ordering linux.control-startup-rollback linux.lifecycle linux.gdb
    dma.linux dma.managed dma.lifecycle dma.gdb dma.detect-production-premature dma.detect-production-corrupt
    smp.linux smp.missing-secondary smp.corrupt-handoff smp.gdb smp.lifecycle smp.shutdown
    smp.gdb-count smp.startup-count smp.psci-probe smp.detect-no-release
    uart.single uart.bare uart.observer uart.pressure uart.lifecycle uart.gdb uart.disabled
    uart.startup uart.smp uart.smp-gdb uart.detect-corruption
    spi.single spi.gdb spi.lifecycle spi.startup spi.production-corrupt spi.smp
    i2c.single i2c.gdb i2c.lifecycle i2c.startup i2c.production-corrupt i2c.smp i2c.smp-gdb
    gem.linux-probe-macb gem.linux-ping-loopback
    bench3d.gl-smoke-llvmpipe bench3d.vga-demo-smoke
    analyzer.pl-worker-pause-on-trigger workspace.live-session-restore
    user_rtl.verilog-e2e user_rtl.mixed-e2e user_rtl.vhdl08-e2e user_rtl.vhdl93c-e2e
    user_rtl.vhdl-unused-lib user_rtl.fast-path-perf user_rtl.fast-path-vga-pmod-parity
    user_rtl.error-diagnostics user_rtl.pmod-ssd-e2e
    user_fw.bare-c-and-elf user_fw.bare-custom-rtl user_fw.linux-app-c user_fw.linux-app-custom-rtl
    vga.seqlock vga.e2e-verilog-fast160 vga.e2e-verilog-640-div4 vga.e2e-verilog-640-div2
    vga.e2e-verilog-custom-raw vga.e2e-vhdl-xdc-fast320 vga.e2e-restart-retire vga.e2e-arm-fast160
  )
  foreach(_t IN LISTS _vzlab_heavy_tests)
    if(TEST ${_t})
      set_tests_properties(${_t} PROPERTIES PROCESSORS 2)
    endif()
  endforeach()
  unset(_vzlab_heavy_tests)
  unset(_t)
endif()
