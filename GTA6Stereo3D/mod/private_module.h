/* Allocation service supplied by the already loaded ps5debug-NG payload.
 * Localhost only; no remote command handler or listener is introduced here. */
#pragma once
#include <errno.h>
#ifndef G6_PRIVATE_MODULE_TEST
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
static int module_io(int fd,void* data,size_t n,int sending){unsigned char* p=data;while(n){ssize_t k=sending?send(fd,p,n,0):recv(fd,p,n,0);if(k<=0)return 0;p+=k;n-=k;}return 1;}
static uint64_t private_allocate(pid_t pid){
    int fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)return 0;
    struct timeval timeout={30,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
    struct sockaddr_in a={0};a.sin_len=sizeof(a);a.sin_family=AF_INET;a.sin_port=htons(744);a.sin_addr.s_addr=htonl(0x7f000001);
    uint64_t result=0;uint32_t status=0;
    struct __attribute__((packed)){uint32_t magic,command,bytes,pid;uint64_t hint;uint32_t length;} request={0xffaabbcc,0xbdaa000e,16,(uint32_t)pid,0,G6N_MODULE_BYTES};
    if(connect(fd,(struct sockaddr*)&a,sizeof(a))==0&&module_io(fd,&request,sizeof(request),1)&&module_io(fd,&status,4,0)&&status==0x80000000u&&module_io(fd,&result,8,0)){
        if(!result||result==~0ull||(result&0x3fff))result=0;
    }else result=0;
    {int saved_errno=errno;FILE* f=fopen("/data/gta6-render-debug/temporal-rpc.log","a");if(f){fprintf(f,"allocate PID %d status=%08x base=%llx bytes=%llu errno=%d; no caller resume\n",pid,status,(unsigned long long)result,(unsigned long long)G6N_MODULE_BYTES,result?0:saved_errno);fclose(f);}}
    close(fd);return result;
}
/* Same protection path as YakuzaVI's executable_arena. This command edits
 * whole VM entries: callers must first verify an exact, exclusively owned
 * allocation. Never use it for a subrange or a game's existing mapping. */
