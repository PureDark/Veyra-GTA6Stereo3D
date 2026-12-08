.text
.hidden g6n_motion_stage

.macro stage_entry name,kind,context
.global \name
.hidden \name
.type \name,@function
\name:
    pushfq
    .irp r,rax,rcx,rdx,rsi,rdi,r8,r9,r10,r11,rbx,rbp,r12,r13,r14,r15
    push %\r
    .endr
    mov $\kind,%edi
.if \kind == 1
    /* Native 160B3C3 retains the current TLS base in RBX. */
    mov -0x28(%rbx),%rsi
.elseif \kind == 2
    /* Postfx's native graphics context; CPU recorders run in parallel. */
    mov %fs:0,%rsi
    mov -0x28(%rsi),%rsi
.else
    mov %\context,%rsi
.endif
    call .Lmotion_stage_save
    .irp r,r15,r14,r13,r12,rbp,rbx,r11,r10,r9,r8,rdi,rsi,rdx,rcx,rax
    pop %\r
    .endr
    popfq
.endm

stage_entry g6n_motion_stage_early,0,rbx
    mov %rbx,%rdi
    mov %r13d,%esi
    mov $1,%edx
    mov $1,%ecx
    jmp *0(%rip)
    .quad 0x67073d2
.size g6n_motion_stage_early,.-g6n_motion_stage_early

stage_entry g6n_motion_stage_restore,1,rbx
    /* Restore raw before alpha transmission's shared N-1 history read.
       The original incoming CL is its flag argument. Both original calls
       are replayed; 3473BF4 overwrites RAX before its first native use. */
    movzbl %cl,%edi
    call *.Lrestore_denoise(%rip)
    call *.Lrestore_finish(%rip)
    jmp *.Lrestore_resume(%rip)
.Lrestore_denoise: .quad 0x3473be0
.Lrestore_finish: .quad 0xd37800
.Lrestore_resume: .quad 0x160b7b9
.size g6n_motion_stage_restore,.-g6n_motion_stage_restore

stage_entry g6n_motion_stage_late,2,r15
    /* Both scattering / HeatHaze branches return here. Preserve native
       N-1 through alpha and TAA_Utilities, then capture and compose once. */
    mov %fs:0,%rax
    mov $0xf,%esi
    jmp *0(%rip)
    .quad 0x3c3beae
.size g6n_motion_stage_late,.-g6n_motion_stage_late

/* The aligned frame stores its own return-stack pointer. The callback may
   clobber any GPR; none of them is trusted to restore the saved machine state. */
.Lmotion_stage_save:
    mov %rsp,%r11
    and $-32,%rsp
    sub $544,%rsp
    mov %r11,520(%rsp)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups %ymm\n,(32*\n)(%rsp)
    .endr
    stmxcsr 512(%rsp)
    cld
    call g6n_motion_stage
    ldmxcsr 512(%rsp)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    vmovups (32*\n)(%rsp),%ymm\n
    .endr
    mov 520(%rsp),%rsp
    ret
