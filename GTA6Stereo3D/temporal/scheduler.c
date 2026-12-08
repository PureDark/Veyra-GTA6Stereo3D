#include "scheduler.h"
void g6t_init(struct g6t_scheduler* s,uint32_t first){
    *s=(struct g6t_scheduler){0};s->next_pair=first;s->epoch=1;
}
void g6t_enable(struct g6t_scheduler* s,int enabled){
    s->enabled=enabled!=0;
    // Disabling cannot retire GPU or VideoOut ownership. WRITING waits for its
    // fence; QUEUED/DISPLAYED wait for observed scanout retirement.
    if(!enabled)for(unsigned i=0;i<2;++i){
        if(s->slots[i].phase==G6T_READY)s->slots[i].phase=G6T_FREE;
        if(s->slots[i].phase==G6T_WRITING)s->slots[i].send_data=0;
    }
}
int g6t_begin(struct g6t_scheduler* s,uint32_t color,uint64_t arg,uint64_t fence){
    if(!s->enabled||color>1||!fence)return -1;
    for(unsigned i=0;i<2;++i)if(s->slots[i].phase!=G6T_FREE&&s->slots[i].color_arg==arg)return -1;
    for(unsigned i=0;i<2;++i)if(s->slots[i].phase==G6T_FREE){
        uint32_t pair=s->next_pair++;
        s->slots[i]=(struct g6t_slot){G6T_WRITING,pair,color,1,fence,arg,0,
            0x4736000000000000ull|((s->epoch++&0xffffull)<<32)|pair};
        return (int)i;
    }
    return -1;
}
void g6t_complete(struct g6t_scheduler* s,uint64_t fence){
    for(unsigned i=0;i<2;++i)if(s->slots[i].phase==G6T_WRITING&&s->slots[i].fence<=fence)
        s->slots[i].phase=s->enabled&&s->slots[i].send_data?G6T_READY:G6T_FREE;
}
int g6t_poll(struct g6t_scheduler* s,struct g6t_flip f){
    for(unsigned i=0;i<2;++i){
        struct g6t_slot* p=&s->slots[i];
        if(p->phase==G6T_QUEUED&&f.current==i+2&&f.arg==p->data_arg&&f.count>p->submit_count)p->phase=G6T_DISPLAYED;
        // The pacing thread may miss the entire data scanout. An empty native
        // flip queue, another registered buffer currently displayed, and two
        // completed flips after submission prove that ownership has retired.
        // Never retire from elapsed time, CPU frames, or count alone.
        if(f.current<4&&f.current!=i+2&&!f.queued&&!f.pending&&f.count>p->submit_count&&
           (p->phase==G6T_DISPLAYED||(p->phase==G6T_QUEUED&&f.count-p->submit_count>=2)))p->phase=G6T_FREE;
        // Flip arguments are opaque, not necessarily monotonic. Only an observed
        // newer pair owned by this scheduler can prove a READY pair was skipped.
        if(p->phase==G6T_READY&&f.current<2)for(unsigned j=0;j<2;++j){
            const struct g6t_slot* next=&s->slots[j];
            uint32_t delta=next->pair-p->pair;
            if(j!=i&&next->phase!=G6T_FREE&&delta&&delta<0x80000000u&&
               next->color_index==f.current&&next->color_arg==f.arg)p->phase=G6T_FREE;
        }
    }
    if(!s->enabled||f.queued||f.pending||f.current>1)return -1;
    for(unsigned i=0;i<2;++i){struct g6t_slot* p=&s->slots[i];
        if(p->phase==G6T_READY&&p->color_index==f.current&&p->color_arg==f.arg)return (int)i;
    }
    return -1;
}
void g6t_submitted(struct g6t_scheduler* s,unsigned slot,struct g6t_flip f,int result){
    if(slot>=2||s->slots[slot].phase!=G6T_READY)return;
    if(result==0){s->slots[slot].phase=G6T_QUEUED;s->slots[slot].submit_count=f.count;}
}