static int private_protect(pid_t pid,uint64_t address,uint32_t length,uint32_t prot){
    if(!address||(address&0x3fff)||length!=G6N_MODULE_BYTES||prot!=7||address>UINT64_MAX-length)return 0;
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if(fd<0){
        int saved_errno=errno;
        FILE* f=fopen("/data/gta6-render-debug/temporal-rpc.log","a");
        if(f){
            fprintf(f,"arena protect PID %d address=%llx bytes=%u prot=%u ok=0 errno=%d socket failed\n",
                pid,(unsigned long long)address,length,prot,saved_errno);
            fclose(f);
        }
        errno=saved_errno;
        return 0;
    }
    struct timeval timeout={30,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
    struct sockaddr_in a={0};a.sin_len=sizeof(a);a.sin_family=AF_INET;a.sin_port=htons(744);a.sin_addr.s_addr=htonl(0x7f000001);
    struct __attribute__((packed)){uint32_t magic,command,bytes,pid;uint64_t address;uint32_t length,prot;} request={0xffaabbcc,0xbdaa0008,20,(uint32_t)pid,address,length,prot};
    _Static_assert(sizeof(request)==32,"PROTECT wire packet");
    uint32_t status=0;
    int ok=connect(fd,(struct sockaddr*)&a,sizeof(a))==0&&module_io(fd,&request,sizeof(request),1)&&module_io(fd,&status,4,0)&&status==0x80000000u;
    {int saved_errno=errno;FILE* f=fopen("/data/gta6-render-debug/temporal-rpc.log","a");if(f){fprintf(f,"arena protect PID %d address=%llx bytes=%u prot=%u status=%08x ok=%d errno=%d; no target RPC\n",pid,(unsigned long long)address,length,prot,status,ok,ok?0:saved_errno);fclose(f);}}
    close(fd);return ok;
}
#endif

/* Linked SDK helper, absent from its public header. Inspect the containing
 * entry without following the next entry outside the requested range. */
uintptr_t kernel_get_vmem_entry(pid_t pid,uintptr_t address);
enum private_mapping_status {
    PRIVATE_MAPPING_OK,PRIVATE_MAPPING_ABSENT,PRIVATE_MAPPING_TRANSIENT,
    PRIVATE_MAPPING_MISMATCH,PRIVATE_MAPPING_INVALID
};
struct private_mapping_result {
    enum private_mapping_status status;
    uint64_t address,entry,start,end;
    unsigned prot,attempts;
    int error;
};
static inline struct private_mapping_result private_mapping_page(pid_t pid,uint64_t address,unsigned prot){
    struct private_mapping_result r={0};unsigned char bytes[0x45];
    r.address=address;errno=0;r.entry=kernel_get_vmem_entry(pid,(uintptr_t)address);r.error=errno;
    if(!r.entry){r.status=r.error==EFAULT?PRIVATE_MAPPING_ABSENT:PRIVATE_MAPPING_TRANSIENT;return r;}
    errno=0;
    if(kernel_copyout((intptr_t)(r.entry+0x20),bytes,sizeof(bytes))){r.error=errno;r.status=PRIVATE_MAPPING_TRANSIENT;return r;}
    memcpy(&r.start,bytes,8);memcpy(&r.end,bytes+8,8);r.prot=bytes[0x44];r.error=0;
    if(r.start>address||r.end<=address){r.status=PRIVATE_MAPPING_TRANSIENT;return r;}
    r.status=r.end<address+0x4000||r.prot!=prot?PRIVATE_MAPPING_MISMATCH:PRIVATE_MAPPING_OK;
    return r;
}
/* A VM entry describes its entire interval. Visit each distinct entry once,
 * rather than repeatedly walking the changing process VM tree for every page
 * of that same interval. Preserve per-page results for split-map validation. */
static inline void private_mapping_snapshot(pid_t pid,uint64_t address,unsigned pages,unsigned prot,struct private_mapping_result* out){
    for(unsigned i=0;i<pages;){
        struct private_mapping_result r=private_mapping_page(pid,address+(uint64_t)i*0x4000,prot);
        unsigned count=1;
        if(r.status==PRIVATE_MAPPING_OK&&!(r.end&0x3fff)){
            uint64_t covered=(r.end-r.address)/0x4000;
            if(covered>pages-i)covered=pages-i;
            if(covered)count=(unsigned)covered;
        }
        for(unsigned j=0;j<count;++j){out[i+j]=r;out[i+j].address=address+(uint64_t)(i+j)*0x4000;}
        i+=count;
    }
}
/* Two complete snapshots must agree, including entry identities and bounds.
 * Require exact allocation coverage: no containing entry may extend outside
 * this owned arena, since the PROTECT command cannot split VM entries.
 * Retry reads only. ABSENT means repeated EFAULT lookup, not a held VM lock. */
static inline enum private_mapping_status private_verify_mapping(pid_t pid,uint64_t address,uint64_t length,unsigned prot,struct private_mapping_result* result){
    struct private_mapping_result a[G6N_MODULE_BYTES/0x4000],b[G6N_MODULE_BYTES/0x4000],r={0};
    r.status=PRIVATE_MAPPING_INVALID;r.address=address;
    if(!result)return r.status;
    if(!address||!length||(address&0x3fff)||(length&0x3fff)||length>G6N_MODULE_BYTES||address>UINT64_MAX-length||prot>7){*result=r;return r.status;}
    unsigned pages=(unsigned)(length/0x4000);
    for(unsigned attempt=1;attempt<=3;++attempt){
        private_mapping_snapshot(pid,address,pages,prot,a);
        private_mapping_snapshot(pid,address,pages,prot,b);
        int stable=1;unsigned failed=pages;
        for(unsigned i=0;i<pages;++i){
            if(a[i].status!=b[i].status||a[i].entry!=b[i].entry||a[i].start!=b[i].start||a[i].end!=b[i].end||a[i].prot!=b[i].prot||
               a[i].status==PRIVATE_MAPPING_TRANSIENT||b[i].status==PRIVATE_MAPPING_TRANSIENT){r=b[i];stable=0;break;}
            if(b[i].status==PRIVATE_MAPPING_OK&&(b[i].start<address||b[i].end>address+length))b[i].status=PRIVATE_MAPPING_MISMATCH;
            if(failed==pages&&b[i].status!=PRIVATE_MAPPING_OK)failed=i;
        }
        if(stable){r=b[failed==pages?0:failed];r.attempts=attempt;*result=r;return r.status;}
        r.status=PRIVATE_MAPPING_TRANSIENT;r.attempts=attempt;
    }
    *result=r;return r.status;
}
/* The debugger allocator may return an already executable arena (7), whereas
 * a plain anonymous mmap starts RW (3). Match YakuzaVI's idempotent handling:
 * accept verified RWX directly, promote only a verified owned RW allocation. */
static inline int private_executable_arena(pid_t pid,uint64_t address,struct private_mapping_result* result){
    if(private_verify_mapping(pid,address,G6N_MODULE_BYTES,7,result)==PRIVATE_MAPPING_OK)return 1;
    if(private_verify_mapping(pid,address,G6N_MODULE_BYTES,3,result)!=PRIVATE_MAPPING_OK)return 0;
    if(!private_protect(pid,address,G6N_MODULE_BYTES,7))return 0;
    return private_verify_mapping(pid,address,G6N_MODULE_BYTES,7,result)==PRIVATE_MAPPING_OK;
}
