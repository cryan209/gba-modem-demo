.syntax unified
.cpu arm7tdmi
.arm
.section .text.boot,"ax",%progbits
.global _start
_start:
    msr cpsr_c,#0xdf
    ldr sp,=0x0380e000
    bl nds_audio_main
1:  b 1b
.section .note.GNU-stack,"",%progbits
