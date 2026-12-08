#pragma once
typedef int pid_t;
struct kinfo_proc {int ki_structsize,ki_pid;char ki_comm[32];};
#define CTL_KERN 1
#define KERN_PROC 2
#define KERN_PROC_PROC 3
int sysctl(int*,unsigned,void*,size_t*,void*,size_t);
int kernel_proc_copyout(pid_t,intptr_t,void*,size_t);
int kernel_proc_copyin(pid_t,const void*,intptr_t,size_t);
int kernel_get_vmem_protection(pid_t,intptr_t,size_t);
int kernel_dynlib_handle(pid_t,const char*,uint32_t*);
intptr_t kernel_dynlib_dlsym(pid_t,uint32_t,const char*);
void usleep(unsigned);
