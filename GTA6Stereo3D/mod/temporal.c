/* SPDX-License-Identifier: GPL-3.0-only
 * Persistent Stereo3D loader. A private PIC module owns its code/config/state.
 * Game writes are restricted to validated pool constants and import/vtable slots.
 */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#ifndef G6_TEMPORAL_TEST
#include <unistd.h>
#include <signal.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <ps5/kernel.h>
#else
#include "manual_test_platform.h"
static uint64_t private_allocate(pid_t);
static int private_protect(pid_t,uint64_t,uint32_t,uint32_t);
static int private_camera_begin(pid_t,uint64_t,size_t);
static int private_camera_end(void);
static int stop_game(void);
static int resume_game(void);
#endif
#include "../temporal/native.h"
#ifdef G6_ENABLE_VRIK
#include "../temporal/vrik_native.h"
static const unsigned char native_vrik_job[G6V_JOB_BYTES]=G6V_JOB_ORIGINAL;
#endif
#ifndef G6_ENABLE_CAMERA_CONTROL
#define G6_ENABLE_CAMERA_CONTROL 1
#endif
#ifndef G6_ENABLE_HISTORY_OBSERVE
#define G6_ENABLE_HISTORY_OBSERVE 0
#endif
#ifndef G6_ENABLE_CONTEXT_OBSERVE
#define G6_ENABLE_CONTEXT_OBSERVE 0
#endif
#ifndef G6_ENABLE_HISTORY_SPLIT
#define G6_ENABLE_HISTORY_SPLIT 0
#endif
#if G6_ENABLE_HISTORY_SPLIT && (!G6_ENABLE_CAMERA_CONTROL || !G6_ENABLE_HISTORY_OBSERVE || !G6_ENABLE_CONTEXT_OBSERVE)
#error "history split requires camera, history and context hooks"
#endif
#include "../temporal/history_observe_entries.h"
#include "../temporal/context_observe_entries.h"
#include "../temporal/history_resource_hooks.h"
#include "../temporal/history_native_entries.h"
#include "../temporal/motion_stage_hooks.h"
#include "../temporal/motion_blur_entries.h"
#include "../temporal/history_shadow_entries.h"
#include "../temporal/history_gpu_sync.h"
#ifndef G6_TEMPORAL_IMAGES
#define G6_TEMPORAL_IMAGES "temporal_images.h"
#endif
#include G6_TEMPORAL_IMAGES
struct history_entry {uint64_t at,resume,offset;const unsigned char* prefix;size_t bytes;const unsigned char* signature;unsigned preserve_rax;};
#define HISTORY_ENTRY(kind,tag,symbol,at,resume,prefix) {at,resume,SYMBOL_##symbol,(const unsigned char*)prefix,sizeof(prefix)-1,native_##symbol,0},
#define MOTION_BLUR_ENTRY(kind,tag,symbol,at,resume,prefix) {at,resume,SYMBOL_##symbol,(const unsigned char*)prefix,sizeof(prefix)-1,native_##symbol,1},
static const struct history_entry history_entries[]={G6H_OBSERVE_ENTRIES(HISTORY_ENTRY)};
static const struct history_entry context_entries[]={G6X_OBSERVE_ENTRIES(HISTORY_ENTRY)};
static const struct history_entry resource_entries[]={G6R_RESOURCE_ENTRIES(HISTORY_ENTRY)};
static const struct history_entry consumer_entries[]={G6N_HISTORY_ENTRIES(HISTORY_ENTRY) G6MS_ENTRIES(HISTORY_ENTRY) G6MB_ENTRIES(MOTION_BLUR_ENTRY) G6SH_ENTRIES(MOTION_BLUR_ENTRY)};
#undef MOTION_BLUR_ENTRY
#undef HISTORY_ENTRY
#include "../temporal/extension_entries.h"
#ifdef G6_TEMPORAL_TEST
#define G6_PRIVATE_MODULE_TEST
int kernel_copyout(intptr_t,void*,size_t);
#endif
#include "private_module.h"
#ifndef G6_TEMPORAL_TEST
#include "private_camera.h"
#endif
#define HEAP 0xe7d1f20ull
#define STOCK 0x185c00000ull
#define RESERVED (STOCK-2*G6N_ALLOCATION_BYTES)
#define TAA 0x66eae60ull
#define JITTER 0x66eab90ull
#define CFG (module_base+G6N_CONFIG_OFFSET)
#define STATE (module_base+G6N_STATE_OFFSET)
static const uint32_t pools[10]={0xc7a3e1,0xc7a627,0x148f3b7,0x64a230e,0x67a2cf2,0x8480de4,0x84811d7,0x85443a4,0x8b032ec,0x8b03968};
static const uint64_t slots[6]={0xa7eaa28,0x8005b4aa0,0xa74c548,0xa7ea780,0xa7eaab8,0xa74c528};
static const uint64_t offsets[6]={SYMBOL_g6n_register,SYMBOL_g6n_setflip,SYMBOL_g6n_taa,SYMBOL_g6n_pad,SYMBOL_g6n_rate,SYMBOL_g6n_jitter};
static int startup_rollback_failed;
static pid_t game,reserved_pid;static uint64_t module_base;static FILE* logf;static const char* reason;
static uint64_t game_session;
static int stop_game(void);
static int resume_game(void);
int sceKernelGetAppInfo(pid_t,void*);
struct notification{char reserved[45],message[3075];};
int sceKernelSendNotificationRequest(int,struct notification*,size_t,int);
static void note(const char* message){struct notification n={0};snprintf(n.message,sizeof(n.message),"GTA6 Stereo3D: %s",message);sceKernelSendNotificationRequest(0,&n,sizeof(n),0);}
static void logline(const char* message){fprintf(logf,"PID %d: %s\n",game,message);fflush(logf);}
static void log_mapping(const char* label,unsigned expected,const struct private_mapping_result* r){
    static const char* names[]={"ok","absent","transient","mismatch","invalid"};
    fprintf(logf,"PID %d: protection %s status=%s address=%llx entry=%llx range=%llx-%llx actual=%x expected=%x attempts=%u errno=%d\n",
        game,label,names[r->status],(unsigned long long)r->address,(unsigned long long)r->entry,
        (unsigned long long)r->start,(unsigned long long)r->end,r->prot,expected,r->attempts,r->error);fflush(logf);
}
static int rd(uint64_t a,void* b,size_t n){unsigned char* p=b;while(n){size_t k=4096-(a&4095);if(k>n)k=n;if(kernel_proc_copyout(game,(intptr_t)a,p,k))return 0;a+=k;p+=k;n-=k;}return 1;}
static int same(uint64_t a,const void* b,size_t n){unsigned char t[256];const unsigned char* p=b;while(n){size_t k=n<sizeof(t)?n:sizeof(t);if(!rd(a,t,k)||memcmp(t,p,k))return 0;a+=k;p+=k;n-=k;}return 1;}
static int wr(uint64_t a,const void* b,size_t n){const unsigned char* p=b;while(n){size_t k=4096-(a&4095);if(k>n)k=n;if(kernel_proc_copyin(game,p,(intptr_t)a,k)||!same(a,p,k))return 0;a+=k;p+=k;n-=k;}return 1;}
static int zeroed(uint64_t a,size_t n){unsigned char b[256]={0};while(n){size_t k=n<sizeof(b)?n:sizeof(b);if(!same(a,b,k))return 0;a+=k;n-=k;}return 1;}
#ifndef G6_TEMPORAL_TEST
#include "camera_network.h"
#endif
static int code_same(void){return module_base&&same(module_base,native_image,G6N_CONFIG_OFFSET)
#ifdef G6_ENABLE_VRIK
    &&same(module_base+G6V_CODE_OFFSET,native_image+G6V_CODE_OFFSET,G6V_DATA_OFFSET-G6V_CODE_OFFSET)
#endif
    ;}
