.syntax unified
.file "linux-boot.S"
.cpu cortex-a9
.arm
.section .text.boot,"ax"
.global _start
_start:
    cpsid if
    mrc p15,0,r0,c0,c0,5
    ands r0,r0,#3
    bne park
    ldr sp,=0x07fff000
    bl boot_main
    // The raw Image uses the standard ARM32 DT entry protocol.
    mov r0,#0
    mvn r1,#0
    ldr r2,=0x06000000
    ldr r3,=0x00008000
    dsb sy
    isb
    bx r3
park:
    wfi
    b park
