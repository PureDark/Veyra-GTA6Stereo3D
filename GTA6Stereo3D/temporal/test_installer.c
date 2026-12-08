#define G6_TEMPORAL_TEST
#include "../mod/temporal.c"
#define G6_PRIVATE_CAMERA_RANGE_TEST
#include "../mod/private_camera.h"
#undef G6_PRIVATE_CAMERA_RANGE_TEST
#include <assert.h>
#define TEST_BASE 0x200000000ull
#ifdef G6_ENABLE_VRIK
static unsigned char vrik_entry[G6V_JOB_BYTES];
static int vrik_prot;
static unsigned registration_before_extension;
static unsigned extension_transient_lookups;
#endif
#define EXPECT_PROTECT 1
static unsigned char image[G6N_MODULE_BYTES],taa[sizeof(native_taa)],jitter_entry[sizeof(native_jitter)],scale[21],viewport[sizeof(native_viewport)],frame_entry[sizeof(native_frame)];
static unsigned char observe_entry[4][32];
static unsigned char taa_select[36];
#ifdef G6_PRO_RT_EXPERIMENT
static uint64_t test_heap2_budget,test_heap2_pro_budget,test_heap2_copied,test_heap2_instance;
static unsigned char test_preset_lookup[sizeof(preset_lookup)-1],test_preset_reset[sizeof(preset_reset)-1];
#endif
static unsigned char context_entry[2][32];
#ifdef G6_ENABLE_EXTENSION_HOOKS
static unsigned char extension_entry[G6_EXTENSION_COUNT][32];
#endif
enum { RESOURCE_COUNT=sizeof(resource_entries)/sizeof(resource_entries[0]),CONSUMER_COUNT=sizeof(consumer_entries)/sizeof(consumer_entries[0]) };
static unsigned char resource_entry[RESOURCE_COUNT][32],consumer_entry[CONSUMER_COUNT][32];
static unsigned char link_code[]={0x44,0x0f,0xb6,0x47,0x01,0xb8,0x0c,0x00,0x6c,0x8a,0x41,0xc1,0xe0,0x08,0x41,0x81,0xf8,0x00,0x3f,0x00,0x00,0x75,0x3d,0x44,0x8b,0x47,0x04,0x89,0xd0,0x48,0xc1,0xea};
static unsigned char reserve_code[]=G6SYNC_RESERVE_PREFIX;
static uint64_t pool[10],got[6],heap_value,compute_ptr,link_ptr,fail_address;static int fail_after,writes,allocated,code_prot,data_prot,protect_failure,protect_calls;
static int stopped,stops,resumes,fail_resume,fail_allocate,fail_silent;
static uint64_t fail_restore_address;
static unsigned wrapper_queries,wrapper_transient_failures;
static int wrapper_prot;
static int fail_camera_stop;
static unsigned fail_host_symbol;
static int fail_reserve_exec;
static uint64_t unsafe_rip,late_signature_change;
static unsigned mapping_failure,mapping_lookups,mapping_reads;
static unsigned mapping_whole_arena;
static uint64_t mapping_failure_page;
static int stop_game(void){assert(!stopped);stopped=1;++stops;return 1;}
static int resume_game(void){assert(stopped);++resumes;if(fail_resume)return 0;stopped=0;return 1;}
static void* memory(uint64_t,size_t);
static int private_camera_begin(pid_t pid,uint64_t entry,size_t bytes){
    assert(pid==game&&entry==0x1d6c4a0ull&&bytes==24);
    if(fail_camera_stop||!private_camera_rip_safe(unsafe_rip,entry,bytes))return 0;
    if(!stop_game())return 0;
    if(late_signature_change){unsigned char* p=memory(late_signature_change,32);assert(p);p[31]^=1;}
    return 1;
}
static int private_camera_end(void){return resume_game();}
static const char* names[]={"sceVideoOutRegisterBuffers2","sceAgcDriverSetFlip","unused","unusedPad","sceAgcDriverSubmitAcb","sceVideoOutSubmitFlip","sceVideoOutGetFlipStatus","sceVideoOutSetFlipRate","sceKernelAllocateDirectMemory","sceKernelMapDirectMemory","sceKernelGetDirectMemorySize","sceKernelGetProcessTime","sceKernelUsleep","scePthreadCreate","sceKernelReleaseDirectMemory","sceKernelMunmap"};
static void* memory(uint64_t a,size_t n){
#ifdef G6_PRO_RT_EXPERIMENT
    if(a==HEAP2_BUDGET&&n==8)return &test_heap2_budget;
    if(a==HEAP2_PRO_BUDGET&&n==8)return &test_heap2_pro_budget;
    if(a==HEAP2_COPIED_BUDGET&&n==8)return &test_heap2_copied;
    if(a==HEAP2_INSTANCE&&n==8)return &test_heap2_instance;
    if(a>=0x4372cfa&&a+n<=0x4372cfa+sizeof(test_preset_lookup))return test_preset_lookup+(a-0x4372cfa);
    if(a>=0x4371ef1&&a+n<=0x4371ef1+sizeof(test_preset_reset))return test_preset_reset+(a-0x4371ef1);
#endif
    if(a>=0x66e8126&&a+n<=0x66e8126+sizeof(taa_select))return taa_select+(a-0x66e8126);
#ifdef G6_ENABLE_EXTENSION_HOOKS
    for(unsigned i=0;i<G6_EXTENSION_COUNT;++i)
        if(a>=extension_entries[i].at&&a-extension_entries[i].at<=32&&n<=32-(a-extension_entries[i].at))
            return extension_entry[i]+(a-extension_entries[i].at);
#endif
#ifdef G6_ENABLE_VRIK
    if(a>=G6V_JOB_SITE&&a-G6V_JOB_SITE<=sizeof(vrik_entry)&&n<=sizeof(vrik_entry)-(a-G6V_JOB_SITE))return vrik_entry+(a-G6V_JOB_SITE);
#endif
    struct region{uint64_t at;const void* ptr;size_t bytes;}r[]={{TEST_BASE,image,allocated?sizeof(image):0},{TAA,taa,sizeof(taa)},{JITTER,jitter_entry,sizeof(jitter_entry)},{0x66eadc0,scale,sizeof(scale)},{0x1d6c4a0,viewport,sizeof(viewport)},{0xe79b4c,frame_entry,sizeof(frame_entry)},{HEAP,&heap_value,8},{0xa7eb488,&compute_ptr,8},{0xa7eb498,&link_ptr,8},{0x800598b90ull,link_code,sizeof(link_code)},{0x80058e640ull,reserve_code,sizeof(reserve_code)-1}};
    for(unsigned i=0;i<sizeof(r)/sizeof(r[0]);++i)if(a>=r[i].at&&a-r[i].at<=r[i].bytes&&n<=r[i].bytes-(a-r[i].at))return (char*)r[i].ptr+(a-r[i].at);
    for(unsigned i=0;i<4;++i)if(a==history_entries[i].at&&n<=32)return observe_entry[i];
    for(unsigned i=0;i<2;++i)if(a==context_entries[i].at&&n<=32)return context_entry[i];
    for(unsigned i=0;i<RESOURCE_COUNT;++i)if(a==resource_entries[i].at&&n<=32)return resource_entry[i];
    for(unsigned i=0;i<CONSUMER_COUNT;++i)if(a==consumer_entries[i].at&&n<=32)return consumer_entry[i];
    for(unsigned i=0;i<6;++i)if(a==slots[i]&&n<=8)return &got[i];for(unsigned i=0;i<10;++i)if(a==0x400000ull+pools[i]&&n<=8)return &pool[i];return 0;
}
int kernel_proc_copyout(pid_t p,intptr_t a,void* out,size_t n){(void)p;assert(n<=4096-((uint64_t)a&4095));void* m=memory(a,n);if(!m)return -1;memcpy(out,m,n);return 0;}
int kernel_proc_copyin(pid_t p,const void* in,intptr_t a,size_t n){
    (void)p;assert(n<=4096-((uint64_t)a&4095));void* m=memory(a,n);if(!m)return -1;
#ifdef G6_ENABLE_VRIK
    if(a==TEST_BASE+G6V_CODE_OFFSET){
        assert(got[0]==TEST_BASE+SYMBOL_g6n_register&&code_prot==7&&data_prot==7);
#ifdef G6_ENABLE_BVH_QUERY
        unsigned ready;memcpy(&ready,image+SYMBOL_g6n_bvh_extension_ready,4);assert(!ready);
#endif
        ++registration_before_extension;
    }
#endif
    ++writes;
    if((uint64_t)a==fail_address){
        fail_address=fail_restore_address;fail_restore_address=0;
        if(fail_after)memcpy(m,in,n);
        return fail_silent?0:-1;
    }
    memcpy(m,in,n);return 0;
}
static uint64_t private_allocate(pid_t p){(void)p;assert(!stopped&&!allocated);if(fail_allocate)return 0;allocated=1;return TEST_BASE;}
int kernel_get_vmem_protection(pid_t p,intptr_t a,size_t n){
    (void)p;assert(n==1);
    if(a==0x800001000ull){
        ++wrapper_queries;
        return wrapper_queries<=wrapper_transient_failures?-1:wrapper_prot;
    }
    if((fail_host_symbol==3&&a==0x800002000ll)||(fail_reserve_exec&&a==0x80058e640ll))return 3;
    uint64_t at=(uint64_t)a;
#ifdef G6_ENABLE_VRIK
    if(at>=TEST_BASE+G6V_CODE_OFFSET&&at<TEST_BASE+G6V_DATA_OFFSET)return vrik_prot;
#endif
    if(at>=TEST_BASE&&at<TEST_BASE+G6N_MODULE_BYTES)return at<TEST_BASE+G6N_CONFIG_OFFSET?code_prot:data_prot;
    return a==TAA||a==0x9368dc6||(a>=0x800000000ll&&a<0x900000000ll)?5:-1;
}
uintptr_t kernel_get_vmem_entry(pid_t p,uintptr_t address){
    assert(p==game);++mapping_lookups;
#ifdef G6_ENABLE_VRIK
    if(extension_transient_lookups&&got[0]==TEST_BASE+offsets[0]&&image[G6V_CODE_OFFSET]==native_image[G6V_CODE_OFFSET]){
        --extension_transient_lookups;errno=EIO;return 0;
    }
#endif
    if(!allocated||address<TEST_BASE||address>=TEST_BASE+G6N_MODULE_BYTES){errno=EFAULT;return 0;}
    if(address==mapping_failure_page){
        if(mapping_failure==1){errno=EFAULT;return 0;}
        if(mapping_failure==2||mapping_failure==4){if(mapping_failure==4)mapping_failure=0;errno=EIO;return 0;}
    }
    return 0xffff800000001000ull+(mapping_whole_arena?0:(address-TEST_BASE)/0x4000*0x1000);
}
int kernel_copyout(intptr_t from,void* out,size_t bytes){
    assert(bytes==0x45);++mapping_reads;
    uint64_t offset=(uint64_t)from-0xffff800000001020ull;
    assert(!(offset&0xfff)&&offset/0x1000<G6N_MODULE_BYTES/0x4000);
    uint64_t start=TEST_BASE+offset/0x1000*0x4000,end=start+0x4000;
    if(mapping_whole_arena)end=TEST_BASE+G6N_MODULE_BYTES;
    unsigned prot=start<TEST_BASE+G6N_CONFIG_OFFSET?(unsigned)code_prot:(unsigned)data_prot;
#ifdef G6_ENABLE_VRIK
    if(start>=TEST_BASE+G6V_CODE_OFFSET&&start<TEST_BASE+G6V_DATA_OFFSET)prot=(unsigned)vrik_prot;
#endif
    if(start==mapping_failure_page&&mapping_failure==3)prot=1;
    if(start==mapping_failure_page&&mapping_failure==5)end-=0x2000;
    if(start==mapping_failure_page&&mapping_failure==6)end=TEST_BASE+G6N_MODULE_BYTES+0x4000;
    if(start==mapping_failure_page&&mapping_failure==7)start=TEST_BASE-0x4000;
    memset(out,0,bytes);memcpy(out,&start,8);memcpy((unsigned char*)out+8,&end,8);
    ((unsigned char*)out)[0x44]=(unsigned char)prot;return 0;
}
static int private_protect(pid_t p,uint64_t a,uint32_t n,uint32_t prot){
    assert(p==game&&!stopped&&a==TEST_BASE&&n==G6N_MODULE_BYTES&&prot==7);
    assert(got[0]==0x800000000ull&&code_prot==3&&data_prot==3);
    ++protect_calls;
    if(protect_failure==1)return 0;
    /* The old failure returned success while execution remained disallowed. */
    code_prot=data_prot=protect_failure==2?3:protect_failure==3?1:7;
#ifdef G6_ENABLE_VRIK
    vrik_prot=code_prot;
#endif
    return 1;
}
int kernel_dynlib_handle(pid_t p,const char* name,uint32_t* h){(void)p;*h=!strcmp(name,"libSceLibcInternal.sprx")?2:1;return 0;}
intptr_t kernel_dynlib_dlsym(pid_t p,uint32_t h,const char* name){(void)p;if(!strcmp(name,"malloc")){assert(h==2);return fail_host_symbol==1?0:0x800002000ull;}if(!strcmp(name,"free")){assert(h==2);return fail_host_symbol==2?0x1234:0x800003000ull;}assert(h==1);if(!strcmp(name,"sceKernelMprotect"))return 0x800001000ull;for(unsigned i=0;i<16;++i)if(!strcmp(name,names[i]))return 0x800000000ull+256*i;return 0;}
int sysctl(int* a,unsigned b,void* c,size_t* d,void* e,size_t f){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;return -1;}
int sceKernelGetAppInfo(pid_t p,void* i){(void)p;(void)i;return -1;}
int sceKernelSendNotificationRequest(int a,struct notification* b,size_t c,int d){(void)a;(void)b;(void)c;(void)d;return 0;}
static void seed(void){memset(image,0,sizeof(image));memcpy(taa,native_taa,sizeof(taa));memcpy(jitter_entry,native_jitter,sizeof(jitter_entry));memcpy(viewport,native_viewport,sizeof(viewport));memcpy(frame_entry,native_frame,sizeof(frame_entry));for(unsigned i=0;i<10;++i)pool[i]=STOCK;
    memcpy(taa_select,"\x41\x8b\x46\x44\x41\x3b\x46\x4c\x75\x13\x41\x8b\x46\x48\x41\x3b\x46\x50\x75\x09\x48\x8d\x3d\xcb\xc2\x97\x03\xeb\x07\x48\x8d\x3d\x08\xb5\x97\x03",36);
#ifdef G6_ENABLE_EXTENSION_HOOKS
    for(unsigned i=0;i<G6_EXTENSION_COUNT;++i){memset(extension_entry[i],0,32);memcpy(extension_entry[i],extension_entries[i].prefix,extension_entries[i].bytes);}
#endif
#ifdef G6_ENABLE_VRIK
    memcpy(vrik_entry,native_vrik_job,sizeof(vrik_entry));vrik_prot=3;registration_before_extension=0;extension_transient_lookups=0;
#endif
    memcpy(scale,"\xc4\xe2\x79\x18\x05\x23\x0c\x99\x03\xc5\xf8\x13\x87\x90\x00\x00\x00\xc3\xcc\xcc\xcc",21);
#ifdef G6_PRO_RT_EXPERIMENT
    memcpy(test_preset_lookup,preset_lookup,sizeof(test_preset_lookup));
    memcpy(test_preset_reset,preset_reset,sizeof(test_preset_reset));
    request_pro_graphics=1;
    test_heap2_budget=HEAP2_BASE_BYTES;test_heap2_pro_budget=HEAP2_PRO_BYTES;
    test_heap2_copied=test_heap2_instance=0;
#endif
    got[0]=0x800000000ull;got[1]=0x8005a2df6ull;got[2]=TAA;got[3]=0x800000300ull;got[4]=0x800000700ull;compute_ptr=0x800000400ull;link_ptr=0x800598b90ull;
    got[5]=JITTER;
    for(unsigned i=0;i<4;++i)memcpy(observe_entry[i],history_entries[i].signature,32);
    for(unsigned i=0;i<2;++i)memcpy(context_entry[i],context_entries[i].signature,32);
    for(unsigned i=0;i<RESOURCE_COUNT;++i)memcpy(resource_entry[i],resource_entries[i].signature,32);
    for(unsigned i=0;i<CONSUMER_COUNT;++i)memcpy(consumer_entry[i],consumer_entries[i].signature,32);
    heap_value=module_base=0;game=10;reserved_pid=0;fail_address=0;fail_after=writes=allocated=protect_failure=protect_calls=0;code_prot=data_prot=3;logf=stdout;
    stopped=stops=resumes=fail_resume=fail_allocate=fail_camera_stop=0;
    fail_silent=0;fail_restore_address=0;startup_rollback_failed=0;
    wrapper_queries=wrapper_transient_failures=0;
    wrapper_prot=5;
    mapping_failure=mapping_lookups=mapping_reads=mapping_whole_arena=0;mapping_failure_page=0;
    fail_host_symbol=0;fail_reserve_exec=0;unsafe_rip=late_signature_change=0;
}
static void original_hooks(void){assert(got[0]==0x800000000ull&&got[1]==0x8005a2df6ull&&got[2]==TAA&&got[3]==0x800000300ull&&got[4]==0x800000700ull&&got[5]==JITTER);}
static void original_entries(void){
#ifdef G6_ENABLE_EXTENSION_HOOKS
    for(unsigned i=0;i<G6_EXTENSION_COUNT;++i)assert(!memcmp(extension_entry[i],extension_entries[i].prefix,extension_entries[i].bytes));
#endif
#ifdef G6_ENABLE_VRIK
    assert(!memcmp(vrik_entry,native_vrik_job,sizeof(vrik_entry)));
#endif
    assert(!memcmp(viewport,native_viewport,sizeof(viewport))&&!memcmp(frame_entry,native_frame,sizeof(frame_entry))&&!stopped);
    for(unsigned i=0;i<4;++i)assert(!memcmp(observe_entry[i],history_entries[i].signature,32));
    for(unsigned i=0;i<2;++i)assert(!memcmp(context_entry[i],context_entries[i].signature,32));
    for(unsigned i=0;i<RESOURCE_COUNT;++i)assert(!memcmp(resource_entry[i],resource_entries[i].signature,32));
    for(unsigned i=0;i<CONSUMER_COUNT;++i)assert(!memcmp(consumer_entry[i],consumer_entries[i].signature,32));
}
int main(void){
#ifdef G6_PRO_RT_EXPERIMENT
    seed();request_pro_graphics=0;assert(reserve()==1&&scale[0]==0xc7);
    assert(test_heap2_budget==HEAP2_BASE_BYTES);
    for(unsigned i=0;i<10;++i)assert(pool[i]==(6060ull<<20));
    assert(!memcmp(test_preset_lookup,preset_lookup,sizeof(test_preset_lookup)));
    assert(!memcmp(test_preset_reset,preset_reset,sizeof(test_preset_reset)));
    seed();assert(reserve()==1&&graphics_key_matches(0x4372cfa,preset_lookup,sizeof(preset_lookup)-1,9,pro_graphics_key));
    assert(graphics_key_matches(0x4371ef1,preset_reset,sizeof(preset_reset)-1,22,pro_graphics_key));
    assert(test_heap2_budget==HEAP2_PRO_BYTES);
    for(unsigned i=0;i<10;++i)assert(pool[i]==(5634ull<<20));
    int successful_writes=writes;
    assert(reserve()==1&&writes==successful_writes);
    seed();test_heap2_copied=HEAP2_BASE_BYTES;assert(reserve()==-1&&!writes);
    seed();test_heap2_instance=1;assert(reserve()==-1&&!writes);
    seed();test_heap2_budget^=1;assert(reserve()==-1&&!writes);
    seed();test_heap2_pro_budget^=1;assert(reserve()==-1&&!writes);
    const uint64_t budget_sites[]={HEAP2_BUDGET,0x4371f07,0x4372d03};
    for(unsigned i=0;i<sizeof(budget_sites)/sizeof(budget_sites[0]);++i)
        for(int mode=0;mode<3;++mode){
            seed();fail_address=budget_sites[i];fail_after=mode==1;fail_silent=mode==2;
            assert(reserve()==-1&&!reserved_pid&&test_heap2_budget==HEAP2_BASE_BYTES);
            for(unsigned j=0;j<10;++j)assert(pool[j]==STOCK);
            assert(scale[0]==0xc4);
            assert(!memcmp(test_preset_lookup,preset_lookup,sizeof(test_preset_lookup)));
            assert(!memcmp(test_preset_reset,preset_reset,sizeof(test_preset_reset)));
        }
    for(unsigned i=0;i<10;++i){
        seed();fail_address=0x400000ull+pools[i];fail_silent=1;
        assert(reserve()==-1&&!reserved_pid&&test_heap2_budget==HEAP2_BASE_BYTES);
        for(unsigned j=0;j<10;++j)assert(pool[j]==STOCK);
    }
    seed();fail_address=0x4371f07;fail_restore_address=HEAP2_BUDGET;
    assert(start_install()==-1&&stopped&&!resumes&&startup_rollback_failed&&!reserved_pid);
    seed();test_preset_lookup[0]^=1;assert(reserve()==-1&&!writes);
    for(unsigned i=0;i<2;++i)for(unsigned after=0;after<2;++after){
        seed();fail_address=i?0x4372d03:0x4371f07;fail_after=after;
        assert(reserve()==-1&&!reserved_pid);
        assert(!memcmp(test_preset_reset,preset_reset,sizeof(test_preset_reset)));
        assert(!memcmp(test_preset_lookup,preset_lookup,sizeof(test_preset_lookup)));
        assert(scale[0]==0xc4);for(unsigned j=0;j<10;++j)assert(pool[j]==STOCK);
    }
#endif
    seed();taa_select[0]^=1;assert(reserve()==-1&&!writes);
    for(unsigned after=0;after<2;++after){
        seed();taa_select[8]=0xeb;fail_address=0x66e812e;fail_after=after;assert(reserve()==-1);
        assert(taa_select[8]==0xeb&&scale[0]==0xc4);for(unsigned i=0;i<10;++i)assert(pool[i]==STOCK);
    }
    seed();assert(reserve()==1&&taa_select[8]==0x75);reserved_pid=0;assert(reserve()==-1); // Pool is already reserved.
    seed();taa_select[8]=0xeb;assert(reserve()==1&&taa_select[8]==0x75);
#if defined(G6_ENABLE_BVH_QUERY) && defined(G6_ENABLE_WEAPON_AIM)
    const uint64_t controls[]={TEST_BASE+SYMBOL_g6n_bvh_extension_ready,TEST_BASE+SYMBOL_g6w_control+4};
    for(unsigned i=0;i<2;++i)for(unsigned after=0;after<2;++after){
        seed();assert(reserve()==1);fail_address=controls[i];fail_after=after;
        assert(install_early()==-1);original_hooks();original_entries();
    }
    seed();assert(start_install()==1);
    {unsigned value;memcpy(&value,image+SYMBOL_g6n_bvh_extension_ready,4);assert(value==1);
     memcpy(&value,image+SYMBOL_g6w_control+4,4);assert(value==1);
     memcpy(&value,image+SYMBOL_g6n_bvh_query,4);assert(value==0);
     memcpy(&value,image+SYMBOL_g6n_pose_observer,4);assert(value==0);}
#endif
#ifdef G6_ENABLE_EXTENSION_HOOKS
    for(unsigned i=0;i<G6_EXTENSION_COUNT;++i){
        seed();extension_entry[i][0]^=1;assert(install_early()==0&&!allocated&&!writes);original_hooks();
        for(unsigned after=0;after<2;++after){
            seed();assert(reserve()==1);fail_address=extension_entries[i].at;fail_after=after;
            assert(install_early()==-1);original_hooks();original_entries();
        }
        assert(!private_camera_rip_safe(extension_entries[i].at,0x1d6c4a0,24));
        assert(!private_camera_rip_safe(extension_entries[i].resume-1,0x1d6c4a0,24));
        assert(private_camera_rip_safe(extension_entries[i].resume,0x1d6c4a0,24));
        seed();unsafe_rip=extension_entries[i].at;assert(start_install()==-1);original_hooks();original_entries();
        seed();assert(start_install()==1);unsigned char expected[32];consumer_jump(expected,&extension_entries[i],TEST_BASE);
        assert(!memcmp(extension_entry[i],expected,extension_entries[i].bytes));
        if(extension_entries[i].preserve_rax)assert(expected[0]==0x50&&expected[1]==0x48&&expected[2]==0xb8&&expected[11]==0xff&&expected[12]==0xe0);
    }
#endif
    seed();wrapper_prot=-1;wrapper_transient_failures=2;
    assert(start_install()==1&&protect_calls==EXPECT_PROTECT&&code_prot==7&&data_prot==7&&!wrapper_queries);
#ifdef G6_ENABLE_VRIK
    assert(registration_before_extension==1); /* image upload follows registration */
#endif
    /* Match the live debugger allocation: already RWX, with no protect call. */
    seed();code_prot=data_prot=7;
#ifdef G6_ENABLE_VRIK
    vrik_prot=7;
#endif
    assert(start_install()==1&&!protect_calls&&code_same());
    struct private_mapping_result arena_mapping;
    assert(private_executable_arena(game,TEST_BASE,&arena_mapping)&&!protect_calls);
    /* Live allocation is one 512 KiB entry: two independent snapshots need
       two tree lookups, not 64 opportunities for a concurrent lookup failure. */
    mapping_whole_arena=1;mapping_lookups=mapping_reads=0;
    assert(private_verify_mapping(game,TEST_BASE,G6N_MODULE_BYTES,7,&arena_mapping)==PRIVATE_MAPPING_OK);
    assert(mapping_lookups==2&&mapping_reads==2);
    seed();mapping_whole_arena=1;assert(start_install()==1&&code_same());
    mapping_failure_page=TEST_BASE;mapping_failure=4;
    assert(private_verify_mapping(game,TEST_BASE,G6N_MODULE_BYTES,7,&arena_mapping)==PRIVATE_MAPPING_OK);
    assert(arena_mapping.attempts==2);
    for(unsigned failure=6;failure<=7;++failure){
        mapping_failure=failure;
        assert(private_verify_mapping(game,TEST_BASE,G6N_MODULE_BYTES,7,&arena_mapping)==PRIVATE_MAPPING_MISMATCH);
    }
    mapping_failure=3;
    assert(private_verify_mapping(game,TEST_BASE,G6N_MODULE_BYTES,7,&arena_mapping)==PRIVATE_MAPPING_MISMATCH);
    for(unsigned prot=1;prot<=5;prot+=4){
        seed();code_prot=data_prot=(int)prot;
#ifdef G6_ENABLE_VRIK
        vrik_prot=(int)prot;
#endif
        assert(start_install()==-1&&!protect_calls);original_hooks();original_entries();
    }
    seed();scale[0]^=1;assert(reserve()==-1&&!writes);original_hooks();
    seed();fail_address=0x66eadc0;fail_after=1;assert(reserve()==-1&&scale[0]==0xc4);for(unsigned i=0;i<10;++i)assert(pool[i]==STOCK);
    seed();assert(reserve()==1&&scale[0]==0xc7);reserved_pid=0;for(unsigned i=0;i<10;++i)pool[i]=STOCK;
#ifdef G6_PRO_RT_EXPERIMENT
    test_heap2_budget=HEAP2_BASE_BYTES;
#endif
    assert(reserve()==1&&scale[0]==0xc7);
    seed();assert(start_install()==1&&stops==1+G6_ENABLE_CAMERA_CONTROL&&resumes==stops&&!stopped);
    struct g6n_config* installed_config=(void*)(image+G6N_CONFIG_OFFSET);
    assert(installed_config->history_split==G6_ENABLE_HISTORY_SPLIT);
    assert(installed_config->host_malloc==(G6_ENABLE_HISTORY_SPLIT?0x800002000ull:0));
    assert(installed_config->host_free==(G6_ENABLE_HISTORY_SPLIT?0x800003000ull:0));
    assert(!installed_config->history_reserve); // Lazy AGC resolution happens at finish.
    if(G6_ENABLE_CAMERA_CONTROL){
        assert(got[5]==TEST_BASE+SYMBOL_g6n_jitter);
        if(G6_ENABLE_HISTORY_OBSERVE)for(unsigned i=0;i<4;++i){
            uint64_t callback;memcpy(&callback,observe_entry[i]+2,8);
            assert(observe_entry[i][0]==0x48&&callback==TEST_BASE+history_entries[i].offset);
        }
        if(G6_ENABLE_CONTEXT_OBSERVE)for(unsigned i=0;i<2;++i){
            uint64_t callback;memcpy(&callback,context_entry[i]+2,8);
            assert(context_entry[i][0]==0x48&&callback==TEST_BASE+context_entries[i].offset);
        }
        if(G6_ENABLE_HISTORY_SPLIT){
            for(unsigned i=0;i<RESOURCE_COUNT;++i){
                uint64_t callback;memcpy(&callback,resource_entry[i]+2,8);
                assert(resource_entry[i][0]==0x48&&callback==TEST_BASE+resource_entries[i].offset);
                assert(resource_entries[i].bytes==12&&resource_entries[i].resume==resource_entries[i].at+12);
            }
            for(unsigned i=0;i<CONSUMER_COUNT;++i){
                unsigned saved=consumer_entries[i].preserve_rax;
                uint64_t callback;memcpy(&callback,consumer_entry[i]+2+saved,8);
                assert(consumer_entry[i][0]==(saved?0x50:0x48)&&callback==TEST_BASE+consumer_entries[i].offset);
                assert(consumer_entry[i][saved]==0x48&&consumer_entry[i][saved+1]==0xb8);
                assert(consumer_entry[i][saved+10]==0xff&&consumer_entry[i][saved+11]==0xe0);
                assert(consumer_entries[i].bytes>=12+saved&&consumer_entries[i].bytes<=32&&consumer_entries[i].resume==consumer_entries[i].at+consumer_entries[i].bytes);
                for(unsigned padding=12+saved;padding<consumer_entries[i].bytes;++padding)assert(consumer_entry[i][padding]==0x90);
            }
        }
        assert(viewport[0]==0x48&&viewport[1]==0xb8&&viewport[10]==0xff&&viewport[11]==0xe0);
        uint64_t target=0;memcpy(&target,viewport+2,8);assert(target==TEST_BASE+SYMBOL_g6n_viewport);
        seed();fail_camera_stop=1;assert(start_install()==-1);original_hooks();assert(!memcmp(viewport,native_viewport,sizeof(viewport))&&!stopped);
    }
    if(!G6_ENABLE_CAMERA_CONTROL){assert(got[5]==JITTER);assert(!memcmp(viewport,native_viewport,sizeof(viewport)));assert(!((struct g6n_config*)(image+G6N_CONFIG_OFFSET))->viewport_update);}
    seed();fail_allocate=1;assert(start_install()==-1&&stops==1&&resumes==1&&!stopped&&!allocated);original_hooks();
    seed();fail_resume=1;assert(start_install()==-1&&!allocated&&!protect_calls);original_hooks();
    for(int failure=1;failure<=3;++failure){seed();protect_failure=failure;assert(start_install()==-1&&stops==1&&resumes==1&&!stopped);original_hooks();}
    /* Reject missing, unstable, non-executable, partial or outside pages before
       any publication, even though every preceding page is correctly mapped. */
    for(unsigned range=0;range<2;++range)for(unsigned failure=1;failure<=7;++failure){
        if(failure==4)continue;seed();mapping_failure=failure;
        mapping_failure_page=TEST_BASE+(range?G6N_MODULE_BYTES:G6N_CONFIG_OFFSET)-0x4000;
        assert(start_install()==-1&&protect_calls==0&&stops==1&&resumes==1&&!stopped);
        original_hooks();assert(!memcmp(viewport,native_viewport,sizeof(viewport))&&!memcmp(frame_entry,native_frame,sizeof(frame_entry)));
        for(unsigned i=0;i<4;++i)assert(!memcmp(observe_entry[i],history_entries[i].signature,32));
        for(unsigned i=0;i<2;++i)assert(!memcmp(context_entry[i],context_entries[i].signature,32));
        assert(mapping_lookups&&mapping_reads);
    }
    /* A transient lookup may settle; only verification reads are retried. */
    seed();mapping_failure=4;mapping_failure_page=TEST_BASE;
    assert(start_install()==1&&protect_calls==EXPECT_PROTECT&&mapping_lookups>G6N_MODULE_BYTES/0x4000*2);
    seed();heap_value=1;assert(reserve()==-1&&!writes);original_hooks();
    seed();pool[9]^=1;assert(reserve()==-1&&!writes);
    for(int failure=1;failure<=3;++failure){seed();assert(reserve()==1);protect_failure=failure;assert(install_early()==-1);original_hooks();}
    seed();assert(reserve()==1);got[2]=TAA-0x400000;assert(install_early()==0&&!allocated);got[2]=TAA;assert(install_early()==1&&allocated);assert(code_prot==7&&data_prot==7);assert(got[1]==0x8005a2df6ull&&got[3]==0x800000300ull);assert(code_same());
    for(int after=0;after<2;++after){seed();assert(reserve()==1);fail_address=slots[2];fail_after=after;assert(install_early()==-1);original_hooks();}
    if(G6_ENABLE_CAMERA_CONTROL){
        seed();jitter_entry[0]^=1;assert(install_early()==0&&!allocated&&!writes);original_hooks();
        seed();got[5]^=8;assert(install_early()==0&&!allocated&&!writes);
        for(int after=0;after<2;++after){seed();assert(reserve()==1);fail_address=slots[5];fail_after=after;assert(install_early()==-1);original_hooks();}
    }
    seed();fail_address=0x400000ull+pools[4];fail_after=1;assert(reserve()==-1);for(unsigned i=0;i<10;++i)assert(pool[i]==STOCK);original_hooks();
    if(G6_ENABLE_CAMERA_CONTROL)for(int site=0;site<2;++site)for(int after=0;after<2;++after){seed();assert(reserve()==1);fail_address=site?0xe79b4c:0x1d6c4a0;fail_after=after;assert(install_early()==-1);original_hooks();assert(!memcmp(viewport,native_viewport,sizeof(viewport))&&!memcmp(frame_entry,native_frame,sizeof(frame_entry))&&!stopped);}
    if(G6_ENABLE_HISTORY_OBSERVE){
        for(unsigned site=0;site<4;++site){
            seed();observe_entry[site][0]^=1;assert(install_early()==0&&!allocated&&!writes);original_hooks();
            seed();observe_entry[site][31]^=1;assert(install_early()==0&&!allocated&&!writes);original_hooks();
            for(int after=0;after<2;++after){
                seed();assert(reserve()==1);fail_address=history_entries[site].at;fail_after=after;
                assert(install_early()==-1);original_hooks();
                assert(!memcmp(viewport,native_viewport,sizeof(viewport))&&!memcmp(frame_entry,native_frame,sizeof(frame_entry))&&!stopped);
                for(unsigned i=0;i<4;++i)assert(!memcmp(observe_entry[i],history_entries[i].prefix,history_entries[i].bytes));
            }
        }
    }
    if(G6_ENABLE_CONTEXT_OBSERVE)for(unsigned site=0;site<2;++site){
        seed();context_entry[site][0]^=1;assert(install_early()==0&&!allocated&&!writes);original_hooks();
        seed();context_entry[site][31]^=1;assert(install_early()==0&&!allocated&&!writes);original_hooks();
        for(int after=0;after<2;++after){
            seed();assert(reserve()==1);fail_address=context_entries[site].at;fail_after=after;
            assert(install_early()==-1);original_hooks();
            assert(!memcmp(viewport,native_viewport,sizeof(viewport))&&!memcmp(frame_entry,native_frame,sizeof(frame_entry))&&!stopped);
            for(unsigned i=0;i<4;++i)assert(!memcmp(observe_entry[i],history_entries[i].prefix,history_entries[i].bytes));
            for(unsigned i=0;i<2;++i)assert(!memcmp(context_entry[i],context_entries[i].prefix,context_entries[i].bytes));
        }
    }
    if(G6_ENABLE_HISTORY_SPLIT){
        for(unsigned failure=1;failure<=3;++failure){
            seed();fail_host_symbol=failure;assert(install_early()==0&&!allocated&&!writes);original_hooks();original_entries();
        }
        for(unsigned site=0;site<RESOURCE_COUNT+CONSUMER_COUNT;++site){
            const struct history_entry* e=site<RESOURCE_COUNT?resource_entries+site:consumer_entries+site-RESOURCE_COUNT;
            unsigned char* bytes=site<RESOURCE_COUNT?resource_entry[site]:consumer_entry[site-RESOURCE_COUNT];
            /* Both the overwritten prefix and the preserved suffix are owned. */
            for(unsigned offset=0;offset<=31;offset+=31){
                seed();bytes[offset]^=1;assert(install_early()==0&&!allocated&&!writes);original_hooks();
            }
            /* Revalidate after the verified thread stop, not just configure. */
            seed();late_signature_change=e->at;assert(start_install()==-1&&!stopped);original_hooks();
            assert(bytes[31]==(unsigned char)(e->signature[31]^1));bytes[31]^=1;original_entries();
            for(int after=0;after<2;++after){
                seed();assert(reserve()==1);fail_address=e->at;fail_after=after;
                assert(install_early()==-1);original_hooks();original_entries();
            }
            /* Execute the real production range predicate at both ends. */
            assert(!private_camera_rip_safe(e->at,0x1d6c4a0,24));
            assert(!private_camera_rip_safe(e->resume-1,0x1d6c4a0,24));
            assert(private_camera_rip_safe(e->at-1,0x1d6c4a0,24));
            assert(private_camera_rip_safe(e->resume,0x1d6c4a0,24));
            seed();unsafe_rip=e->at;assert(start_install()==-1);original_hooks();original_entries();
        }
    }
#ifdef G6_ENABLE_VRIK
    seed();vrik_entry[0]^=1;assert(install_early()==0&&!allocated&&!writes);original_hooks();
    for(unsigned after=0;after<2;++after){seed();assert(reserve()==1);fail_address=G6V_JOB_SITE;fail_after=after;
        assert(install_early()==-1);original_hooks();original_entries();}
    assert(!private_camera_rip_safe(G6V_JOB_SITE,0x1d6c4a0,24));
    assert(!private_camera_rip_safe(G6V_JOB_SITE+G6V_JOB_BYTES-1,0x1d6c4a0,24));
    assert(private_camera_rip_safe(G6V_JOB_SITE+G6V_JOB_BYTES,0x1d6c4a0,24));
    seed();unsafe_rip=G6V_JOB_SITE;assert(start_install()==-1);original_hooks();original_entries();
    seed();assert(start_install()==1&&vrik_prot==7);
    image[G6V_CODE_OFFSET+123]^=1;assert(!code_same());
    seed();extension_transient_lookups=200;assert(start_install()==1&&!extension_transient_lookups);
    seed();extension_transient_lookups=5000;assert(start_install()==-1);original_hooks();original_entries();
#endif
    seed();link_ptr=0x9368dc6;assert(start_install()==1);
    struct g6n_config c;assert(rd(CFG,&c,sizeof(c))&&c.link==0x9368dc6);
    assert(!finish_link(&c)&&link_ptr==0x9368dc6); // Still unresolved: do not publish a recursive PLT callback.
    link_ptr=0x800598b90ull;assert(finish_link(&c)&&c.link==0x800598b90ull);
    assert(c.history_reserve==(G6_ENABLE_HISTORY_SPLIT?0x80058e640ull:0));
    assert(link_ptr==TEST_BASE+SYMBOL_g6n_link&&same(CFG+offsetof(struct g6n_config,link),&c.link,8));
    assert(finish_link(&c)); // A later armed-write retry must accept our already published hook.
    for(int after=0;after<2;++after){
        seed();link_ptr=0x9368dc6;assert(start_install()==1&&rd(CFG,&c,sizeof(c)));
        link_ptr=0x800598b90ull;fail_address=0xa7eb498;fail_after=after;
        assert(!finish_link(&c));assert(rd(CFG,&c,sizeof(c))&&finish_link(&c));
    }
    link_ptr=0x800598b90ull;link_code[0]^=1;assert(!finish_link(&c)&&link_ptr==0x800598b90ull);link_code[0]^=1;
    if(G6_ENABLE_HISTORY_SPLIT){
        for(unsigned offset=0;offset<=31;offset+=31){
            seed();assert(start_install()==1&&rd(CFG,&c,sizeof(c)));int before=writes;
            reserve_code[offset]^=1;assert(!finish_link(&c)&&link_ptr==0x800598b90ull&&writes==before&&!c.armed&&!c.history_reserve);reserve_code[offset]^=1;
            assert(finish_link(&c));before=writes;reserve_code[offset]^=1;
            assert(!finish_link(&c)&&writes==before);reserve_code[offset]^=1;
        }
        seed();assert(start_install()==1&&rd(CFG,&c,sizeof(c)));int before=writes;fail_reserve_exec=1;
        assert(!finish_link(&c)&&writes==before&&!c.armed&&link_ptr==0x800598b90ull);fail_reserve_exec=0;
        for(int after=0;after<2;++after){
            seed();assert(start_install()==1&&rd(CFG,&c,sizeof(c)));fail_address=CFG+offsetof(struct g6n_config,history_reserve);fail_after=after;
            assert(!finish_link(&c)&&link_ptr==0x800598b90ull&&!c.armed);
            assert(rd(CFG,&c,sizeof(c))&&finish_link(&c)&&c.history_reserve==0x80058e640ull);
        }
    }
    seed();assert(start_install()==1);struct g6n_config* active=(void*)(image+G6N_CONFIG_OFFSET);struct g6n_state* state=(void*)(image+G6N_STATE_OFFSET);
    assert(active->reserved==0);
    assert(rd(CFG,&c,sizeof(c))&&finish_link(&c));
    active->armed=1;active->session=1234;state->magic=G6N_MAGIC;state->ready=state->thread_started=1;
    for(unsigned i=0;i<5;++i)got[i]=TEST_BASE+offsets[i];link_ptr=TEST_BASE+SYMBOL_g6n_link;heap_value=1;
#ifdef G6_PRO_RT_EXPERIMENT
    test_heap2_copied=test_heap2_budget;test_heap2_instance=0xe4f0df0;
    request_pro_graphics=0; // Pending base preference must not relabel the active Pro session.
#endif
    module_base=reserved_pid=game_session=0;int before=writes,old_stops=stops;
    assert(start_install()==1&&module_base==TEST_BASE&&game_session==1234&&writes==before&&stops==old_stops);
    module_base=reserved_pid=0;
#ifdef G6_PRO_RT_EXPERIMENT
    assert(request_pro_graphics==1);
    test_heap2_budget=HEAP2_BASE_BYTES;
    assert(!adopt_owned_module()&&!module_base&&writes==before);
    test_heap2_budget=HEAP2_PRO_BYTES;
    test_heap2_copied=HEAP2_BASE_BYTES;
    assert(!adopt_owned_module()&&!module_base&&writes==before);
    test_heap2_copied=HEAP2_PRO_BYTES;
    pool[4]=RESERVED;assert(!adopt_owned_module()&&!module_base&&writes==before);
    pool[4]=graphics_pool_budget(1);
#endif
#ifdef G6_ENABLE_VRIK
    image[G6V_CODE_OFFSET]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);image[G6V_CODE_OFFSET]^=1;
    vrik_entry[0]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);vrik_entry[0]^=1;
