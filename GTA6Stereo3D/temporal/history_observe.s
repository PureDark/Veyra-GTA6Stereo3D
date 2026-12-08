// Passive entry probes. The native 12-byte movabs/jmp patch clobbers RAX;
// every target overwrites RAX before its first use (see the entry evidence).
.text
.hidden g6n_history_event

.macro history_entry name, kind
.global \name
.hidden \name
.type \name,@function
\name:
    pushq $\kind
    call g6n_history_save
    lea 8(%rsp),%rsp
    push %rbp
    mov %rsp,%rbp
    push %r15
    push %r14
.endm

.macro history_resume address
    jmp *0(%rip)
    .quad \address
.endm

history_entry g6n_history_advance,1
    push %r13
    push %r12
    history_resume 0x189af4c
.size g6n_history_advance,.-g6n_history_advance

history_entry g6n_history_render,2
    push %r13
    push %r12
    history_resume 0x3a9e59c
.size g6n_history_render,.-g6n_history_render

history_entry g6n_history_sr,3
    push %r12
    push %rbx
    sub $0x470,%rsp
    history_resume 0x672bc12
.size g6n_history_sr,.-g6n_history_sr

history_entry g6n_history_gi,4
    push %r13
    push %r12
    history_resume 0x670405c
.size g6n_history_gi,.-g6n_history_gi

.type g6n_history_save,@function
g6n_history_save:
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
    push %rbp
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp,%rbx
    and $-32,%rsp
    sub $544,%rsp
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups %ymm\n,(32*\n)(%rsp)
    .endr
    stmxcsr 512(%rsp)
    // 128 bytes of saved state, then call return address and event kind.
    mov 136(%rbx),%edi
    cld
    call g6n_history_event
    ldmxcsr 512(%rsp)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups (32*\n)(%rsp),%ymm\n
    .endr
    mov %rbx,%rsp
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbp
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
    ret
.size g6n_history_save,.-g6n_history_save
