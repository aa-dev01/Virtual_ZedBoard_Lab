.syntax unified
.cpu cortex-a9
.arm
.section .vectors,"ax"
.global _start
_start:
 b reset_primary
 b exception_fail
 b exception_fail
 b exception_fail
 b exception_fail
 b exception_fail
 b irq_handler
 b exception_fail
.section .text
reset_primary:
 cpsid if
 mrc p15,0,r0,c0,c0,5
 ands r0,r0,#3
 bne exception_fail
 ldr r0,=__bss_start
 ldr r1,=__bss_end
 mov r2,#0
1: cmp r0,r1
 strlo r2,[r0],#4
 blo 1b
 b common_entry
.global secondary_entry
secondary_entry:
 cpsid if
common_entry:
 ldr r0,=_start
 mcr p15,0,r0,c12,c0,0
 isb
 mrc p15,0,r4,c0,c0,5
 and r4,r4,#3
 cps #0x12
 ldr sp,=0x07fe0000
 sub sp,sp,r4,lsl #12
 cps #0x13
 ldr sp,=0x07fd0000
 sub sp,sp,r4,lsl #12
 mov r0,r4
 bl probe_main
2: wfi
 b 2b
