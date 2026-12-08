.text
.hidden g6n_gi_screen_begin
.hidden g6n_gi_screen_end
.global g6n_gi_screen_hook
.hidden g6n_gi_screen_hook
.type g6n_gi_screen_hook,@function
/* Native RSP%16==0. Fixed1296B: YMM[16]@0, GPR[15]@512,
   MXCSR@632, scope[640]@640, RFLAGS@1288. Preserve native outputs too. */
.macro G6GS_SAVE
    .set g6gs_offset,512
    .irp r,rax,rcx,rdx,rsi,rdi,r8,r9,r10,r11,rbx,rbp,r12,r13,r14,r15
    mov %\r,g6gs_offset(%rsp)
    .set g6gs_offset,g6gs_offset+8
    .endr
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups %ymm\n,(32*\n)(%rsp)
    .endr
    stmxcsr 632(%rsp)
.endm
.macro G6GS_RESTORE
    ldmxcsr 632(%rsp)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups (32*\n)(%rsp),%ymm\n
    .endr
    .set g6gs_offset,512
    .irp r,rax,rcx,rdx,rsi,rdi,r8,r9,r10,r11,rbx,rbp,r12,r13,r14,r15
    mov g6gs_offset(%rsp),%\r
    .set g6gs_offset,g6gs_offset+8
    .endr
    pushq 1288(%rsp)
    popfq
.endm
g6n_gi_screen_hook:
    pushfq
    sub $1288,%rsp
    G6GS_SAVE
    .set g6gs_offset,640
    .rept 80
    movq $0,g6gs_offset(%rsp)
    .set g6gs_offset,g6gs_offset+8
    .endr
    mov %rbx,%rdi
    lea 640(%rsp),%rsi
    cld
    call g6n_gi_screen_begin
    G6GS_RESTORE
    imul %r13d,%esi
    shl $7,%esi
    shr $5,%esi
    call *g6gs_native_dispatch(%rip)
    pushfq
    popq 1288(%rsp)
    G6GS_SAVE
    lea 640(%rsp),%rdi
    cld
    call g6n_gi_screen_end
    G6GS_RESTORE
    lea 1296(%rsp),%rsp
    jmp *g6gs_resume(%rip)
g6gs_native_dispatch: .quad 0xd20b80
g6gs_resume: .quad 0x6707afb
.size g6n_gi_screen_hook,.-g6n_gi_screen_hook