#endif
    got[5]^=8;assert(!adopt_owned_module()&&!module_base&&writes==before);got[5]^=8;
    observe_entry[2][0]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);observe_entry[2][0]^=1;
    context_entry[1][0]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);context_entry[1][0]^=1;
    active->context_observe^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);active->context_observe^=1;
    active->history_split^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);active->history_split^=1;
    active->reserved|=2;assert(!adopt_owned_module()&&!module_base&&writes==before);active->reserved&=~2u;
    active->host_malloc^=8;assert(!adopt_owned_module()&&!module_base&&writes==before);active->host_malloc^=8;
    active->host_free^=8;assert(!adopt_owned_module()&&!module_base&&writes==before);active->host_free^=8;
    active->history_reserve^=8;assert(!adopt_owned_module()&&!module_base&&writes==before);active->history_reserve^=8;
    if(G6_ENABLE_HISTORY_SPLIT){
        reserve_code[31]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);reserve_code[31]^=1;
        fail_reserve_exec=1;assert(!adopt_owned_module()&&!module_base&&writes==before);fail_reserve_exec=0;
        active->link^=8;assert(!adopt_owned_module()&&!module_base&&writes==before);active->link^=8;
    }
    for(unsigned i=0;i<RESOURCE_COUNT;++i){resource_entry[i][0]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);resource_entry[i][0]^=1;}
    for(unsigned i=0;i<CONSUMER_COUNT;++i){consumer_entry[i][0]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);consumer_entry[i][0]^=1;}
    uint64_t callback=active->viewport_update;active->viewport_update=callback?0:TEST_BASE+SYMBOL_g6n_viewport_original;
    assert(!adopt_owned_module()&&!module_base&&writes==before);active->viewport_update=callback;
    frame_entry[0]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);frame_entry[0]^=1;
    viewport[0]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);viewport[0]^=1;
    module_base=reserved_pid=0;image[0]^=1;assert(!adopt_owned_module()&&!module_base&&writes==before);image[0]^=1;
    got[3]^=8;assert(!adopt_owned_module()&&!module_base&&writes==before);
#ifdef G6_PRO_RT_EXPERIMENT
    seed();request_pro_graphics=0;assert(start_install()==1);
    active=(void*)(image+G6N_CONFIG_OFFSET);state=(void*)(image+G6N_STATE_OFFSET);
    assert(rd(CFG,&c,sizeof(c))&&finish_link(&c));
    active->armed=1;active->session=4321;state->magic=G6N_MAGIC;state->ready=state->thread_started=1;
    for(unsigned i=0;i<5;++i)got[i]=TEST_BASE+offsets[i];
    link_ptr=TEST_BASE+SYMBOL_g6n_link;heap_value=1;
    test_heap2_copied=HEAP2_BASE_BYTES;test_heap2_instance=0xe4f0df0;
    request_pro_graphics=1;module_base=reserved_pid=0;before=writes;
    assert(adopt_owned_module()&&request_pro_graphics==0&&writes==before&&game_session==4321);
#endif
    puts("PASS private loader: startup budget transaction, heap initialization guards, active budget adoption, lazy Link resolution, owned-hook retry, identical active module adoption without writes, foreign module rejection, pool rollback, initial RW and RWX arenas, idempotent RWX acceptance, false-success rejection and history split transaction");
}