#ifdef G6_ENABLE_VRIK
static int extension_identity(struct private_mapping_result* mapping){
    for(unsigned attempt=0;attempt<5;++attempt){
        int mapped=private_verify_mapping(game,module_base,G6N_MODULE_BYTES,7,mapping)==PRIVATE_MAPPING_OK;
        int identical=mapped&&code_same();
        if(identical)return 1;
        log_mapping("extension identity retry",7,mapping);
        if(mapping->status==PRIVATE_MAPPING_MISMATCH||mapping->status==PRIVATE_MAPPING_INVALID)return 0;
#ifndef G6_TEMPORAL_TEST
        if(attempt<4)usleep(5000);
#endif
    }
    return 0;
}
#endif
static uint64_t resolve(const char* module,const char* name){uint32_t h;if(kernel_dynlib_handle(game,module,&h))return 0;intptr_t p=kernel_dynlib_dlsym(game,h,name);return p>0?(uint64_t)p:0;}
static int executable(uint64_t p){
    if(!p)return 0;
    for(unsigned attempt=0;attempt<5;++attempt){
        int prot=kernel_get_vmem_protection(game,(intptr_t)p,1);
        if(prot>=0)return (prot&4)!=0;
#ifndef G6_TEMPORAL_TEST
        if(attempt<4)usleep(2000);
#endif
    }
    return 0;
}
static int verified_link(uint64_t address){
    static const unsigned char prefix[]={0x44,0x0f,0xb6,0x47,0x01,0xb8,0x0c,0x00,0x6c,0x8a,0x41,0xc1,0xe0,0x08,0x41,0x81,0xf8,0x00,0x3f,0x00,0x00,0x75,0x3d,0x44,0x8b,0x47,0x04,0x89,0xd0,0x48,0xc1,0xea};
    return executable(address)&&same(address,prefix,sizeof(prefix));
}
static uint64_t verified_history_reserve(uint64_t link){
    static const unsigned char prefix[]=G6SYNC_RESERVE_PREFIX;
    if(link<G6SYNC_RESERVE_FROM_LINK)return 0;
    uint64_t address=link-G6SYNC_RESERVE_FROM_LINK;
    return executable(address)&&same(address,prefix,sizeof(prefix)-1)?address:0;
}
static pid_t find_game(void){
    int mib[4]={CTL_KERN,KERN_PROC,KERN_PROC_PROC,0};size_t n=0;if(sysctl(mib,4,0,&n,0,0))return 0;
    unsigned char* list=malloc(n);if(!list)return 0;if(sysctl(mib,4,list,&n,0,0)){free(list);return 0;}pid_t found=0;
    for(unsigned char* p=list;p<list+n;){struct kinfo_proc* k=(struct kinfo_proc*)p;
        if(k->ki_structsize<=0||p+k->ki_structsize>list+n)break;p+=k->ki_structsize;if(strncmp(k->ki_comm,"eboot.bin",9))continue;
        unsigned char info[256]={0};if(sceKernelGetAppInfo(k->ki_pid,info))continue;
        for(unsigned j=0;j+10<=sizeof(info);++j)if(!memcmp(info+j,"PPSA38500",10)){found=k->ki_pid;break;}if(found)break;
    }free(list);return found;
}
#ifdef G6_PRO_RT_EXPERIMENT
// PPSA38500 01.002.001. Both immediates are graphics preset keys.
// Neither the hardware query nor the renderer's traversal format is changed.
static const unsigned char preset_lookup[] =
    "\x83\xf8\x03\xb8\xbe\xba\xfe\xca\xbe\x0d\xd0\xfe\xca\x48\x89\xdf\x4c\x89\xe2\x0f\x44\xf0\x41\x89\xb4\x24\x98\x06\x00\x00";
static const unsigned char preset_reset[] =
    "\x84\xc0\x74\x0c\xc7\x83\x98\x06\x00\x00\xbe\xba\xfe\xca\xeb\x0a\xc7\x83\x98\x06\x00\x00\x0d\xd0\xfe\xca";
