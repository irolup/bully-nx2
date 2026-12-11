// gl_calltrace_stubs.s -- per-import trampolines for the full GL call trace
//
// Stub i:  mov x16, #i ; b gl_calltrace_common      (8 bytes each)
// gl_calltrace_common saves the argument registers (x0-x8, q0-q7), calls
//   uintptr_t gl_calltrace_log(unsigned idx, u64 a0, u64 a1, u64 a2, u64 a3)
// which logs and returns the real function, restores everything (x30 too) and
// tail-jumps to it, so the real function returns straight to the game.
// See gl_calltrace.c.

    .section .text.gl_calltrace, "ax", %progbits
    .global gl_calltrace_stubs
    .balign 16
gl_calltrace_stubs:
    .set stub_index, 0
    .rept 1024
    mov x16, #stub_index
    b gl_calltrace_common
    .set stub_index, stub_index + 1
    .endr

    .balign 16
gl_calltrace_common:
    stp x29, x30, [sp, #-224]!
    mov x29, sp
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    stp x8, x16, [sp, #80]
    stp q0, q1, [sp, #96]
    stp q2, q3, [sp, #128]
    stp q4, q5, [sp, #160]
    stp q6, q7, [sp, #192]

    mov x4, x3
    mov x3, x2
    mov x2, x1
    mov x1, x0
    mov x0, x16
    bl gl_calltrace_log
    mov x17, x0

    ldp q6, q7, [sp, #192]
    ldp q4, q5, [sp, #160]
    ldp q2, q3, [sp, #128]
    ldp q0, q1, [sp, #96]
    ldp x8, x16, [sp, #80]
    ldp x6, x7, [sp, #64]
    ldp x4, x5, [sp, #48]
    ldp x2, x3, [sp, #32]
    ldp x0, x1, [sp, #16]
    ldp x29, x30, [sp], #224
    br x17
