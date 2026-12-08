.text
.hidden g6n_motion_blur_apply
.macro enter site
    pushfq
    push %rax
    push %rcx
    push %rdx
    push %rsi
    push %rdi
    push %r8
    push %r9
    push %r10
    push %r11
    push %rbx
    mov %rsp,%rbx
    and $-32,%rsp
    sub $544,%rsp
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups %ymm\n,(32*\n)(%rsp)
    .endr
    stmxcsr 512(%rsp)
    mov $\site,%edi
.if \site == 0
    mov %r12,%rsi
.else
    mov 72(%rbx),%rsi
.endif
    mov %rsp,%rdx
    cld
    call g6n_motion_blur_apply
    ldmxcsr 512(%rsp)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups (32*\n)(%rsp),%ymm\n
    .endr
    mov %rbx,%rsp
    pop %rbx
    pop %r11
    pop %r10
    pop %r9
    pop %r8
    pop %rdi
    pop %rsi
    pop %rdx
    pop %rcx
    pop %rax
    popfq
.endm
.global g6n_motion_blur_common
.hidden g6n_motion_blur_common
.type g6n_motion_blur_common,@function
g6n_motion_blur_common:
    /* Native execute-only entry uses push rax; movabs; jmp rax. */
    pop %rax
    enter 0
    vmovss %xmm0,0x3a0(%rsp)
    movl $0,0x3ac(%rsp)
    jmp *0(%rip)
    .quad 0x3c38a9d
.size g6n_motion_blur_common,.-g6n_motion_blur_common
.global g6n_motion_blur_dedicated
.hidden g6n_motion_blur_dedicated
.type g6n_motion_blur_dedicated,@function
g6n_motion_blur_dedicated:
    pop %rax
    enter 1
    vmovups %xmm0,0x1520(%rsp)
    je .Lresume
    /* Preserve the original native assertion path, including its CALL stack. */
    call *.Lassert(%rip)
.Lresume:
    jmp *0(%rip)
    .quad 0x3c46690
.Lassert:
    .quad 0x400000
.size g6n_motion_blur_dedicated,.-g6n_motion_blur_dedicated