static const uint32_t base_graphics_key=0xcafed00d,pro_graphics_key=0xcafebabe;
static int request_pro_graphics=1;
#define HEAP2_BUDGET 0xa165728ull
#define HEAP2_PRO_BUDGET 0xa165778ull
#define HEAP2_COPIED_BUDGET 0xe4eefb0ull
#define HEAP2_INSTANCE 0xeb911c0ull
#define HEAP2_BASE_BYTES (2718ull << 20)
#define HEAP2_PRO_BYTES (3143ull << 20)
static uint64_t graphics_pool_budget(int pro){
    uint64_t extra=pro?HEAP2_PRO_BYTES-HEAP2_BASE_BYTES:0;
    uint64_t deduction=(2*G6N_ALLOCATION_BYTES+extra+0x1fffffull)&~0x1fffffull;
    return STOCK-deduction;
}
static int graphics_budget_matches(int pro,int initialized){
    uint64_t budget=pro?HEAP2_PRO_BYTES:HEAP2_BASE_BYTES;
    uint64_t pool=graphics_pool_budget(pro);
    if(!same(HEAP2_BUDGET,&budget,8))return 0;
    if(initialized&&!same(HEAP2_COPIED_BUDGET,&budget,8))return 0;
    for(unsigned i=0;i<10;++i)if(!same(0x400000ull+pools[i],&pool,8))return 0;
    return 1;
}
static void report_graphics(const struct g6n_state* state){
    uint64_t manager,settings,vtable,get_settings;
    uint32_t gi,bvh,directional,local,target_us;unsigned char lod,bvh8;
    if(!rd(0xeb6f510,&manager,8)||!manager||!rd(manager+8,&settings,8)||!settings||
       !rd(settings,&vtable,8)||!vtable||!rd(vtable+0x50,&get_settings,8)||get_settings!=0x212b6b0||
       !rd(settings+0xc6c,&gi,4)||!rd(settings+0xcbc,&bvh,4)||
       !rd(settings+0xd4c,&directional,4)||!rd(settings+0xd50,&local,4)||
       !rd(settings+0xd54,&lod,1)||!rd(0xebc2180,&bvh8,1)||!rd(0xe7be220,&target_us,4)){
        logline("STEREO_RT active settings unavailable; sample unverified");return;
    }
    fprintf(logf,"STEREO_RT active requested=%s gi=%u bvh=%u directional=%u local=%u lod=%u bvh8=%u target_us=%u scene=%ux%u\n",
        request_pro_graphics?"pro":"base",gi,bvh,directional,local,lod,bvh8,target_us,state->dims[0],state->dims[1]);
    uint64_t budget=0,instance=0;
    if(rd(HEAP2_COPIED_BUDGET,&budget,8)&&rd(HEAP2_INSTANCE,&instance,8)&&instance)
        fprintf(logf,"STEREO_RT heap2 initialized_budget_mib=%llu budget_match=%d\n",
                (unsigned long long)(budget>>20),graphics_budget_matches(request_pro_graphics,1));
    else logline("STEREO_RT heap2 runtime budget unavailable");
    fflush(logf);
}
static int graphics_key_matches(uint64_t start,const unsigned char* stock,size_t size,size_t key,uint32_t value){
    unsigned char expected[32];
    if(size>sizeof(expected)||key+sizeof(value)>size)return 0;
    memcpy(expected,stock,size);memcpy(expected+key,&value,sizeof(value));
    return same(start,expected,size);
}
#endif
static int reserve(void){
    startup_rollback_failed=0;
    uint64_t heap=0;if(!rd(HEAP,&heap,8)||!same(TAA,native_taa,sizeof(native_taa))){reason="waiting for supported executable";return 0;}
    if(reserved_pid==game)return 1;
    if(heap){reason="game heap already initialized; waiting for next launch";return -1;}
    for(unsigned i=0;i<10;++i){uint64_t v=STOCK;if(!same(0x400000ull+pools[i],&v,8)){reason="main pool signatures differ";return -1;}}
    // VI-Patch v1.9.1 PPSA38500 g1: TAA2U::Update fixes both scale axes to .5.
    // Validate ownership before any mutation; accept that exact existing patch.
    static const unsigned char original_scale[21]={0xc4,0xe2,0x79,0x18,0x05,0x23,0x0c,0x99,0x03,0xc5,0xf8,0x13,0x87,0x90,0,0,0,0xc3,0xcc,0xcc,0xcc};
    static const unsigned char scale1080[21]={0xc7,0x87,0x90,0,0,0,0,0,0,0x3f,0xc7,0x87,0x94,0,0,0,0,0,0,0x3f,0xc3};
    static const unsigned char taa_select_stock[36]={0x41,0x8b,0x46,0x44,0x41,0x3b,0x46,0x4c,0x75,0x13,0x41,0x8b,0x46,0x48,0x41,0x3b,0x46,0x50,0x75,0x09,0x48,0x8d,0x3d,0xcb,0xc2,0x97,0x03,0xeb,0x07,0x48,0x8d,0x3d,0x08,0xb5,0x97,0x03};
    unsigned char taa_select[36];memcpy(taa_select,taa_select_stock,sizeof(taa_select));taa_select[8]=0xeb;
    int select_was_stock=same(0x66e8126,taa_select_stock,sizeof(taa_select));
    if(!select_was_stock&&!same(0x66e8126,taa_select,sizeof(taa_select))){reason="TAA material selector signature differs";return -1;}
    int scale_was_stock=same(0x66eadc0,original_scale,sizeof(original_scale));
    if(!scale_was_stock&&!same(0x66eadc0,scale1080,sizeof(scale1080))){reason="render scale is owned by a different patch";return -1;}
#ifdef G6_PRO_RT_EXPERIMENT
    uint64_t zero=0,base_budget=HEAP2_BASE_BYTES,pro_budget=HEAP2_PRO_BYTES;
    if(!same(HEAP2_COPIED_BUDGET,&zero,8)||!same(HEAP2_INSTANCE,&zero,8)){
        reason="heap 2 initialization already started; restart required";return -1;
    }
    if(!same(HEAP2_BUDGET,&base_budget,8)||!same(HEAP2_PRO_BUDGET,&pro_budget,8)){
        reason="heap 2 platform budget signatures differ";return -1;
    }
    int stock_preset=same(0x4372cfa,preset_lookup,sizeof(preset_lookup)-1)&&
                     same(0x4371ef1,preset_reset,sizeof(preset_reset)-1);
    if(!stock_preset&&(!request_pro_graphics||
       !graphics_key_matches(0x4372cfa,preset_lookup,sizeof(preset_lookup)-1,9,pro_graphics_key)||
       !graphics_key_matches(0x4371ef1,preset_reset,sizeof(preset_reset)-1,22,pro_graphics_key))){
        reason="unexpected graphics preset selector; Pro test skipped";return -1;
    }
#endif
    uint64_t pool_budget=RESERVED;
#ifdef G6_PRO_RT_EXPERIMENT
    pool_budget=graphics_pool_budget(request_pro_graphics);
#endif
    // All signatures and initialization guards have passed while the game is stopped.
    // Reduce the donor pool before enlarging heap 2.
    for(unsigned i=0;i<10;++i)
        if(!wr(0x400000ull+pools[i],&pool_budget,8)||
           !same(0x400000ull+pools[i],&pool_budget,8))goto rollback;
    if(scale_was_stock&&
       (!wr(0x66eadc0,scale1080,sizeof(scale1080))||
        !same(0x66eadc0,scale1080,sizeof(scale1080))))goto rollback;
    // Restore the game's size-dependent TAA material choice.
    if(!select_was_stock&&
       (!wr(0x66e812e,taa_select_stock+8,2)||
        !same(0x66e812e,taa_select_stock+8,2)))goto rollback;
#ifdef G6_PRO_RT_EXPERIMENT
    if(request_pro_graphics){
        if(!wr(HEAP2_BUDGET,&pro_budget,8)||!same(HEAP2_BUDGET,&pro_budget,8))goto rollback;
        if(stock_preset&&
           (!wr(0x4371f07,&pro_graphics_key,4)||!same(0x4371f07,&pro_graphics_key,4)||
            !wr(0x4372d03,&pro_graphics_key,4)||!same(0x4372d03,&pro_graphics_key,4)))goto rollback;
    }
    if(!graphics_budget_matches(request_pro_graphics,0))goto rollback;
    logline(request_pro_graphics?"Stereo requests stock Pro graphics preset; native hardware selection retained":
                                 "Stereo base graphics control; native hardware selection retained");
    fprintf(logf,"STEREO_RT budget configured heap2_mib=%llu main_mib=%llu stereo_mib=%llu readback=ok\n",
            (unsigned long long)((request_pro_graphics?pro_budget:base_budget)>>20),
            (unsigned long long)(pool_budget>>20),(unsigned long long)((2*G6N_ALLOCATION_BYTES)>>20));
#endif
    reserved_pid=game;
    char reservation[128];
    snprintf(reservation,sizeof(reservation),"reserved %llu MiB before heap initialization (%llu MiB per Stereo allocation)",
             (unsigned long long)((STOCK-pool_budget)>>20),(unsigned long long)(G6N_ALLOCATION_BYTES>>20));
    logline(reservation);return 1;
rollback:
    {
        int restored=1;
#ifdef G6_PRO_RT_EXPERIMENT
        if(request_pro_graphics){
            restored&=wr(HEAP2_BUDGET,&base_budget,8);
            restored&=same(HEAP2_BUDGET,&base_budget,8);
            if(stock_preset){
                restored&=wr(0x4371f07,&base_graphics_key,4);
                restored&=same(0x4371f07,&base_graphics_key,4);
                restored&=wr(0x4372d03,&base_graphics_key,4);
                restored&=same(0x4372d03,&base_graphics_key,4);
            }
        }
#endif
        if(!select_was_stock){
            restored&=wr(0x66e812e,taa_select+8,2);
            restored&=same(0x66e812e,taa_select+8,2);
        }
        if(scale_was_stock){
            restored&=wr(0x66eadc0,original_scale,sizeof(original_scale));
            restored&=same(0x66eadc0,original_scale,sizeof(original_scale));
        }
        for(unsigned i=0;i<10;++i){
            uint64_t value=STOCK;
            restored&=wr(0x400000ull+pools[i],&value,8);
            restored&=same(0x400000ull+pools[i],&value,8);
        }
        startup_rollback_failed=!restored;
        reason=restored?"startup budget transaction failed; original state restored":
                        "startup budget rollback failed; game remains stopped; restart required";
        return -1;
    }
}

