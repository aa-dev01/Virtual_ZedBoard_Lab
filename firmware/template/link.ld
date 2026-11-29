ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x00100000, LENGTH = 1M }
SECTIONS {
 . = ORIGIN(RAM);
 .vectors : { KEEP(*(.vectors)) } > RAM
 .text : { *(.text*) *(.rodata*) } > RAM
 .data : { *(.data*) } > RAM
 .bss (NOLOAD) : { . = ALIGN(4); __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
 . = ALIGN(16); . += 4096; __fault_stack_top = .; . += 16384; __irq_stack_top = .; . += 16384; __stack_top = .;
 ASSERT(__stack_top <= ORIGIN(RAM) + LENGTH(RAM), "Bare-metal firmware + stacks exceed 1 MiB RAM region")
 /DISCARD/ : { *(.comment) *(.ARM.exidx*) *(.ARM.extab*) }
}
