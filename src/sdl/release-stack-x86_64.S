// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

.text
.globl tfx_release_chkstk
.type tfx_release_chkstk, @function
tfx_release_chkstk:
    .cfi_startproc
    pushfq
    .cfi_adjust_cfa_offset 8
    pushq %rcx
    .cfi_adjust_cfa_offset 8
    .cfi_offset %rcx, -24
    pushq %rdx
    .cfi_adjust_cfa_offset 8
    .cfi_offset %rdx, -32

    // Darwin passes the allocation size in RAX. The caller adjusts RSP.
    leaq 32(%rsp), %rcx
    movq %rax, %rdx
.Lpage:
    cmpq $4096, %rdx
    jbe .Lend
    subq $4096, %rcx
    testb $0, (%rcx)
    subq $4096, %rdx
    jmp .Lpage
.Lend:
    subq %rdx, %rcx
    testb $0, (%rcx)

    popq %rdx
    .cfi_restore %rdx
    .cfi_adjust_cfa_offset -8
    popq %rcx
    .cfi_restore %rcx
    .cfi_adjust_cfa_offset -8
    popfq
    .cfi_adjust_cfa_offset -8
    ret
    .cfi_endproc
.size tfx_release_chkstk, .-tfx_release_chkstk

.section .note.GNU-stack,"",@progbits