static int configure(struct g6n_config* c){
#ifdef G6_ENABLE_EXTENSION_HOOKS
    for(unsigned i=0;i<G6_EXTENSION_COUNT;++i)
        if(!same(extension_entries[i].at,extension_entries[i].prefix,extension_entries[i].bytes))return 0;
#endif
#ifdef G6_ENABLE_VRIK
    if(!same(G6V_JOB_SITE,native_vrik_job,sizeof(native_vrik_job)))return 0;
#endif
    if(G6_ENABLE_CAMERA_CONTROL&&!same(0x1d6c4a0ull,native_viewport,sizeof(native_viewport)))return 0;
    if(G6_ENABLE_CAMERA_CONTROL&&!same(0xe79b4cull,native_frame,sizeof(native_frame)))return 0;
    if(G6_ENABLE_CAMERA_CONTROL&&!same(JITTER,native_jitter,sizeof(native_jitter)))return 0;
    if(G6_ENABLE_HISTORY_OBSERVE)for(unsigned i=0;i<4;++i)
        if(!same(history_entries[i].at,history_entries[i].signature,32))return 0;
    if(G6_ENABLE_CONTEXT_OBSERVE)for(unsigned i=0;i<2;++i)
        if(!same(context_entries[i].at,context_entries[i].signature,32))return 0;
    if(G6_ENABLE_HISTORY_SPLIT){
        for(unsigned i=0;i<sizeof(resource_entries)/sizeof(resource_entries[0]);++i)if(!same(resource_entries[i].at,resource_entries[i].signature,32))return 0;
        for(unsigned i=0;i<sizeof(consumer_entries)/sizeof(consumer_entries[0]);++i)if(!same(consumer_entries[i].at,consumer_entries[i].signature,32))return 0;
    }
    memset(c,0,sizeof(*c));c->magic=G6N_MAGIC;c->code=module_base;c->code_bytes=sizeof(native_image);c->shader_bytes=sizeof(shader_image);c->marker_offset=MARKER_OFFSET;
    c->reg=resolve("libSceVideoOut.sprx","sceVideoOutRegisterBuffers2");c->setflip=resolve("libSceAgcDriver.sprx","sceAgcDriverSetFlip");c->taa=TAA;
    c->flip=resolve("libSceVideoOut.sprx","sceVideoOutSubmitFlip");c->status=resolve("libSceVideoOut.sprx","sceVideoOutGetFlipStatus");c->rate=resolve("libSceVideoOut.sprx","sceVideoOutSetFlipRate");
    c->alloc=resolve("libkernel.sprx","sceKernelAllocateDirectMemory");c->map=resolve("libkernel.sprx","sceKernelMapDirectMemory");c->size=resolve("libkernel.sprx","sceKernelGetDirectMemorySize");
    c->time=resolve("libkernel.sprx","sceKernelGetProcessTime");c->sleep=resolve("libkernel.sprx","sceKernelUsleep");c->thread=resolve("libkernel.sprx","scePthreadCreate");
    c->release=resolve("libkernel.sprx","sceKernelReleaseDirectMemory");c->unmap=resolve("libkernel.sprx","sceKernelMunmap");
    if(!rd(0xa7eb488,&c->compute,8)||!rd(slots[3],&c->pad,8))return 0;
    const uint64_t* f=&c->reg;for(unsigned i=0;i<16;++i)if(!executable(f[i]))return 0;
    // Optional native mip bias requires the exact supported TAA2U field ABI.
    // Signature mismatch disables this addition without blocking transport.
    static const unsigned char mode[]={0x41,0x8b,0x86,0xa8,0,0,0,0x85,0xc0};
    static const unsigned char manual[]={0x83,0xf8,0x02,0x75,0x17,0xc4,0xc1,0x7a,0x10,0x86,0xb0,0,0,0};
    c->mip_bias_enabled=same(0x66ebac5,mode,sizeof(mode))&&same(0x66ecea0,manual,sizeof(manual));
    c->mip_bias_bits=G6_MIP_BIAS_BITS;
    if(!rd(0xa7eb498,&c->link,8)||!executable(c->link))return 0;
    c->session=game_session;c->viewport_update=G6_ENABLE_CAMERA_CONTROL?module_base+SYMBOL_g6n_viewport_original:0;
    c->scene_global=G6_ENABLE_CAMERA_CONTROL?0xdc26970ull:0;
    c->jitter=JITTER;
    c->jitter_context=G6_ENABLE_CAMERA_CONTROL?0xb7d2db0ull:0;
    c->jitter_slots=G6_ENABLE_CAMERA_CONTROL?0xeab6fe8ull:0;
    c->history_observe=G6_ENABLE_HISTORY_OBSERVE;
    c->context_observe=G6_ENABLE_CONTEXT_OBSERVE;
    c->history_split=G6_ENABLE_HISTORY_SPLIT;
    c->reserved=0;
    if(G6_ENABLE_HISTORY_SPLIT){
        c->host_malloc=resolve("libSceLibcInternal.sprx","malloc");
        c->host_free=resolve("libSceLibcInternal.sprx","free");
        if(!executable(c->host_malloc)||!executable(c->host_free))return 0;
    }
    return 1;
}
static void camera_jump(unsigned char jump[24],uint64_t target){
    // Reading an inline FF25 target from the native code page faults on this
    // game even though the VM map reports RX. Immediate operands are fetched
    // as instructions. RAX is overwritten by the original body before use.
    memset(jump,0x90,24);jump[0]=0x48;jump[1]=0xb8;memcpy(jump+2,&target,8);
    jump[10]=0xff;jump[11]=0xe0;
}
static void consumer_jump(unsigned char jump[32],const struct history_entry* entry,uint64_t base){
    uint64_t target=base+entry->offset;
    memset(jump,0x90,32);
    if(entry->preserve_rax){
        /* Native pages are execute-only. Save RAX on the stack; the private
           entry restores it before saving its complete native register state. */
        jump[0]=0x50;jump[1]=0x48;jump[2]=0xb8;memcpy(jump+3,&target,8);
        jump[11]=0xff;jump[12]=0xe0;
    }else camera_jump(jump,target);
}
#if defined(G6_TRACE_CAMERA_STARTUP) && G6_TRACE_CAMERA_STARTUP
static void trace_camera_startup(void){
    unsigned char go=0;
    if(!camera_command(0xbdbb0010,&go,1)){logline("camera trace could not continue");return;}
    fd_set readers;FD_ZERO(&readers);FD_SET(camera_events,&readers);struct timeval timeout={8,0};
    if(select(camera_events+1,&readers,0,0,&timeout)!=1){logline("camera startup trace: no exception in 8 seconds");return;}
    unsigned char event[0x4a0]={0};
    setsockopt(camera_events,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
    if(!module_io(camera_events,event,sizeof(event),0)){logline("camera startup trace: incomplete exception packet");return;}
    FILE* f=fopen("/data/gta6-render-debug/camera-startup-fault.bin","wb");if(f){fwrite(event,1,sizeof(event),f);fclose(f);}
    uint32_t tid,status,trap,error;uint64_t rip,rsp;
    memcpy(&tid,event,4);memcpy(&status,event+4,4);memcpy(&trap,event+48+120,4);memcpy(&error,event+48+128,4);
    memcpy(&rip,event+48+136,8);memcpy(&rsp,event+48+160,8);
    fprintf(logf,"camera startup fault: tid=%u status=%x rip=%llx rsp=%llx trap=%u error=%u module=%llx\n",tid,status,(unsigned long long)rip,(unsigned long long)rsp,trap,error,(unsigned long long)module_base);fflush(logf);
    unsigned char stack[512];if(rd(rsp,stack,sizeof(stack))){f=fopen("/data/gta6-render-debug/camera-startup-stack.bin","wb");if(f){fwrite(stack,1,sizeof(stack),f);fclose(f);}}
}
#endif
/* Register/TAA/rate and the optional jitter slot need early publication. SetFlip is a lazy import and
 * cannot be awaited before buffer registration. Pad is chained after startup. */
static int install_early(void){
    struct g6n_config c;reason="waiting for registration imports";
    if(!configure(&c))return 0;
    const unsigned early[4]={0,2,4,5},early_count=G6_ENABLE_CAMERA_CONTROL?4:3;
    uint64_t old[6]={c.reg,c.setflip,c.taa,c.pad,c.rate,c.jitter};
    for(unsigned j=0;j<early_count;++j)if(!same(slots[early[j]],&old[early[j]],8))return 0;
    if(!module_base){module_base=private_allocate(game);if(!module_base){reason="private module allocation failed";return -1;}
        c.code=module_base;c.viewport_update=G6_ENABLE_CAMERA_CONTROL?module_base+SYMBOL_g6n_viewport_original:0;
        /* Keep the startup-critical registration upload at its original size.
         * Extending this phase can miss one-time VideoOut registration. */
#ifdef G6_ENABLE_VRIK
        _Static_assert(SYMBOL_g6v_initial_end<=G6V_CODE_OFFSET,"initial image overlaps deferred VRIK");
        size_t initial_zero=G6V_CODE_OFFSET,initial_bytes=SYMBOL_g6v_initial_end;
#else
        size_t initial_zero=G6N_MODULE_BYTES,initial_bytes=sizeof(native_image);
#endif
        if(!zeroed(module_base,initial_zero)||!wr(module_base,native_image,initial_bytes)||!wr(CFG,&c,sizeof(c))){reason="private module write failed";return -1;}
        /* YakuzaVI-style dedicated executable arena. Unlike native mprotect,
         * PROTECT requires no hijacked target call and does not split entries. */
        struct private_mapping_result arena_mapping;
        int protected=private_executable_arena(game,module_base,&arena_mapping);
        log_mapping("executable arena",7,&arena_mapping);
        if(!protected){reason="private executable arena protection verification failed";return -1;}
        fprintf(logf,"Private module %llx, dedicated RWX arena %llu; no game padding, no target protection RPC\n",(unsigned long long)module_base,(unsigned long long)G6N_MODULE_BYTES);fflush(logf);
    }
    if(!module_base||!same(module_base,native_image,G6N_CONFIG_OFFSET)){reason="private module identity changed";return -1;}
    unsigned j;for(j=0;j<early_count;++j){unsigned i=early[j];uint64_t hook=module_base+offsets[i];if(!same(slots[i],&old[i],8)||!wr(slots[i],&hook,8))break;}
    if(j!=early_count){for(unsigned k=0;k<early_count;++k){unsigned i=early[k];uint64_t hook=module_base+offsets[i];if(same(slots[i],&hook,8))wr(slots[i],&old[i],8);}reason="early hooks failed; restored owned slots";return -1;}
#ifdef G6_ENABLE_VRIK
    /* Registration is intercepted before the larger extension upload.
     * No extension code is reachable until readiness/job publication. */
    struct private_mapping_result vrik_mapping={0};
    int extension_zero=zeroed(module_base+G6V_CODE_OFFSET,G6N_MODULE_BYTES-G6V_CODE_OFFSET);
    int extension_written=extension_zero&&wr(module_base+G6V_CODE_OFFSET,native_image+G6V_CODE_OFFSET,sizeof(native_image)-G6V_CODE_OFFSET);
    int vrik_ready=extension_written&&extension_identity(&vrik_mapping);
    if(!vrik_ready){
        fprintf(logf,"extension verification: zero=%d uploaded=%d status=%u errno=%d\n",extension_zero,extension_written,(unsigned)vrik_mapping.status,vrik_mapping.error);fflush(logf);
        for(unsigned k=0;k<early_count;++k){unsigned i=early[k];uint64_t hook=module_base+offsets[i];if(same(slots[i],&hook,8))wr(slots[i],&old[i],8);}
        reason="VRIK extension failed; registration imports restored before job publication";return -1;
    }
    log_mapping("arena after extension upload",7,&vrik_mapping);
#ifdef G6_ENABLE_BVH_QUERY
    {unsigned ready=1;
     if(!wr(module_base+SYMBOL_g6n_bvh_extension_ready,&ready,sizeof(ready))){
        for(unsigned k=0;k<early_count;++k){unsigned i=early[k];uint64_t hook=module_base+offsets[i];if(same(slots[i],&hook,8))wr(slots[i],&old[i],8);}
        reason="extension readiness publication failed; imports restored";return -1;
     }}
#endif
#endif
    if(G6_ENABLE_CAMERA_CONTROL){
    // Wait for debugger-confirmed suspension and reject PCs in the prologue.
    // The trampoline contains the exact position-independent 24-byte prologue.
    unsigned char jump[24];camera_jump(jump,module_base+SYMBOL_g6n_viewport);
    if(!private_camera_begin(game,0x1d6c4a0ull,sizeof(jump))){
        for(unsigned k=0;k<early_count;++k){unsigned i=early[k];uint64_t hook=module_base+offsets[i];if(same(slots[i],&hook,8))wr(slots[i],&old[i],8);}
        reason="camera hook could not obtain a verified thread stop; imports restored";return -1;
    }
    unsigned char frame_jump[24];camera_jump(frame_jump,module_base+SYMBOL_g6n_frame);
    int camera_owned=same(0x1d6c4a0ull,native_viewport,sizeof(native_viewport))&&same(0xe79b4cull,native_frame,sizeof(native_frame));
#ifdef G6_ENABLE_EXTENSION_HOOKS
    for(unsigned i=0;i<G6_EXTENSION_COUNT;++i)
        camera_owned&=same(extension_entries[i].at,extension_entries[i].prefix,extension_entries[i].bytes);
#endif
#ifdef G6_ENABLE_VRIK
    camera_owned&=same(G6V_JOB_SITE,native_vrik_job,sizeof(native_vrik_job));
#endif
    if(G6_ENABLE_HISTORY_OBSERVE)for(unsigned i=0;i<4;++i)
        camera_owned&=same(history_entries[i].at,history_entries[i].signature,32);
    if(G6_ENABLE_CONTEXT_OBSERVE)for(unsigned i=0;i<2;++i)
        camera_owned&=same(context_entries[i].at,context_entries[i].signature,32);
    if(G6_ENABLE_HISTORY_SPLIT){
        for(unsigned i=0;i<sizeof(resource_entries)/sizeof(resource_entries[0]);++i)camera_owned&=same(resource_entries[i].at,resource_entries[i].signature,32);
        for(unsigned i=0;i<sizeof(consumer_entries)/sizeof(consumer_entries[0]);++i)camera_owned&=same(consumer_entries[i].at,consumer_entries[i].signature,32);
    }
    int camera_ok=camera_owned&&wr(0x1d6c4a0ull,jump,sizeof(jump))&&wr(0xe79b4cull,frame_jump,sizeof(native_frame));
#ifdef G6_ENABLE_VRIK
    if(camera_ok){unsigned char vrik_jump[24];camera_jump(vrik_jump,module_base+SYMBOL_g6v_pose_entry);camera_ok=wr(G6V_JOB_SITE,vrik_jump,G6V_JOB_BYTES);}
#endif
    if(G6_ENABLE_HISTORY_OBSERVE)for(unsigned i=0;i<4&&camera_ok;++i){
        unsigned char observe_jump[24];camera_jump(observe_jump,module_base+history_entries[i].offset);
        camera_ok=wr(history_entries[i].at,observe_jump,history_entries[i].bytes);
    }
    if(G6_ENABLE_CONTEXT_OBSERVE)for(unsigned i=0;i<2&&camera_ok;++i){
        unsigned char observe_jump[24];camera_jump(observe_jump,module_base+context_entries[i].offset);
        camera_ok=wr(context_entries[i].at,observe_jump,context_entries[i].bytes);
    }
    if(G6_ENABLE_HISTORY_SPLIT){
        for(unsigned i=0;i<sizeof(resource_entries)/sizeof(resource_entries[0])&&camera_ok;++i){
            unsigned char resource_jump[24];camera_jump(resource_jump,module_base+resource_entries[i].offset);
            camera_ok=wr(resource_entries[i].at,resource_jump,resource_entries[i].bytes);
        }
        // The seed's RAX is overwritten at 6704cc2 before any read. The
        // dispatch calls native code and then overwrites EAX at 670e807.
        // The SR submit replay also overwrites EAX at 6733ea1 before use.
        for(unsigned i=0;i<sizeof(consumer_entries)/sizeof(consumer_entries[0])&&camera_ok;++i){
            unsigned char jump[32];consumer_jump(jump,&consumer_entries[i],module_base);
            camera_ok=wr(consumer_entries[i].at,jump,consumer_entries[i].bytes);
        }
    }
#ifdef G6_ENABLE_EXTENSION_HOOKS
    for(unsigned i=0;i<G6_EXTENSION_COUNT&&camera_ok;++i){
        unsigned char extension_jump[32];consumer_jump(extension_jump,&extension_entries[i],module_base);
        camera_ok=wr(extension_entries[i].at,extension_jump,extension_entries[i].bytes);
    }
#endif
#ifdef G6_ENABLE_WEAPON_AIM
    if(camera_ok){unsigned enabled=1;camera_ok=wr(module_base+SYMBOL_g6w_control+4,&enabled,sizeof(enabled));}
#endif
    if(!camera_ok){
        if(camera_owned){
#ifdef G6_ENABLE_EXTENSION_HOOKS
            for(unsigned i=0;i<G6_EXTENSION_COUNT;++i)wr(extension_entries[i].at,extension_entries[i].prefix,extension_entries[i].bytes);
#endif
#ifdef G6_ENABLE_VRIK
            wr(G6V_JOB_SITE,native_vrik_job,sizeof(native_vrik_job));
#endif
            wr(0x1d6c4a0ull,native_viewport,24);wr(0xe79b4cull,native_frame,sizeof(native_frame));
            if(G6_ENABLE_HISTORY_OBSERVE)for(unsigned i=0;i<4;++i)
                wr(history_entries[i].at,history_entries[i].prefix,history_entries[i].bytes);
            if(G6_ENABLE_CONTEXT_OBSERVE)for(unsigned i=0;i<2;++i)
                wr(context_entries[i].at,context_entries[i].prefix,context_entries[i].bytes);
            if(G6_ENABLE_HISTORY_SPLIT){
                for(unsigned i=0;i<sizeof(resource_entries)/sizeof(resource_entries[0]);++i)wr(resource_entries[i].at,resource_entries[i].prefix,resource_entries[i].bytes);
                for(unsigned i=0;i<sizeof(consumer_entries)/sizeof(consumer_entries[0]);++i)wr(consumer_entries[i].at,consumer_entries[i].prefix,consumer_entries[i].bytes);
            }
        }
        for(unsigned k=0;k<early_count;++k){unsigned i=early[k];uint64_t hook=module_base+offsets[i];if(same(slots[i],&hook,8))wr(slots[i],&old[i],8);}
    }
#if defined(G6_TRACE_CAMERA_STARTUP) && G6_TRACE_CAMERA_STARTUP
    if(camera_ok)trace_camera_startup();
#endif
    if(!private_camera_end()){reason="camera publication could not detach debugger";return -1;}
    if(!camera_ok){reason="camera signature/write failed; original entry restored";return -1;}
    }
    reason="private module active; waiting for native buffer registration";return 1;
}
#ifndef G6_TEMPORAL_TEST
static int stop_game(void){return kill(game,SIGSTOP)==0;}
static int resume_game(void){for(unsigned i=0;i<20;++i){if(!kill(game,SIGCONT))return 1;usleep(1000);}return 0;}
#endif
static int adopt_owned_module(void){
    uint64_t taa;if(!rd(slots[2],&taa,8)||taa<SYMBOL_g6n_taa)return 0;
    uint64_t base=taa-SYMBOL_g6n_taa;
    if(!base||(base&0x3fff)||!executable(base)||!same(base,native_image,G6N_CONFIG_OFFSET))return 0;
#ifdef G6_ENABLE_EXTENSION_HOOKS
    for(unsigned i=0;i<G6_EXTENSION_COUNT;++i){
        unsigned char expected[32];consumer_jump(expected,&extension_entries[i],base);
        if(!same(extension_entries[i].at,expected,extension_entries[i].bytes))return 0;
    }
#endif
#ifdef G6_ENABLE_BVH_QUERY
    {unsigned ready=1;if(!same(base+SYMBOL_g6n_bvh_extension_ready,&ready,sizeof(ready)))return 0;}
#endif
#ifdef G6_ENABLE_VRIK
    if(!same(base+G6V_CODE_OFFSET,native_image+G6V_CODE_OFFSET,G6V_DATA_OFFSET-G6V_CODE_OFFSET)||!executable(base+G6V_CODE_OFFSET))return 0;
    unsigned char vrik_jump[24];camera_jump(vrik_jump,base+SYMBOL_g6v_pose_entry);
    if(!same(G6V_JOB_SITE,vrik_jump,G6V_JOB_BYTES))return 0;
#endif
    struct g6n_config c;struct g6n_state s;
    if(!rd(base+G6N_CONFIG_OFFSET,&c,sizeof(c))||!rd(base+G6N_STATE_OFFSET,&s,sizeof(s))||
       c.magic!=G6N_MAGIC||c.code!=base||c.code_bytes!=sizeof(native_image)||!c.armed||
       s.magic!=G6N_MAGIC||!s.ready||!s.thread_started)return 0;
    // Code images are shared by the color-only and camera-enabled profiles.
    // Adoption must also match the installed callback and native entry.
    if(c.viewport_update!=(G6_ENABLE_CAMERA_CONTROL?base+SYMBOL_g6n_viewport_original:0))return 0;
    if(c.scene_global!=(G6_ENABLE_CAMERA_CONTROL?0xdc26970ull:0))return 0;
    if(c.jitter!=JITTER||c.jitter_context!=(G6_ENABLE_CAMERA_CONTROL?0xb7d2db0ull:0)||
       c.jitter_slots!=(G6_ENABLE_CAMERA_CONTROL?0xeab6fe8ull:0))return 0;
    if(c.history_observe!=G6_ENABLE_HISTORY_OBSERVE)return 0;
    if(c.context_observe!=G6_ENABLE_CONTEXT_OBSERVE)return 0;
    if(c.history_split!=G6_ENABLE_HISTORY_SPLIT)return 0;
    if(c.reserved&~G6N_DIAGNOSTIC_MASK)return 0;
    if(G6_ENABLE_HISTORY_SPLIT){
        if(c.host_malloc!=resolve("libSceLibcInternal.sprx","malloc")||c.host_free!=resolve("libSceLibcInternal.sprx","free")||
           !executable(c.host_malloc)||!executable(c.host_free))return 0;
        if(!verified_link(c.link)||!c.history_reserve||c.history_reserve!=verified_history_reserve(c.link))return 0;
    }else if(c.host_malloc||c.host_free||c.history_reserve)return 0;
    for(unsigned i=0;i<4;++i){
        unsigned char expected[32];memcpy(expected,history_entries[i].signature,32);
        if(G6_ENABLE_HISTORY_OBSERVE){
            unsigned char jump[24];camera_jump(jump,base+history_entries[i].offset);
            memcpy(expected,jump,history_entries[i].bytes);
        }
        if(!same(history_entries[i].at,expected,32))return 0;
    }
    for(unsigned i=0;i<2;++i){
        unsigned char expected[32];memcpy(expected,context_entries[i].signature,32);
        if(G6_ENABLE_CONTEXT_OBSERVE){
            unsigned char jump[24];camera_jump(jump,base+context_entries[i].offset);
            memcpy(expected,jump,context_entries[i].bytes);
        }
        if(!same(context_entries[i].at,expected,32))return 0;
    }
    for(unsigned i=0;i<sizeof(resource_entries)/sizeof(resource_entries[0]);++i){
        unsigned char expected[32];memcpy(expected,resource_entries[i].signature,32);
        if(G6_ENABLE_HISTORY_SPLIT){
            unsigned char jump[24];camera_jump(jump,base+resource_entries[i].offset);
            memcpy(expected,jump,resource_entries[i].bytes);
        }
        if(!same(resource_entries[i].at,expected,32))return 0;
    }
    for(unsigned i=0;i<sizeof(consumer_entries)/sizeof(consumer_entries[0]);++i){
        unsigned char expected[32];memcpy(expected,consumer_entries[i].signature,32);
        if(G6_ENABLE_HISTORY_SPLIT){
            unsigned char jump[32];consumer_jump(jump,&consumer_entries[i],base);
            memcpy(expected,jump,consumer_entries[i].bytes);
        }
        if(!same(consumer_entries[i].at,expected,32))return 0;
    }
    unsigned char camera_entry[sizeof(native_viewport)];memcpy(camera_entry,native_viewport,sizeof(camera_entry));
    if(G6_ENABLE_CAMERA_CONTROL){
        camera_jump(camera_entry,base+SYMBOL_g6n_viewport);
    }
    if(!same(0x1d6c4a0ull,camera_entry,sizeof(camera_entry)))return 0;
    unsigned char frame_entry[24];memcpy(frame_entry,native_frame,sizeof(native_frame));
    if(G6_ENABLE_CAMERA_CONTROL)camera_jump(frame_entry,base+SYMBOL_g6n_frame);
    if(!same(0xe79b4cull,frame_entry,sizeof(native_frame)))return 0;
    for(unsigned i=0;i<5;++i){uint64_t hook=base+offsets[i];if(!same(slots[i],&hook,8))return 0;}
    uint64_t jitter_hook=G6_ENABLE_CAMERA_CONTROL?base+offsets[5]:JITTER;
    if(!same(slots[5],&jitter_hook,8))return 0;
    uint64_t hook=base+SYMBOL_g6n_link;if(!same(0xa7eb498,&hook,8))return 0;
#ifdef G6_PRO_RT_EXPERIMENT
    int active_pro=graphics_key_matches(0x4372cfa,preset_lookup,sizeof(preset_lookup)-1,9,pro_graphics_key)&&
                   graphics_key_matches(0x4371ef1,preset_reset,sizeof(preset_reset)-1,22,pro_graphics_key);
    int active_base=same(0x4372cfa,preset_lookup,sizeof(preset_lookup)-1)&&
                    same(0x4371ef1,preset_reset,sizeof(preset_reset)-1);
    if((!active_pro&&!active_base)||!graphics_budget_matches(active_pro,1)){
        reason="active Stereo budget differs; restart required";return 0;
    }
    request_pro_graphics=active_pro;
#endif
    module_base=base;reserved_pid=game;game_session=c.session;
    reason="resumed identical active module; no game restart or hook replacement";return 1;
}
static int start_install(void){
    if(adopt_owned_module())return 1;
    if(reserved_pid!=game){
        if(!stop_game())return 0;
        int rc=reserve();
        if(startup_rollback_failed)return -1;
        if(!resume_game()){reason="could not resume after pool reservation; no RPC attempted";return -1;}
        if(rc<=0)return rc;
    }
    // RPC owns attach/stop/call/restore/detach. Do not send SIGCONT after
    // returning from an RPC, including timeout, failure and retry paths.
    return install_early();
}
static unsigned approved_profile(const struct g6n_state* s){
    /* Verified register attribute + marker/full-data scanout on this PS5 build. */
    if(s->attribute[8]==0x22000000u&&s->attribute[9]==0x81000704u&&s->attribute[1]==0&&s->attribute[12]==0)return 1;
    FILE* f=fopen("/data/gta6-render-debug/temporal-formats.txt","r");if(!f)return 0;
    unsigned long long format;unsigned tiling,pitch,profile,result=0;uint64_t actual=((uint64_t)s->attribute[9]<<32)|s->attribute[8];
    while(fscanf(f,"%llx %x %u %u",&format,&tiling,&pitch,&profile)==4)if(actual==format&&s->attribute[1]==tiling&&s->attribute[12]==pitch&&(profile==1||profile==2))result=profile;
    fclose(f);return result;
}
static int finish_link(struct g6n_config* c){
    // This import initially points at the game's lazy PLT resolver. Adopt the
    // resolved native entry only after validating its executable identity.
    uint64_t current,hook=module_base+SYMBOL_g6n_link;
    if(!rd(0xa7eb498,&current,8))return 0;
    if(current==hook)return c->link!=hook&&verified_link(c->link)&&
        (G6_ENABLE_HISTORY_SPLIT?(c->history_reserve&&c->history_reserve==verified_history_reserve(c->link)):!c->history_reserve);
    if(!verified_link(current))return 0;
    uint64_t reserve=G6_ENABLE_HISTORY_SPLIT?verified_history_reserve(current):0;
    if(G6_ENABLE_HISTORY_SPLIT&&!reserve)return 0;
    if(c->link!=current){if(!wr(CFG+offsetof(struct g6n_config,link),&current,8))return 0;c->link=current;}
    if(c->history_reserve!=reserve){if(!wr(CFG+offsetof(struct g6n_config,history_reserve),&reserve,8))return 0;c->history_reserve=reserve;}
    return same(0xa7eb498,&current,8)&&wr(0xa7eb498,&hook,8);
}
static int finish(void){
    struct g6n_config c;struct g6n_state s;if(!rd(CFG,&c,sizeof(c))||!rd(STATE,&s,sizeof(s))||!code_same())return 0;
    uint64_t hook=module_base+offsets[1];if(same(slots[1],&c.setflip,8))wr(slots[1],&hook,8);
    if(c.armed)return 1;if(!s.ready||!s.thread_started||s.reg_rc<0||s.alloc_rc||s.map_rc||s.taa_count<3||!same(slots[1],&hook,8))return 0;
    unsigned profile=approved_profile(&s);if(!profile)return 0;
    if(!s.gpu[0]||!s.gpu[1]||s.gpu[0]==s.gpu[1]||!s.color[0]||!s.color[1]||s.color[0]==s.color[1])return 0;
    if(!wr(s.gpu[0]+G6N_TAIL+0x4000,shader_image,sizeof(shader_image))||!wr(STATE+offsetof(struct g6n_state,profile),&profile,4))return 0;
    // Chaining happens after startup/TAA, so other resident input mods have settled.
    uint64_t pad;if(!rd(slots[3],&pad,8)||!executable(pad))return 0;hook=module_base+offsets[3];
    if(pad!=hook){if(!wr(CFG+offsetof(struct g6n_config,pad),&pad,8)||!same(slots[3],&pad,8)||!wr(slots[3],&hook,8))return 0;}
    if(!finish_link(&c))return 0;
    unsigned enabled=1;if(!wr(CFG+offsetof(struct g6n_config,armed),&enabled,4))return 0;
#ifdef G6_PRO_RT_EXPERIMENT
    report_graphics(&s);
#endif
    fprintf(logf,"Armed profile %u, GPU %llx / %llx; 1920x1080 E8M16 + half2 YUV stream; mode OFF\n",profile,(unsigned long long)s.gpu[0],(unsigned long long)s.gpu[1]);fflush(logf);note("ready. Up + R3: data mode on / off.");return 1;
}
#ifndef G6_TEMPORAL_TEST
int main(void){
    mkdir("/data/gta6-render-debug",0777);int fd=open("/data/gta6-render-debug/temporal.lock",O_CREAT|O_RDWR,0600);
    if(fd<0||flock(fd,LOCK_EX|LOCK_NB)){if(fd>=0)close(fd);return 0;}
    logf=fopen("/data/gta6-render-debug/temporal.log","w");if(!logf){close(fd);return 1;}
    FILE* pf=fopen("/data/gta6-render-debug/temporal.pid","w");if(pf){fprintf(pf,"%d\n",getpid());fclose(pf);}note("automatic game detection started.");logline("private module loader started");
#ifdef G6_PRO_RT_EXPERIMENT
    pro_rt_pref_load();
#endif
    g6a_network_open();
    pid_t handled=0,current=0;int installed=0,armed=0,reported=0;unsigned attempts=0;uint64_t next_find=0;
    for(;;){
        // Keep the 2 ms camera pump without enumerating every process 500 times
        // per second. Startup still polls promptly for early pool registration.
        const uint64_t now=g6a_now();
        if(!armed||now>=next_find){current=find_game();next_find=now+50000;}
        g6a_network_tick(installed&&armed);
        if(!current){if(game)logline("game exited; waiting for next launch");game=handled=reserved_pid=0;module_base=0;installed=armed=reported=0;attempts=0;
#ifdef G6_PRO_RT_EXPERIMENT
            pro_rt_active=2;
#endif
            usleep(1000);continue;}
        if(game!=current){game=current;game_session=g6a_new_session();handled=reserved_pid=0;module_base=0;installed=armed=reported=0;attempts=0;
#ifdef G6_PRO_RT_EXPERIMENT
            pro_rt_active=2;
#endif
        }
        if(current!=handled){
#ifdef G6_PRO_RT_EXPERIMENT
            if(reserved_pid!=current)request_pro_graphics=(int)pro_rt_desired;
#endif
            int rc=start_install();
#ifdef G6_PRO_RT_EXPERIMENT
            if(reserved_pid==current)pro_rt_active=(unsigned)request_pro_graphics;
#endif
            if(!rc&&++attempts>10000){rc=-1;reason="native imports did not become ready; restart after checking other mods";}
            if(rc){handled=current;installed=rc>0;logline(reason);if(rc<0)note(reason);}
            usleep(rc?10000:1000);continue;
        }
        if(installed&&!armed){armed=finish();struct g6n_state s;
            if(!reported&&rd(STATE,&s,sizeof(s))&&s.registration_attempted&&(s.ready||s.alloc_rc||s.map_rc||s.reg_rc||s.format_rejected)){
                fprintf(logf,"Registration ready=%u thread=%u alloc=%x map=%x reg=%x; attributes:",s.ready,s.thread_started,s.alloc_rc,s.map_rc,s.reg_rc);
                for(unsigned j=0;j<20;++j)fprintf(logf," %08x",s.attribute[j]);fputc('\n',logf);fflush(logf);reported=1;
            }}usleep(2000);
    }
}
#endif
