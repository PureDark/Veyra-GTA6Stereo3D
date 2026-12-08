.text
.hidden g6n_bvh_after_consumer
/* Original callsite RSP is 16-byte aligned. Only after the original dispatch
 * returns do we save 16 YMMs, 15 GPRs, MXCSR and flags in a 656-byte frame,
 * after a separate 16-byte local area preserves the pre-dispatch cursor.
 * Entry RAX is dead (the original callee pushes it only as padding).
 */
.macro save_outputs
    pushfq
    sub $648,%rsp
    .set save_at,512
    .irp r,rax,rcx,rdx,rsi,rdi,r8,r9,r10,r11,rbx,rbp,r12,r13,r14,r15
    mov %\r,save_at(%rsp)
    .set save_at,save_at+8
    .endr
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups %ymm\n,(32*\n)(%rsp)
    .endr
    stmxcsr 632(%rsp)
.endm
.macro restore_outputs
    ldmxcsr 632(%rsp)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups (32*\n)(%rsp),%ymm\n
    .endr
    .set save_at,512
    .irp r,rax,rcx,rdx,rsi,rdi,r8,r9,r10,r11,rbx,rbp,r12,r13,r14,r15
    mov save_at(%rsp),%\r
    .set save_at,save_at+8
    .endr
    pushq 648(%rsp)
    popfq
    lea 656(%rsp),%rsp
.endm
.global g6n_bvh_query_direct_hook
.hidden g6n_bvh_query_direct_hook
.type g6n_bvh_query_direct_hook,@function
g6n_bvh_query_direct_hook:
    sub $16,%rsp
    mov 0x12620(%rbx),%rax
    mov %rax,(%rsp)
    mov $1,%ecx
    movb $1,0x12124(%rbx)
    call *native_direct(%rip)
    save_outputs
    mov %rbx,%rdi
    xor %esi,%esi
    mov 656(%rsp),%rdx
    cld
    call g6n_bvh_after_consumer
    restore_outputs
    lea 16(%rsp),%rsp
    jmp *resume_direct(%rip)
.size g6n_bvh_query_direct_hook,.-g6n_bvh_query_direct_hook
.global g6n_bvh_query_indirect_hook
.hidden g6n_bvh_query_indirect_hook
.type g6n_bvh_query_indirect_hook,@function
g6n_bvh_query_indirect_hook:
    sub $16,%rsp
    mov 0x12620(%rbx),%rax
    mov %rax,(%rsp)
    mov %rbx,%rdi
    xor %edx,%edx
    movb $1,0x12124(%rbx)
    call *native_indirect(%rip)
    save_outputs
    mov %rbx,%rdi
    mov $1,%esi
    mov 656(%rsp),%rdx
    cld
    call g6n_bvh_after_consumer
    restore_outputs
    lea 16(%rsp),%rsp
    jmp *resume_indirect(%rip)
.size g6n_bvh_query_indirect_hook,.-g6n_bvh_query_indirect_hook
native_direct: .quad 0xd20b80
native_indirect: .quad 0xd23cb0
resume_direct: .quad 0x3aa3de5
resume_indirect: .quad 0x3aa3e68
