#include "native.h"
#ifdef G6_NATIVE_TEST
extern struct g6n_config test_config;
extern struct g6n_state test_state;
#define C (&test_config)
#define S (&test_state)
#else
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
#define C (&g6n_configuration)
#define S (&g6n_storage)
#endif
// Initialized data is part of the PIC image; no new native state/layout fields.
static struct g6e_period native_period={.original=G6E_PHASES};
void g6n_jitter_at(void* context,uint64_t caller,unsigned output_slot){
    void(*original)(void*)=(void*)C->jitter;
    if(!original)return;
    if((!S->ready||!C->armed||!S->runtime.input.mode)&&C->jitter_context==(uint64_t)context)
        g6e_period_update(&native_period,context,0);
    // The generator also services other cameras. Only the verified gameplay
    // call and native TAA2 object participate in the alternating-eye sequence.
    if(!S->ready||!C->armed||!C->scene_global||!C->jitter_context||
       (uint64_t)context!=C->jitter_context||caller!=0xe77e92||!C->jitter_slots){original(context);return;}
    // Native TAA writes counter % period back to each CPU slot at completion.
    // Keep that scheduling in mono; AFW borrows only its selected slot below.
    g6e_period_update(&native_period,context,S->runtime.input.mode!=0);
    __atomic_add_fetch(&S->jitter_calls,1,__ATOMIC_RELAXED);
    __atomic_store_n(&S->jitter_source.frame,0,__ATOMIC_RELEASE);
    int borrowed=0;
    if(!__atomic_exchange_n(&S->camera_lock,1,__ATOMIC_ACQUIRE)){
        uint64_t now=((uint64_t(*)(void))C->time)();
        struct g6a_camera_state* s=&S->camera_control;
        g6a_accept(s,&S->exchange.incoming,C->session,now);
        uint64_t render=__atomic_load_n(&S->taa_count,__ATOMIC_ACQUIRE)+1;
        unsigned slot=*(const uint32_t*)C->jitter_slots;
        const struct g6a_control* command=&s->command;
        if(S->runtime.input.mode&&command->enabled&&command->projection!=G6A_OPENXR_MONO&&s->received&&now>=s->received&&now-s->received<=500000&&
           now>=S->main_viewport_time&&now-S->main_viewport_time<=250000&&command->not_before_frame<=render&&
           slot<2&&slot==output_slot&&S->jitter_generation!=UINT64_MAX&&s->frame!=UINT64_MAX&&render){
            // Generation and scene must share this identity even if a different
            // CPU slot completes TAA between their hooks. Wire numbering remains
            // the actual render/TAA count assigned later to each viewport copy.
            uint64_t frame=S->jitter_generation+1;
            if(frame<=s->frame)frame=s->frame+1;
            if(frame<render)frame=render;
            S->jitter_generation=frame;
            unsigned eye=g6e_predict_eye(s->frame,s->eye,frame);
            uint32_t history=s->history+(!s->active||s->settings!=command->settings);
            S->jitter_source.stamp=now;S->jitter_source.slot=slot;S->jitter_source.eye=eye;
            S->jitter_source.history=history;S->jitter_source.settings=command->settings;
            __atomic_store_n(&S->jitter_source.frame,frame,__ATOMIC_RELEASE);
            g6e_drain(&S->jitter,&S->jitter_completions);
            borrowed=g6e_begin(&S->jitter,context,slot,frame,eye,history,command->settings,now);
        }else g6e_disable(&S->jitter);
        __atomic_store_n(&S->camera_lock,0,__ATOMIC_RELEASE);
    }else g6e_disable(&S->jitter);
    if(!borrowed)__atomic_add_fetch(&S->jitter_rejected,1,__ATOMIC_RELAXED);
    original(context);
    if(borrowed)g6e_end(&S->jitter,context);
    g6e_drain(&S->jitter,&S->jitter_completions);
    g6n_history_event(G6H_JITTER);
}
void g6n_jitter(void* context){
    const uint64_t caller=(uint64_t)__builtin_return_address(0);
    unsigned slot=2;
    if(S->ready&&C->armed&&C->jitter_context==(uint64_t)context&&caller==0xe77e92&&C->jitter_slots){
        uint64_t tls;__asm__ volatile("mov %%fs:0,%0":"=r"(tls));
        unsigned flags=*(const uint32_t*)(tls-0xf0);
        slot=((const uint32_t*)C->jitter_slots)[(flags&0x26)?1:0];
    }
    g6n_jitter_at(context,caller,slot);
}
void g6n_jitter_raster(const void* viewport,float raster[2]){
    const unsigned char* v=viewport;
    const float* extent=(const float*)(v+0x720);
    const float* jitter=(const float*)(v+0x708);
    for(unsigned i=0;i<2;++i)raster[i]=jitter[i]*(unsigned)(extent[i]+.5f);
}
void g6n_jitter_complete(void* context,const uint32_t camera[256],const float raster[2],uint64_t source_frame){
    if(!C->jitter_context||(uint64_t)context!=C->jitter_context||!(camera[2]&1)||
       camera[G6A_STATUS]!=G6A_CAMERA_ACTIVE||camera[G6A_EYE]>=G6A_MONO)return;
    if(source_frame)g6e_submit(&S->jitter,&S->jitter_completions,source_frame,camera[G6A_EYE],camera[G6A_HISTORY],camera[G6A_SETTINGS],raster);
}
