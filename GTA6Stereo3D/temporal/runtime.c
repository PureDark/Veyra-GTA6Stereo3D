#include "runtime.h"
static void zero(void* p,unsigned n){volatile unsigned char* b=p;while(n--)*b++=0;}
void g6t_open(struct g6t_runtime* r,struct g6t_api api,struct g6t_memory memory,int handle,int rate){
    zero(r,sizeof(*r));r->native_slot=-1;r->api=api;r->memory=memory;r->handle=handle;r->original_rate=rate;g6t_init(&r->schedule,1);
}
void g6t_transport(struct g6t_runtime* r,unsigned mode){
    if(mode>1)return;
    r->requested_transport=mode;
    if(mode==r->transport||r->native_slot>=0)return;
    // READY has completed on GPU and has never been queued to VideoOut.
    // Retire it here even if its native color flip was already skipped.
    for(unsigned i=0;i<2;++i)if(r->schedule.slots[i].phase==G6T_READY)r->schedule.slots[i].phase=G6T_FREE;
    for(unsigned i=0;i<2;++i)if(r->schedule.slots[i].phase!=G6T_FREE)return;
    if(!mode&&r->input.mode&&!r->rate_active){
        if(r->api.rate(r->handle,0)!=0)return;
        r->rate_active=1;
    }
    r->transport=(uint8_t)mode;
    r->taa_deadline_us=0;
    if(mode&&r->rate_active&&r->api.rate(r->handle,r->original_rate)==0)
        r->rate_active=0;
}
int g6t_native_pending(const struct g6t_runtime* r,uint64_t taa){
    int slot=r->native_slot;
    return r->input.mode&&r->native_color&&slot>=0&&slot<2&&taa&&r->native_taa==taa&&r->schedule.slots[slot].phase==G6T_RESERVED;
}
int g6t_reserve_color_mask(struct g6t_runtime* r,uint64_t taa,unsigned writable){
    if(!r->input.mode||r->transport!=r->requested_transport||r->native_slot>=0||!taa||r->ticket==0xffffffffu)return -1;
    for(unsigned i=0;i<2;++i)if((writable&(1u<<i))&&r->schedule.slots[i].phase==G6T_FREE){
        uint32_t pair=r->schedule.next_pair++,ticket=++r->ticket;
        r->schedule.slots[i]=(struct g6t_slot){G6T_RESERVED,pair,0,1,ticket,0,0,
            0x4736000000000000ull|((r->schedule.epoch++&0xffffull)<<32)|pair};
        // Never reuse a previous frame's UI descriptor on a missing UI pass.
        if(r->memory.root[i]){
            r->memory.root[i]->ped_render=0;
            for(unsigned k=0;k<8;++k)r->memory.root[i]->ui[k]=0;
        }
        r->native_slot=(int32_t)i;r->native_taa=taa;return (int)i;
    }
    return -1;
}
int g6t_reserve_color(struct g6t_runtime* r,uint64_t taa){return g6t_reserve_color_mask(r,taa,3);}
int g6t_set_mode(struct g6t_runtime* r,unsigned mode){
    if(mode>2)return 0;
    if(mode==(r->input.mode?1u:r->camera_only?2u:0u))return 1;
    if(mode==1&&!r->transport){
        if(r->api.rate(r->handle,0)!=0)return 0;
        r->rate_active=1;
    }
    r->input.mode=mode==1;r->camera_only=mode==2;
    r->off_tags=r->input.mode?0:120;
    r->taa_deadline_us=0;g6t_enable(&r->schedule,(int)r->input.mode);
    return 1;
}
unsigned g6t_buttons(struct g6t_runtime* r,unsigned buttons,int valid){
    unsigned old=r->input.mode,out=g6_input_update(&r->input,buttons,valid);
    if(old!=r->input.mode){
        r->input.mode=old;
        g6t_set_mode(r,r->camera_only?0u:old?2u:1u);
    }
    return out;
}
int g6t_prepare(struct g6t_runtime* r,unsigned color,uint64_t arg,const struct g6t_root* source,uint64_t taa,uint64_t stamp,uint32_t signal[8],uint32_t wait[7]){
    if(color>1||(!r->input.mode&&!r->off_tags))return -1;
    if(source->dims[0]!=1920||source->dims[1]!=1080||source->dims[2]!=1920||source->dims[3]!=1080)return -1;
    unsigned profile=source->header[14];if(profile!=1&&profile!=2)return -1;
    unsigned marker_only=!r->input.mode;
    // Reserve a free slot for the NORMAL marker too; it remains WRITING until
    // GPU completion and can never reuse a currently displayed data resource.
    if(marker_only)r->schedule.enabled=1;
    uint32_t ticket=0;int slot=-1;
    if(r->native_slot>=0){
        if(r->native_taa!=taa){r->schedule.enabled=r->input.mode;return -1;}
        slot=r->native_slot;struct g6t_slot* s=&r->schedule.slots[slot];
        if(s->phase!=G6T_RESERVED){r->schedule.enabled=r->input.mode;return -1;}
        if(!r->memory.root[slot]->extra){r->schedule.enabled=r->input.mode;return -1;}
        ticket=(uint32_t)s->fence;s->phase=G6T_WRITING;s->color_index=color;s->color_arg=arg;
        r->native_slot=-1;
    }else {
        if(!marker_only&&r->transport!=r->requested_transport)return -1;
        if((r->native_color&&!marker_only)||r->ticket==0xffffffffu){r->schedule.enabled=r->input.mode;return -1;}
        ticket=++r->ticket;slot=g6t_begin(&r->schedule,color,arg,ticket);
    }
    r->schedule.enabled=r->input.mode;if(slot<0)return -1;
    r->schedule.slots[slot].send_data=!marker_only&&!r->transport;
    struct g6t_root* root=r->memory.root[slot];
    // Output descriptors belong to the independently registered slot, not source.
    for(unsigned i=0;i<8;++i){root->color[i]=source->color[i];root->depth[i]=source->depth[i];root->motion[i]=source->motion[i];}
    for(unsigned i=0;i<4;++i)root->dims[i]=source->dims[i];
    uint32_t pair=r->schedule.slots[slot].pair;
    for(unsigned i=0;i<G6T_CAMERA_WORDS;++i)root->camera[i]=source->camera[i];
    if(marker_only||!r->native_color)root->ped_render=0;
    if(marker_only||r->native_color!=2)for(unsigned i=0;i<8;++i)root->ui[i]=0;
    g6t_camera_seal(root->camera,pair,taa,stamp);
    root->reserved[0]=r->transport;
    g6t_headers(root,pair,profile,taa,stamp);if(marker_only)g6t_tag(root->color_tag,0,pair);
    if(!root->extra){r->schedule.slots[slot].phase=r->native_color?G6T_RESERVED:G6T_FREE;return -1;}
    volatile uint32_t* extra=(volatile uint32_t*)(root->extra+G6T_CHECKS);
    for(unsigned i=0;i<16;++i)extra[i]=root->metadata[i];
    for(unsigned copy=0;copy<3;++copy)for(unsigned i=0;i<256;++i)extra[16+copy*256+i]=root->camera[i];
    if(root->header[13]&2u){
        const unsigned end=(G6T_METADATA_BYTES+2*G6T_PED_BYTES)/4;
        extra[end]=extra[end+1]=0;
    }
    extra[784]=extra[785]=0; // Bounded final cross-word reads use zero padding.
    // The graphics queue still consumes done after compute completes. Its own
    // acknowledgement prevents a new generation from erasing that pending wait.
    *r->memory.done[slot]=0;
    r->memory.done[slot][G6T_GRAPHICS_ACK_OFFSET/sizeof(uint32_t)]=0;
    unsigned words=g6t_commands(r->memory.commands[slot],r->memory.root_va[slot],r->memory.encode_va,r->memory.marker_va,
        r->memory.producer_va[slot],r->memory.done_va[slot],ticket,(marker_only?1:r->native_color==2?3:r->native_color?2:0)|(r->transport?4:0));
    __asm__ volatile("sfence" ::: "memory");
    struct g6t_submit submit={r->memory.commands_va[slot],words,0,{0,0,0}};
    if(r->api.compute(0x48,&submit)!=0){
        // Native color stores may already be queued on the graphics queue.
        // Keep ownership pinned when no encoder fence can prove completion.
        r->schedule.slots[slot].phase=r->native_color?G6T_RESERVED:G6T_FREE;return -1;
    }
    g6t_graphics_signal(signal,r->memory.producer_va[slot],ticket);
    g6t_graphics_wait(wait,r->memory.done_va[slot],ticket);
    if(marker_only)--r->off_tags;
    return slot;
}
void g6t_tick(struct g6t_runtime* r){
    // Per-slot completion values may finish out of order; do not promote another
    // slot merely because this one's ticket is larger.
    for(unsigned i=0;i<2;++i){struct g6t_slot* p=&r->schedule.slots[i];
        if(p->phase==G6T_WRITING&&*r->memory.done[i]==(uint32_t)p->fence&&
           r->memory.done[i][G6T_GRAPHICS_ACK_OFFSET/sizeof(uint32_t)]==(uint32_t)p->fence)
            p->phase=r->input.mode&&p->send_data?G6T_READY:G6T_FREE;}
    uint64_t status[16];zero(status,sizeof(status));if(r->api.status(r->handle,status)!=0)return;
    struct g6t_flip f={status[0],status[3],(uint32_t)status[7],(uint32_t)status[6],(uint32_t)(status[6]>>32)};
    int slot=g6t_poll(&r->schedule,f);
    if(slot>=0){int rc=r->api.flip(r->handle,slot+2,1,(int64_t)r->schedule.slots[slot].data_arg);g6t_submitted(&r->schedule,(unsigned)slot,f,rc);}
    if(r->rate_active&&(r->transport||(!r->input.mode&&!r->off_tags))&&
       r->schedule.slots[0].phase==G6T_FREE&&r->schedule.slots[1].phase==G6T_FREE)
        if(r->api.rate(r->handle,r->original_rate)==0)r->rate_active=0;
}
uint32_t g6t_taa_delay(struct g6t_runtime* r,uint64_t now){
    if(!r->rate_active||r->transport){r->taa_deadline_us=0;return 0;}
    const uint32_t interval=33367;
    if(r->taa_deadline_us<now||r->taa_deadline_us>now+interval)r->taa_deadline_us=now;
    uint32_t delay=(uint32_t)(r->taa_deadline_us-now);r->taa_deadline_us+=interval;return delay;
}
