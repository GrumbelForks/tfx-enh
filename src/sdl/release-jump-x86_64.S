// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

// The pinned core uses this pair to unwind its game fiber. Keep the
// continuation in the game's stack image independent of libc's pointer guard.
.text
.globl tfx_release_state_setjmp
.type tfx_release_state_setjmp, @function
tfx_release_state_setjmp:
    movq %rbx, 0(%rdi)
    movq %rbp, 8(%rdi)
    movq %r12, 16(%rdi)
    movq %r13, 24(%rdi)
    movq %r14, 32(%rdi)
    movq %r15, 40(%rdi)
    leaq 8(%rsp), %rax
    movq %rax, 48(%rdi)
    movq (%rsp), %rax
    movq %rax, 56(%rdi)
    xorl %eax, %eax
    ret
.size tfx_release_state_setjmp, .-tfx_release_state_setjmp

.globl tfx_release_state_longjmp
.type tfx_release_state_longjmp, @function
tfx_release_state_longjmp:
    movl $1, %eax
    testl %esi, %esi
    cmovnel %esi, %eax
    movq 0(%rdi), %rbx
    movq 8(%rdi), %rbp
    movq 16(%rdi), %r12
    movq 24(%rdi), %r13
    movq 32(%rdi), %r14
    movq 40(%rdi), %r15
    movq 48(%rdi), %rsp
    jmp *56(%rdi)
.size tfx_release_state_longjmp, .-tfx_release_state_longjmp

.section .note.GNU-stack,"",@progbits
