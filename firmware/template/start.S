.syntax unified
.file "start.S"
.cpu cortex-a9
.arm

.section .vectors,"ax"
.global _start
_start:
    b reset_entry
    b exception_fail
    b exception_fail
    b exception_fail
    b exception_fail
    b exception_fail
    b irq_handler
    b exception_fail

.section .text
reset_entry:
    cpsid if
    mrc p15,0,r0,c0,c0,5
    ands r0,r0,#3
    bne park_secondary
    ldr r0,=_start
    mcr p15,0,r0,c12,c0,0
    isb
    cps #0x17
    ldr sp,=__fault_stack_top
    cps #0x1b
    ldr sp,=__fault_stack_top
    cps #0x12
    ldr sp,=__irq_stack_top
    cps #0x13
    ldr sp,=__stack_top
    ldr r0,=__bss_start
    ldr r1,=__bss_end
    mov r2,#0
1:  cmp r0,r1
    strlo r2,[r0],#4
    blo 1b
    mov r0,#0
    mov r1,#0
    bl main
park_secondary:
    wfi
    b park_secondary

.weak irq_handler
.type irq_handler, %function
irq_handler:
    b park_secondary

.weak exception_fail
.type exception_fail, %function
exception_fail:
    b park_secondary
