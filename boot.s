.syntax unified
.cpu arm7tdmi
.arm
.section .gba_header,"ax",%progbits
.global _start
_start:
    b boot
    .space 188
.section .text.boot,"ax",%progbits
boot:
    msr cpsr_c, #0xdf
    ldr sp, =0x03007f00
    @ Prefetch sequential Game Pak instructions; preserve all wait-state timings.
    ldr r0, =0x04000204
    ldrh r1, [r0]
    orr r1, r1, #0x4000
    strh r1, [r0]
    ldr r0, =__iwram_load
    ldr r1, =__iwram_start
    ldr r2, =__iwram_end
1:  cmp r1, r2
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo 1b
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    mov r3, #0
2:  cmp r1, r2
    strlo r3, [r1], #4
    blo 2b
    ldr r0, =__ewram_init_load
    ldr r1, =__ewram_init_start
    ldr r2, =__ewram_init_end
3:  cmp r1, r2
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo 3b
    ldr r0, =gba_main
    bx r0

.section .note.GNU-stack,"",%progbits
