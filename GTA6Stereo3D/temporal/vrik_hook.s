.section .g6_vrik_code,"ax",@progbits
.global g6v_pose_entry
.hidden g6v_pose_entry
g6v_pose_entry:
    // Exactly replaces the three argument moves and one native call.
    // The caller's stack is aligned for SysV calls at this site.
    mov %r15,%rdi
    mov %rbx,%rsi
    mov %r14,%rdx
    mov $0x2aa5470,%eax
    call *%rax
    // Native sfence has completed before we inspect the freshly built pose.
    mov %r15,%rdi
    mov %rbx,%rsi
    mov %r14,%rdx
    call g6v_after_pose
    jmp *0(%rip)
    .quad 0x8d44ea5

.global g6v_alternate_palette_entry
.hidden g6v_alternate_palette_entry
g6v_alternate_palette_entry:
    // Replay the argument setup. Entry RSP is 8 mod 16; pushing argument 7
    // aligns it for both calls. Preserve native arguments across the adapter.
    lea 0x40(%rbx),%r14
    mov $1,%r9d
    push %r14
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
    sub $256,%rsp
    movdqu %xmm0,0(%rsp)
    movdqu %xmm1,16(%rsp)
    movdqu %xmm2,32(%rsp)
    movdqu %xmm3,48(%rsp)
    movdqu %xmm4,64(%rsp)
    movdqu %xmm5,80(%rsp)
    movdqu %xmm6,96(%rsp)
    movdqu %xmm7,112(%rsp)
    movdqu %xmm8,128(%rsp)
    movdqu %xmm9,144(%rsp)
    movdqu %xmm10,160(%rsp)
    movdqu %xmm11,176(%rsp)
    movdqu %xmm12,192(%rsp)
    movdqu %xmm13,208(%rsp)
    movdqu %xmm14,224(%rsp)
    movdqu %xmm15,240(%rsp)
    mov %rsi,%rdi
    mov %r14,%rsi
    call g6v_before_alternate_palette
    movdqu 0(%rsp),%xmm0
    movdqu 16(%rsp),%xmm1
    movdqu 32(%rsp),%xmm2
    movdqu 48(%rsp),%xmm3
    movdqu 64(%rsp),%xmm4
    movdqu 80(%rsp),%xmm5
    movdqu 96(%rsp),%xmm6
    movdqu 112(%rsp),%xmm7
    movdqu 128(%rsp),%xmm8
    movdqu 144(%rsp),%xmm9
    movdqu 160(%rsp),%xmm10
    movdqu 176(%rsp),%xmm11
    movdqu 192(%rsp),%xmm12
    movdqu 208(%rsp),%xmm13
    movdqu 224(%rsp),%xmm14
    movdqu 240(%rsp),%xmm15
    add $256,%rsp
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
    mov $107955328,%eax
    call *%rax
    // Native resume removes argument 7 and its alignment padding.
    jmp *0(%rip)
    .quad 108479588
