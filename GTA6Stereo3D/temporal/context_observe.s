.text
.hidden g6n_context_event
.macro context_event kind, argument
    pushq \argument
    pushq $\kind
    call g6n_context_save
    lea 16(%rsp),%rsp
.endm
.global g6n_context_graph
.hidden g6n_context_graph
.type g6n_context_graph,@function
g6n_context_graph:
    context_event 1,$0
    push %rbp
    mov %rsp,%rbp
    push %r15
    push %r14
    push %rbx
    push %rax
    // Relocated CMP [0xa7e9e90],0, preserving both RAX and comparison flags.
    push %rax
    movabs $0xa7e9e90,%rax
    cmpq $0,(%rax)
    pop %rax
    jmp *0(%rip)
    .quad 0x68fe432
.size g6n_context_graph,.-g6n_context_graph

.global g6n_context_prepare
.hidden g6n_context_prepare
.type g6n_context_prepare,@function
g6n_context_prepare:
    context_event 2,%rdi
    // This vfunc has only RDI=this and no stack arguments. Keep native RSP
    // congruent modulo 256, including its 16/32-byte alignment and the parity
    // produced by the native ADD RSP epilogue. CALL supplies the last 8 bytes.
    lea -248(%rsp),%rsp
    mov %rdi,(%rsp)
    call g6n_context_prepare_original
    // The original may clobber RDI and every other caller-saved register.
    // Supply saved this without changing the original's returned registers.
    context_event 3,(%rsp)
    lea 248(%rsp),%rsp
    ret
.size g6n_context_prepare,.-g6n_context_prepare
.type g6n_context_prepare_original,@function
g6n_context_prepare_original:
    push %rbp
    mov %rsp,%rbp
    push %r15
    push %r14
    push %r13
    push %r12
    jmp *0(%rip)
    .quad 0x1d8224c
.size g6n_context_prepare_original,.-g6n_context_prepare_original

.type g6n_context_save,@function
g6n_context_save:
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
    mov 136(%rbx),%edi
    mov 144(%rbx),%rsi
    cld
    call g6n_context_event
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
.size g6n_context_save,.-g6n_context_save
