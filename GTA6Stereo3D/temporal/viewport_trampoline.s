.section .g6_viewport,"ax",@progbits
.global g6n_viewport_original
.hidden g6n_viewport_original
g6n_viewport_original:
    push %rbp
    mov %rsp,%rbp
    push %r15
    push %r14
    push %r13
    push %r12
    push %rbx
    and $-32,%rsp
    sub $0x2e0,%rsp
    jmp *0(%rip)
    .quad 0x1d6c4b8
