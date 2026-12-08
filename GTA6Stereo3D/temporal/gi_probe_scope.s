.text
.hidden g6n_motion_probe_begin
.hidden g6pq_end
.global g6n_motion_probe_hook
.hidden g6n_motion_probe_hook
.type g6n_motion_probe_hook,@function
/* Original callsite RSP%16==0. Fixed896B frame: YMM[16]@0, GPR[15]@512,
   MXCSR@632, scope[224]@640, RFLAGS@888. Native has four register arguments.
   Preserve even native volatile output across post-dispatch cleanup. */
.macro G6PQ_SAVE
    .set g6pq_offset,512
    .irp r,rax,rcx,rdx,rsi,rdi,r8,r9,r10,r11,rbx,rbp,r12,r13,r14,r15
    mov %\r,g6pq_offset(%rsp)
    .set g6pq_offset,g6pq_offset+8
    .endr
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups %ymm\n,(32*\n)(%rsp)
    .endr
    stmxcsr 632(%rsp)
.endm
.macro G6PQ_RESTORE
    ldmxcsr 632(%rsp)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups (32*\n)(%rsp),%ymm\n
    .endr
    .set g6pq_offset,512
    .irp r,rax,rcx,rdx,rsi,rdi,r8,r9,r10,r11,rbx,rbp,r12,r13,r14,r15
    mov g6pq_offset(%rsp),%\r
    .set g6pq_offset,g6pq_offset+8
    .endr
    pushq 888(%rsp)
    popfq
.endm
g6n_motion_probe_hook:
    pushfq
    sub $888,%rsp
    G6PQ_SAVE
    .set g6pq_offset,640
    .rept 28
    movq $0,g6pq_offset(%rsp)
    .set g6pq_offset,g6pq_offset+8
    .endr
    mov %rbx,%rdi
    lea 640(%rsp),%rsi
    cld
    call g6n_motion_probe_begin
    G6PQ_RESTORE
    mov %rbx,%rdi
    mov %r13d,%esi
    mov $1,%edx
    mov $1,%ecx
    movb $1,0x12124(%rbx)
    call *g6pq_native_dispatch(%rip)
    pushfq
    popq 888(%rsp)
    G6PQ_SAVE
    lea 640(%rsp),%rdi
    cld
    call g6pq_end
    G6PQ_RESTORE
    lea 896(%rsp),%rsp
    jmp *g6pq_resume(%rip)
g6pq_native_dispatch: .quad 0xd20b80
g6pq_resume: .quad 0x67073de
.size g6n_motion_probe_hook,.-g6n_motion_probe_hook
