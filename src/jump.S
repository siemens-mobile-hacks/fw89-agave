/* SPDX-License-Identifier: MIT
 * ARM926, soft float. Callee-saved registers, stack pointer and return address.
 */
.syntax unified
.arm
.section .text.ag_jump,"ax"
.global setjmp, longjmp
.type setjmp,%function
setjmp:
 stmia r0, {r4-r11,sp,lr}
 mov r0,#0
 bx lr
.type longjmp,%function
longjmp:
 ldmia r0, {r4-r11,sp,lr}
 cmp r1,#0
 moveq r1,#1
 mov r0,r1
 bx lr
