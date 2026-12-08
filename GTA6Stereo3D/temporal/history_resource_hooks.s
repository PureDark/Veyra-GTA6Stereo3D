.text
.hidden g6n_resource_event
/* Each native entry sees RSP exactly 256 bytes below its original value. The
 * complete known stack argument list is copied into that call frame; both
 * 16/32-byte alignment and native epilogue stack-arithmetic flags are retained.
 * There are no input vectors/stack arguments for the allocator/release entries.
 * Constructors use integer/pointer args: texture=8 total, buffer=9 total. */
.macro resource_wrapper name,kind,stackargs,resume
.global \name
.hidden \name
.type \name,@function
\name:
    push %rsp
    push $\kind
    call g6r_save
    lea 16(%rsp),%rsp
    lea -248(%rsp),%rsp
    .if \stackargs > 0
    push %rax
    mov 264(%rsp),%rax
    mov %rax,8(%rsp)
    mov 272(%rsp),%rax
    mov %rax,16(%rsp)
    .if \stackargs > 2
    mov 280(%rsp),%rax
    mov %rax,24(%rsp)
    .endif
    pop %rax
    .endif
    call \name\()_original
    /* Preserve returned RAX and flags while passing the original caller RSP. */
    push %rax
    lea 256(%rsp),%rax
    xchg %rax,(%rsp)
    push $(\kind+256)
    call g6r_save
    lea 16(%rsp),%rsp
    lea 248(%rsp),%rsp
    ret
.size \name,.-\name
.type \name\()_original,@function
\name\()_original:
    push %rbp
    mov %rsp,%rbp
    push %r15
    push %r14
    push %r13
    push %r12
    jmp *0(%rip)
    .quad \resume
.size \name\()_original,.-\name\()_original
.endm

resource_wrapper g6r_sr_alloc,1,0,0x67263fc
resource_wrapper g6r_gi_alloc,2,0,0x66fedbc
resource_wrapper g6r_texture,3,2,0x1fc654c
resource_wrapper g6r_buffer,4,3,0x29d58dc
resource_wrapper g6r_sr_release,5,0,0x67296cc
resource_wrapper g6r_gi_release,6,0,0x6701dec

.type g6r_save,@function
g6r_save:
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
    mov %rbx,%rsi
    cld
    call g6n_resource_event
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
.size g6r_save,.-g6r_save
