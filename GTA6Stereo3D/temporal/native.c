/* SPDX-License-Identifier: GPL-3.0-only
 * Native registration/descriptor ABI adapted from src/fg_runtime.c @ ec646b1.
 * No executable page permission changes, network activity or extra game draws.
 */
#include "native.h"
#ifdef G6_ENABLE_DATA_MODE
#include "data_mode.h"
#endif
#ifdef G6_ENABLE_VRIK
void g6p_apply(void* data);
#endif
#ifdef G6_ENABLE_BVH_QUERY
#include "query_native.h"
/* TAA imports are published before extension upload to catch registration.
 * The loader releases this gate only after the extension is complete and RX. */
__attribute__((section(".g6_extension_gate"),visibility("hidden")))
volatile unsigned g6n_bvh_extension_ready=0;
#endif
#include "ped_stencil.h"
#ifdef G6_HISTORY_NATIVE
#include "history_native.h"
#include "motion_native.h"
#endif
#ifndef G6_NATIVE_TEST
__attribute__((section(".g6_config"),visibility("hidden"))) struct g6n_config g6n_configuration;
__attribute__((section(".g6_state"),visibility("hidden"))) struct g6n_state g6n_storage;
#define C (&g6n_configuration)
#define S (&g6n_storage)
#else
extern struct g6n_config test_config;extern struct g6n_state test_state;
#define C (&test_config)
#define S (&test_state)
#endif
static void copy(void* d,const void* p,unsigned n){volatile unsigned char* a=d;const volatile unsigned char* b=p;while(n--)*a++=*b++;}
static void zero(void* p,unsigned n){volatile unsigned char* b=p;while(n--)*b++=0;}
static void lock(void){while(__atomic_exchange_n(&S->lock,1,__ATOMIC_ACQUIRE))__asm__ volatile("pause");}
static void unlock(void){__atomic_store_n(&S->lock,0,__ATOMIC_RELEASE);}
typedef int(*Reg)(int,int,int,const void*,int,const void*,int,void*);
typedef int(*SetFlip)(uint32_t**,uint32_t,uint32_t,int,int,int,uint64_t);
static uint32_t tsharp_word1(uint64_t address,unsigned profile){
    return (profile==2?0xc3800000u:0xc3200000u)|((uint32_t)(address>>40)&255);
}
static void tsharp(uint32_t* t,uint64_t address,unsigned profile){
    t[0]=(uint32_t)(address>>8);
    t[1]=tsharp_word1(address,profile);
    t[2]=((3839u>>2)&4095)|(2159u<<14);t[3]=0x91b00fac;t[4]=0;t[5]=0x00700000;t[6]=t[7]=0;
}
// Caller holds the runtime lock. GPU-owned descriptors stay untouched.
static void refresh_free_outputs(unsigned profile){
    for(unsigned i=0;i<2;++i){
        if(S->runtime.schedule.slots[i].phase==G6T_FREE){
            uint32_t* output=S->runtime.memory.root[i]->output;
            if(output[1]!=tsharp_word1(S->gpu[i],profile))
                tsharp(output,S->gpu[i],profile);
        }
    }
}
struct g6n_transport_lease {
    uint64_t client, sequence, received;
    unsigned mode;
};
#ifndef G6_NATIVE_TEST
static
#endif
unsigned g6n_transport_poll(struct g6n_transport_lease* lease,
    const struct g6a_control_mailbox* m,uint64_t session,uint64_t now,unsigned default_mode){
    const uint64_t before=__atomic_load_n(&m->guard,__ATOMIC_ACQUIRE);
    if(before&&!(before&1)){
        struct g6a_control command;
        copy(&command,&m->control,sizeof(command));
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if(before==__atomic_load_n(&m->guard,__ATOMIC_RELAXED)&&
           command.session==session&&command.client_nonce&&command.sequence&&command.reserved<=1&&
           (command.client_nonce!=lease->client||command.sequence>lease->sequence)){
            lease->client=command.client_nonce;
            lease->sequence=command.sequence;
            // Timestamp acceptance with the game clock, independent of the loader clock.
            lease->received=now;
            lease->mode=command.reserved;
        }
    }
    if(lease->received&&now>=lease->received&&now-lease->received<=500000)
        return lease->mode==1?1u:0u;
    return default_mode==1?1u:0u;
}
static void* pace(void* ignored){
    (void)ignored;
    struct g6n_transport_lease lease={0};
    for(;;){
        if(S->ready&&C->armed){
            // Read only the bounded control mailbox; camera enable is independent.
            const uint64_t now=((uint64_t(*)(void))C->time)();
            const unsigned mode=g6n_transport_poll(&lease,&S->exchange.incoming,C->session,now,S->profile==2?1u:0u);
            lock();g6t_tick(&S->runtime);g6t_transport(&S->runtime,mode);
#ifdef G6_ENABLE_DATA_MODE
            if(g6n_bvh_extension_ready)g6d_tick(&S->runtime,C->session,S->encoded,S->resolve.ready,S->resolve.ready?0:S->resolve.rejected);
#endif
            unlock();
        }
        ((int(*)(unsigned))C->sleep)(500);
    }
    return 0;
}
static void release_unregistered(void){
    for(unsigned i=0;i<2;++i){
        if(S->gpu[i]){((int(*)(void*,uint64_t))C->unmap)((void*)S->gpu[i],G6N_ALLOCATION_BYTES);S->gpu[i]=0;}
        if(S->allocated&(1u<<i)){((int(*)(uint64_t,uint64_t))C->release)(S->physical[i],G6N_ALLOCATION_BYTES);S->physical[i]=0;S->allocated&=~(1u<<i);}
    }
}
int g6n_register(int handle,int set,int first,const void* buffers,int count,const void* attr,int category,void* option){
    if(C->magic!=G6N_MAGIC||set||first||count!=2||!buffers||!attr||S->registration_attempted)
        return ((Reg)C->reg)(handle,set,first,buffers,count,attr,category,option);
    zero(S,sizeof(*S));S->magic=G6N_MAGIC;S->registration_attempted=1;
    copy(S->attribute,attr,sizeof(S->attribute));
    // SetBufferAttribute2 writes exactly 80 bytes. Width/height are +0xc/+0x10.
    if(S->attribute[3]!=3840||S->attribute[4]!=2160){++S->format_rejected;return ((Reg)C->reg)(handle,set,first,buffers,count,attr,category,option);}
    uint64_t b[16];zero(b,sizeof(b));copy(b,buffers,64);S->color[0]=b[0];S->color[1]=b[4];
    uint64_t size=((uint64_t(*)(void))C->size)();
    for(unsigned i=0;i<2;++i){
        S->alloc_rc=((int(*)(uint64_t,uint64_t,uint64_t,uint64_t,int,uint64_t*))C->alloc)(0,size,G6N_ALLOCATION_BYTES,0x200000,3,&S->physical[i]);
        if(S->alloc_rc){release_unregistered();return ((Reg)C->reg)(handle,set,first,buffers,count,attr,category,option);}
        S->allocated|=1u<<i;
        S->map_rc=((int(*)(uint64_t*,uint64_t,int,int,uint64_t,uint64_t))C->map)(&S->gpu[i],G6N_ALLOCATION_BYTES,0x33,0,S->physical[i],0x200000);
        if(S->map_rc||!S->gpu[i]){release_unregistered();return ((Reg)C->reg)(handle,set,first,buffers,count,attr,category,option);}
        b[8+i*4]=S->gpu[i];zero((void*)(S->gpu[i]+G6N_TAIL),0x20000);
    }
    S->reg_rc=((Reg)C->reg)(handle,set,first,b,4,attr,category,option);
    if(S->reg_rc<0){
        // A failed native registration may have partially acquired ownership.
        // Keep the mapped allocations pinned; don't free a possible scanout target.
        return ((Reg)C->reg)(handle,set,first,buffers,count,attr,category,option);
    }
    struct g6t_memory memory;zero(&memory,sizeof(memory));
    S->profile=S->attribute[8]==0x22000000u&&S->attribute[9]==0x80000000u?2u:1u;
#ifdef G6_HISTORY_NATIVE
    zero((void*)(S->gpu[0]+G6N_HISTORY_GPU_OFFSET+0x20000),512);
    g6n_motion_initialize();
#endif
    for(unsigned i=0;i<2;++i){
        uint64_t tail=S->gpu[i]+G6N_TAIL;
        memory.root_va[i]=tail;memory.root[i]=(struct g6t_root*)tail;
        memory.commands_va[i]=tail+0x1000;memory.commands[i]=(uint32_t*)(tail+0x1000);
        memory.producer_va[i]=tail+0x2000;memory.done_va[i]=tail+0x2040;memory.done[i]=(volatile uint32_t*)(tail+0x2040);
        tsharp(memory.root[i]->output,S->gpu[i],S->profile);
        memory.root[i]->extra=S->gpu[i]+G6N_EXTRA_GPU_OFFSET;
        memory.root[i]->ped_pixels=S->gpu[i]+G6N_PED_GPU_OFFSET;
        // Same slot ownership/fences as the carrier, but outside its scanout
        // allocation. The late encoder never overwrites its own TAA inputs.
        memory.root[i]->snapshot=S->gpu[i]+G6N_BYTES;
    }
    memory.encode_va=S->gpu[0]+G6N_TAIL+0x4000;memory.marker_va=memory.encode_va+C->marker_offset;
    struct g6t_api api={(void*)C->compute,(void*)C->flip,(void*)C->status,(void*)C->rate};
    g6t_open(&S->runtime,api,memory,handle,1);
    S->runtime.native_color=1;
    S->exchange.session=C->session;S->exchange.capabilities=G6A_CAP_FRAMES|G6A_CAP_NATIVE_COLOR|G6A_CAP_RGB_SINGLE|(C->viewport_update?G6A_CAP_CAMERA:0);S->exchange.history=1;
    // Thread name stays in writable BSS, never read it from execute-only .text.
    char* name=S->thread_name;name[0]='s';name[1]='t';name[2]='e';name[3]='r';name[4]='e';name[5]='o';name[6]=0;
    S->thread_rc=((int(*)(uint64_t*,void*,void*(*)(void*),void*,const char*))C->thread)(&S->thread,0,pace,0,name);
    S->thread_started=S->thread_rc==0;
    __atomic_store_n(&S->ready,1,__ATOMIC_RELEASE);
    return S->reg_rc;
}
static int texture(uint64_t obj,uint32_t* t,uint32_t* dim){
    if(obj<0x100000000ull||obj>=0x4000000000ull||(obj&7))return 0;
    uint64_t sub=*(uint64_t*)(obj+8);if(sub<0x100000000ull||sub>=0x4000000000ull||(sub&7))return 0;
    uint64_t desc=*(uint64_t*)(sub+0x78);if(desc<0x100000000ull||desc>=0x4000000000ull||(desc&3))return 0;
    copy(t,(void*)desc,32);dim[0]=(((t[2]&4095)<<2)|((t[1]>>30)&3))+1;dim[1]=((t[2]>>14)&16383)+1;
    return t[0]&&dim[0]>=640&&dim[0]<=3840&&dim[1]>=360&&dim[1]<=2160;
}
void* g6n_taa(void* out,void* ctx,void* params){
    __atomic_add_fetch(&S->serial,1,__ATOMIC_RELAXED);
    if(!S->ready)return ((void*(*)(void*,void*,void*))C->taa)(out,ctx,params);
    if(S->ready&&C->armed){
        lock();uint32_t delay=g6t_taa_delay(&S->runtime,((uint64_t(*)(void))C->time)());unlock();
        if(delay)((int(*)(unsigned))C->sleep)(delay);
    }
    uint32_t depth[8],motion[8],dims[4];const uint64_t* p=params;
    int valid=p&&texture(p[1],depth,dims)&&texture(p[5],motion,dims+2)&&((depth[1]>>20)&511)==0x16&&((motion[1]>>20)&511)==0x1d;
    uint32_t camera[256];zero(camera,sizeof(camera));
    float jitter_raster[2];zero(jitter_raster,sizeof(jitter_raster));
    uint64_t jitter_frame=0;
    int raw=0;
    if(valid&&C->armed&&S->gpu[0]){
        uint64_t tail=S->gpu[0]+G6N_TAIL;
        const unsigned profile=S->profile;
        if(!S->resolve.ready){
            lock();refresh_free_outputs(profile);unlock();
        }
        uint32_t targets[2][8];
        tsharp(targets[0],S->gpu[0],profile);
        tsharp(targets[1],S->gpu[1],profile);
        if(g6t_resolve_prepare(&S->resolve,ctx,tail+0x11000,targets)&&S->runtime.input.mode&&dims[0]==1920&&dims[1]==1080&&dims[2]==1920&&dims[3]==1080){
            unsigned writable=3;
#ifdef G6_HISTORY_NATIVE
            writable=g6n_hist_available_mask();
#endif
            lock();int slot=g6t_reserve_color_mask(&S->runtime,S->taa_count+1,writable);unlock();
#ifdef G6_HISTORY_NATIVE
            int safe=slot<0||g6n_hist_before_taa((unsigned)slot);
            if(safe)
#endif
            raw=g6t_resolve_select(&S->resolve,slot,S->profile,slot>=0?S->gpu[slot]+G6N_BYTES:0,depth,motion);
            if(slot>=0&&!raw){ // No native dispatch selected; this reservation has no GPU writer.
                lock();S->runtime.schedule.slots[slot].phase=G6T_FREE;S->runtime.native_slot=-1;unlock();
            }
        }
    }
    lock();if(valid){
        uint64_t tls;__asm__ volatile("mov %%fs:0,%0":"=r"(tls));
        uint64_t viewport=*(uint64_t*)(tls-0x20);
        if(viewport>=0x100000000ull&&viewport<0x4000000000ull&&!(viewport&15))
            g6t_camera_capture(camera,(const unsigned char*)viewport,S->camera,dims,S->taa_count+1,((const unsigned char*)params)[0x3d]!=0);
        if(camera[2]&1){
            if(C->jitter_context)g6n_jitter_raster((const void*)viewport,jitter_raster);
            __atomic_store_n(&S->main_viewport,viewport,__ATOMIC_RELEASE);S->main_viewport_time=((uint64_t(*)(void))C->time)();
            if(!__atomic_exchange_n(&S->camera_lock,1,__ATOMIC_ACQUIRE)){
                jitter_frame=g6n_camera_metadata(camera,viewport);
                S->exchange.history=S->camera_control.history?S->camera_control.history:1;
                if(camera[G6A_STATUS]==G6A_CAMERA_ACTIVE&&camera[G6A_EYE]<G6A_MONO)++S->camera_verified;
                __atomic_store_n(&S->camera_lock,0,__ATOMIC_RELEASE);
            }
        }
        // The native color reservation identifies this TAA draw even when stereo is off.
        const uint64_t taa=S->taa_count+1;
        if(raw&&S->runtime.transport&&(camera[2]&1)&&camera[G6A_EYE]<=G6A_MONO&&
           g6a_u64(camera+G6A_RENDER)==taa&&g6t_native_pending(&S->runtime,taa)){
            struct g6t_root* root=S->runtime.memory.root[S->runtime.native_slot];
            uint32_t stencil[8];
            if(root->ped_pixels&&ped_view(p[1],p[2],stencil)){
                g6t_resolve_ped(&S->resolve,stencil,root->ped_pixels);
                root->ped_render=taa;root->ped_eye=camera[G6A_EYE];
            }
        }
        if(raw)camera[2]|=32u|64u; // Native jittered scene, directly staged before filtered scaling.
        // Verified Resolve hash: root+0x130 is params[5], loads half2 pixels,
        // then computes historyUV = currentUV + mv / nativeExtent (0xad8/0xae0).
        // Only publish this ABI when the verified shader path is selected.
        camera[G6A_MOTION]=raw&&S->resolve.ready?1:0;
#ifdef G6_HISTORY_NATIVE
        g6n_hist_motion_metadata(camera,jitter_frame);
#endif
        g6a_put64(camera+G6A_SESSION,C->session);camera[G6A_HISTORY]=S->exchange.history;camera[G6A_COLOR]=raw?1:0;
        copy(S->camera,camera,sizeof(camera));S->camera_generation=jitter_frame;
        copy(S->depth,depth,32);copy(S->motion,motion,32);copy(S->dims,dims,16);++S->taa_count;
#ifdef G6_ENABLE_BVH_QUERY
        if(__atomic_load_n(&g6n_bvh_extension_ready,__ATOMIC_ACQUIRE))g6n_bvh_taa(viewport,camera);
#endif
    }else {S->depth[0]=0;S->camera_generation=0;zero(S->camera,sizeof(S->camera));}unlock();
    struct g6t_mip_scope mip;
    S->mip_bias_status=g6t_mip_begin(&mip,ctx,raw&&C->mip_bias_enabled,C->mip_bias_bits);
#ifdef G6_HISTORY_NATIVE
    if(raw){
        float lens_pixels[2]={0,0};uint64_t adjacent=g6n_motion_raw_export(camera,jitter_frame,lens_pixels);
        if(adjacent){
            g6t_resolve_raw_motion(&S->resolve,adjacent,lens_pixels);
            // S->camera is consumed at SetFlip; preserve the changed wire ABI.
            lock();copy(S->camera,camera,sizeof(camera));unlock();
        }
        g6t_resolve_motion_gate(&S->resolve,g6n_motion_export_tag(jitter_frame),jitter_frame);
    }
#endif
    if(S->mip_bias_status==1)++S->mip_bias_calls;
    if(S->mip_bias_status==2)++S->mip_bias_rejected;
    void* result=((void*(*)(void*,void*,void*))C->taa)(out,ctx,params);
    g6n_jitter_complete(ctx,camera,jitter_raster,jitter_frame);
#ifdef G6_HISTORY_NATIVE
    if(raw&&S->resolve.selected)g6n_hist_taa(jitter_frame,(S->resolve.selected-1)/2,camera);
#endif
    g6n_history_event(G6H_TAA);
    g6t_resolve_restore(&S->resolve);
    S->mip_bias_effective=g6t_mip_end(&mip);
    return result;
}
int g6n_pad(int handle,void* data){
    __atomic_add_fetch(&S->serial,1,__ATOMIC_RELAXED);
    int rc=((int(*)(int,void*))C->pad)(handle,data);
    if(!rc&&data&&S->ready&&S->thread_started&&C->armed){
        lock();if(!S->pad_handle)S->pad_handle=(uint32_t)handle;
        if(S->pad_handle==(uint32_t)handle){
            *(uint32_t*)data=g6t_buttons(&S->runtime,*(uint32_t*)data,1);
#ifdef G6_ENABLE_VRIK
            if(C->time){
#ifdef G6_ENABLE_BVH_QUERY
                if(g6n_bvh_extension_ready)
#endif
                g6p_apply(data);
            }
#endif
        }unlock();
    }
    return rc;
}
int g6n_rate(int handle,int rate){
    if(S->ready){lock();S->runtime.original_rate=rate;if(S->runtime.rate_active&&rate>0)rate=0;unlock();}
    return ((int(*)(int,int))C->rate)(handle,rate);
}
int g6n_link(void* link,uint32_t mode,uint64_t cmd,uint32_t words){
    int native=0;uint32_t* ui=0;
    if(S->ready&&C->armed&&S->gpu[1]){lock();native=g6t_native_pending(&S->runtime,S->taa_count);
        if(native)ui=S->runtime.memory.root[S->runtime.native_slot]->ui;unlock();}
    if(S->ready&&C->armed&&S->gpu[1]){
        while(__atomic_exchange_n(&S->final_lock,1,__ATOMIC_ACQUIRE))__asm__ volatile("pause");
        g6f_link(&S->final_color,S->gpu[1]+G6N_TAIL+0x11000,cmd,words,native,ui);
        __atomic_store_n(&S->final_lock,0,__ATOMIC_RELEASE);
    }
    return ((int(*)(void*,uint32_t,uint64_t,uint32_t))C->link)(link,mode,cmd,words);
}
int g6n_setflip(uint32_t** cursor,uint32_t size,uint32_t queue,int handle,int index,int mode,uint64_t arg){
    uint32_t* begin=*cursor;int rc=((SetFlip)C->setflip)(cursor,size,queue,handle,index,mode,arg);
    if(S->ready)++S->flip_count;
    if(rc||!S->ready||!S->thread_started||!C->armed||index<0||index>1||size!=64||queue||*cursor!=begin+64)return rc;
    // Original verified 18-word SetFlip sequence + 46-word NOP reservation.
    // Repack INSIDE that reservation; native cursor and surrounding DCB stay intact.
    if(begin[0]!=0xc0027904||begin[4]!=0xc0043704||begin[10]!=0xc0064900||begin[18]!=0xc02c1000){++S->format_rejected;return rc;}
    lock();
    refresh_free_outputs(S->profile);
    if(S->depth[0]&&(S->runtime.input.mode||S->runtime.off_tags)){
        struct g6t_root source;zero(&source,sizeof(source));
        tsharp(source.color,S->color[index],S->profile);copy(source.depth,S->depth,32);copy(source.motion,S->motion,32);copy(source.dims,S->dims,16);source.header[14]=S->profile;
        copy(source.camera,S->camera,sizeof(source.camera));
#ifdef G6_HISTORY_NATIVE
        g6n_motion_publish(source.camera,S->camera_generation);
#endif
        // Require the complete final chain recorded for this submission. If a
        // shader was not recognized, retain the accepted pure-scene fallback.
        unsigned changed=0;
        while(__atomic_exchange_n(&S->final_lock,1,__ATOMIC_ACQUIRE))__asm__ volatile("pause");
        for(unsigned k=0;k<G6F_COUNT;++k){if(S->final_color.draws[k]!=S->final_seen[k])changed|=1u<<k;S->final_seen[k]=S->final_color.draws[k];}
        __atomic_store_n(&S->final_lock,0,__ATOMIC_RELEASE);
        const int final=(changed&0x15)==0x15||(changed&0xa)==0xa;
        if(S->runtime.native_color)S->runtime.native_color=final?2:1;
        if(final)source.camera[G6A_COLOR]=2; // Native postprocessed color, UI and final output conversion.

        uint32_t signal[8],wait[7];
        int slot=g6t_prepare(&S->runtime,(unsigned)index,arg,&source,S->taa_count,((uint64_t(*)(void))C->time)(),signal,wait);
        if(slot>=0){
            uint32_t native[18],ack[8];
            g6t_graphics_signal(ack,S->runtime.memory.done_va[slot]+G6T_GRAPHICS_ACK_OFFSET,
                (uint32_t)S->runtime.schedule.slots[slot].fence);
            // Acknowledge only AFTER graphics has consumed the compute wait.
            // Keep the entire sequence inside the original 64-word reservation.
            copy(native,begin,sizeof(native));copy(begin,signal,sizeof(signal));copy(begin+8,wait,sizeof(wait));
            copy(begin+15,ack,sizeof(ack));copy(begin+23,native,sizeof(native));
            begin[41]=0xc0151000;for(unsigned i=42;i<64;++i)begin[i]=0;
            __asm__ volatile("sfence":::"memory");S->last_arg=arg;++S->encoded;
            uint64_t n=S->exchange.published+1;struct g6a_frame_slot* f=&S->exchange.frames[(n-1)%G6A_FRAME_SLOTS];
            __atomic_store_n(&f->guard,n*2-1,__ATOMIC_RELEASE);
            copy(f->frame.tag,S->runtime.memory.root[slot]->color_tag,sizeof(f->frame.tag));
            copy(f->frame.camera,S->runtime.memory.root[slot]->camera,sizeof(f->frame.camera));
            __atomic_store_n(&f->guard,n*2,__ATOMIC_RELEASE);__atomic_store_n(&S->exchange.published,n,__ATOMIC_RELEASE);
        }else ++S->skipped;
    }
    unlock();return rc;
}
