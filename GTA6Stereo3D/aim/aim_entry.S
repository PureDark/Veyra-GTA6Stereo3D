.intel_syntax noprefix
#ifdef _WIN32
.section .g6_aim_code,"xr"
#else
.section .g6_aim_code,"ax",@progbits
#endif
.p2align 4
.globl g6w_aim_entry
#ifdef __ELF__
.hidden g6w_aim_entry
.type g6w_aim_entry,@function
#endif
#ifndef G6W_CALLBACK
#define G6W_CALLBACK g6w_on_entry
#endif
g6w_aim_entry:
    /* X-only native patch: push rax; movabs rax,entry; jmp rax; nop.
     * Restore original RAX/RSP before capturing the native site state. */
    pop rax
    /* Native RSP % 16 == 0. Save flags before SUB/CLD. */
    pushfq
    push rax
    push rcx
    push rdx
    push rbx
    push rbp
    push rsi
    push rdi
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    sub rsp, 544
    vmovdqu [rsp+0], ymm0
    vmovdqu [rsp+32], ymm1
    vmovdqu [rsp+64], ymm2
    vmovdqu [rsp+96], ymm3
    vmovdqu [rsp+128], ymm4
    vmovdqu [rsp+160], ymm5
    vmovdqu [rsp+192], ymm6
    vmovdqu [rsp+224], ymm7
    vmovdqu [rsp+256], ymm8
    vmovdqu [rsp+288], ymm9
    vmovdqu [rsp+320], ymm10
    vmovdqu [rsp+352], ymm11
    vmovdqu [rsp+384], ymm12
    vmovdqu [rsp+416], ymm13
    vmovdqu [rsp+448], ymm14
    vmovdqu [rsp+480], ymm15
    stmxcsr [rsp+512]
    lea rax, [rsp+672]
    mov [rsp+520], rax
    cld
    mov rdi, rsp
    call G6W_CALLBACK
    ldmxcsr [rsp+512]
    vmovdqu ymm0, [rsp+0]
    vmovdqu ymm1, [rsp+32]
    vmovdqu ymm2, [rsp+64]
    vmovdqu ymm3, [rsp+96]
    vmovdqu ymm4, [rsp+128]
    vmovdqu ymm5, [rsp+160]
    vmovdqu ymm6, [rsp+192]
    vmovdqu ymm7, [rsp+224]
    vmovdqu ymm8, [rsp+256]
    vmovdqu ymm9, [rsp+288]
    vmovdqu ymm10, [rsp+320]
    vmovdqu ymm11, [rsp+352]
    vmovdqu ymm12, [rsp+384]
    vmovdqu ymm13, [rsp+416]
    vmovdqu ymm14, [rsp+448]
    vmovdqu ymm15, [rsp+480]
    add rsp, 544
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    pop rdx
    pop rcx
    pop rax
    popfq
    /* Exact displaced instructions, including VEX upper-half semantics. */
    vmulps xmm2, xmm3, xmm3
    vblendps xmm1, xmm2, xmm1, 8
    vhaddps xmm1, xmm1, xmm1
    jmp qword ptr [rip+g6w_resume]
#ifdef __ELF__
.size g6w_aim_entry,.-g6w_aim_entry
.section .note.GNU-stack,"",@progbits
#endif
