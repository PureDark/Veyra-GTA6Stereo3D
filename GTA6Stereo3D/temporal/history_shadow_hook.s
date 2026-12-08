.text
.hidden g6n_shadow_event
.hidden g6n_shadow_upload
.hidden g6n_local_producer_call
.hidden g6n_local_trace_call
.macro notify kind
    push %rsp
    push $\kind
    call .Lshadow_save
    lea 16(%rsp),%rsp
.endm
.global g6n_shadow_alloc_begin
.hidden g6n_shadow_alloc_begin
.type g6n_shadow_alloc_begin,@function
g6n_shadow_alloc_begin:
    pop %rax
    notify 1
    mov 0xc567830,%r12
    test %r12,%r12
    je .Lalloc_empty
    jmp *0(%rip)
    .quad 0x332df5a
.Lalloc_empty:
    jmp *0(%rip)
    .quad 0x332f0a1
.size g6n_shadow_alloc_begin,.-g6n_shadow_alloc_begin
.global g6n_shadow_alloc_end
.hidden g6n_shadow_alloc_end
.type g6n_shadow_alloc_end,@function
g6n_shadow_alloc_end:
    pop %rax
    notify 2
    mov 0x4c(%rbx),%edi
    mov 0x134(%rbx),%esi
    mov $0xc285bf8,%edx
    /* This immediate is generated from the displaced RIP-relative LEA. */
    jmp *0(%rip)
    .quad 0x332f0b1
.size g6n_shadow_alloc_end,.-g6n_shadow_alloc_end
.global g6n_shadow_release
.hidden g6n_shadow_release
.type g6n_shadow_release,@function
g6n_shadow_release:
    pop %rax
    notify 3
    mov 0xc567830,%r12
    mov 0x2f8(%r12),%r14
    jmp *0(%rip)
    .quad 0x68e38f2
.size g6n_shadow_release,.-g6n_shadow_release
.global g6n_shadow_upload_entry
.hidden g6n_shadow_upload_entry
.type g6n_shadow_upload_entry,@function
g6n_shadow_upload_entry:
    pop %rax
    /* Same three SysV arguments/stack alignment as the displaced native CALL. */
    call g6n_shadow_upload
    movzwl 0x382(%r15),%eax
    jmp *0(%rip)
    .quad 0x66a5e4
.size g6n_shadow_upload_entry,.-g6n_shadow_upload_entry
.global g6n_shadow_depth_done
.hidden g6n_shadow_depth_done
.type g6n_shadow_depth_done,@function
g6n_shadow_depth_done:
    pop %rax
    notify 4
    add $0x10,%rsp
    mov 0x2e8(%rbx),%rax
    test %rax,%rax
    jmp *0(%rip)
    .quad 0x3aab8ef
.size g6n_shadow_depth_done,.-g6n_shadow_depth_done
.global g6n_local_alloc_begin
.hidden g6n_local_alloc_begin
.type g6n_local_alloc_begin,@function
g6n_local_alloc_begin:
    pop %rax
    notify 5
    cmpl $0,0xc(%rbx)
    mov $0x50004e,%eax
    mov %r15,0xbdaac10
    cmovne %r14d,%eax
    jmp *0(%rip)
    .quad 0x45ff2f5
.size g6n_local_alloc_begin,.-g6n_local_alloc_begin
.global g6n_local_alloc_end
.hidden g6n_local_alloc_end
.type g6n_local_alloc_end,@function
g6n_local_alloc_end:
    pop %rax
    notify 6
    mov (%r12),%rax
    cmp 0xe0(%rbx),%rax
    jne .Llocal_bad_canary
    jmp *0(%rip)
    .quad 0x46001d7
.Llocal_bad_canary:
    jmp *0(%rip)
    .quad 0x46001e6
.size g6n_local_alloc_end,.-g6n_local_alloc_end
.global g6n_local_release
.hidden g6n_local_release
.type g6n_local_release,@function
g6n_local_release:
    pop %rax
    notify 7
    push %rbp
    mov %rsp,%rbp
    push %r14
    push %rbx
    mov 0xbdaab00,%rbx
    jmp *0(%rip)
    .quad 0x67d082e
.size g6n_local_release,.-g6n_local_release
.macro local_wrap name,target,continuation
.global g6n_local_\name\()_entry
.hidden g6n_local_\name\()_entry
.type g6n_local_\name\()_entry,@function
g6n_local_\name\()_entry:
    pop %rax
    jmp \target
.size g6n_local_\name\()_entry,.-g6n_local_\name\()_entry
.global g6n_local_\name\()_original
.hidden g6n_local_\name\()_original
.type g6n_local_\name\()_original,@function
g6n_local_\name\()_original:
    push %rbp
    mov %rsp,%rbp
    push %r15
    push %r14
    push %r13
    push %r12
    push %rbx
    jmp *0(%rip)
    .quad \continuation
.size g6n_local_\name\()_original,.-g6n_local_\name\()_original
.endm
local_wrap producer,g6n_local_producer_call,0x66f6d3d
local_wrap trace,g6n_local_trace_call,0xd1b31d
.type .Lshadow_save,@function
.Lshadow_save:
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
    call g6n_shadow_event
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
.size .Lshadow_save,.-.Lshadow_save
