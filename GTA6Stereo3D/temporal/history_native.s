.text
.hidden g6n_hist_seed
.hidden g6n_hist_execute
.hidden g6n_hist_capture_cb
.global g6n_hist_gi_seed
.hidden g6n_hist_gi_seed
.type g6n_hist_gi_seed,@function
g6n_hist_gi_seed:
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
    lea -0x180(%rbp),%rdi
    cld
    call g6n_hist_seed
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
    movabs $0xa07ce10,%rax
    vmovss (%rax),%xmm0
    movabs $0xb7efe50,%rax
    vmulss (%rax),%xmm0,%xmm1
    jmp *0(%rip)
    .quad 0x6704cad
.size g6n_hist_gi_seed,.-g6n_hist_gi_seed
.global g6n_hist_gi_dispatch
.hidden g6n_hist_gi_dispatch
.type g6n_hist_gi_dispatch,@function
g6n_hist_gi_dispatch:
    cmp $1,%edx
    adc $3,%edx
    shr $2,%edx
    call g6n_hist_execute
    jmp *0(%rip)
    .quad 0x670e800
.size g6n_hist_gi_dispatch,.-g6n_hist_gi_dispatch
.hidden g6n_hist_sr_submitted
.global g6n_hist_sr_submit
.hidden g6n_hist_sr_submit
.type g6n_hist_sr_submit,@function
g6n_hist_sr_submit:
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
    mov (%rbx),%rdi
    mov %r15,%rsi
    mov %r14,%rdx
    cld
    call g6n_hist_sr_submitted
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
    mov 0x12118(%rbx),%r15
    mov (%r15),%eax
    test $0xc000000,%eax
    jmp *0(%rip)
    .quad 0x6733ea9
.size g6n_hist_sr_submit,.-g6n_hist_sr_submit
.global g6n_hist_gi_upload
.hidden g6n_hist_gi_upload
.type g6n_hist_gi_upload,@function
g6n_hist_gi_upload:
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
    mov %rcx,%rdi
    cld
    call g6n_hist_capture_cb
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
    movq $0x220,0x10(%rdx)
    movq $-1,0x18(%rsi)
    jmp *0(%rip)
    .quad 0x6704de8
.size g6n_hist_gi_upload,.-g6n_hist_gi_upload
.hidden g6n_hist_sr_execute
.global g6n_hist_sr_dispatch
.hidden g6n_hist_sr_dispatch
.type g6n_hist_sr_dispatch,@function
g6n_hist_sr_dispatch:
    movb $1,0x12124(%r14)
    call g6n_hist_sr_execute
    jmp *0(%rip)
    .quad 0xd22b68
.size g6n_hist_sr_dispatch,.-g6n_hist_sr_dispatch
.hidden g6n_hist_sr_capture
.global g6n_hist_sr_upload
.hidden g6n_hist_sr_upload
.type g6n_hist_sr_upload,@function
g6n_hist_sr_upload:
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
    mov %rcx,%rdi
    cld
    call g6n_hist_sr_capture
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
    movq $0x340,0x10(%rdx)
    movq $-1,0x18(%rsi)
    jmp *0(%rip)
    .quad 0x672d27e
.size g6n_hist_sr_upload,.-g6n_hist_sr_upload
