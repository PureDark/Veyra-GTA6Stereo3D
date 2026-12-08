#include "native_motion_camera.h"
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const unsigned char* x=a;const unsigned char* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static int identity(const struct g6hs_identity* a,const struct g6hs_identity* b){
    return a->generation==b->generation&&a->owner==b->owner&&a->primary==b->primary&&
        a->eye==b->eye&&a->history==b->history&&a->settings==b->settings&&a->motion_mode==b->motion_mode;
}
static int reject(struct g6mc_state* s){
    ++s->rejected;s->armed=0;
    __atomic_store_n(&s->applied_generation,0,__ATOMIC_RELEASE);
    __atomic_store_n(&s->result,G6MC_REJECTED,__ATOMIC_RELEASE);return G6MC_REJECTED;
}
void g6mc_graph(struct g6mc_state* s,const struct g6hs_context* h){
    if(!s)return;
    ++s->graphs;
    __atomic_store_n(&s->applied_generation,0,__ATOMIC_RELEASE);
    __atomic_store_n(&s->result,G6MC_REJECTED,__ATOMIC_RELEASE);
    s->armed=0;s->postfx=0;s->reference_generation=0;
    if(!h||!h->active||h->failed||!h->identity.generation||!h->identity.owner||
       !h->identity.primary||h->identity.eye>1||h->identity.motion_mode>1){
        s->last_generation=0;s->cold_floor=0;++s->rejected;return;
    }
    const struct g6hs_identity* id=&h->identity;
    if(id->generation<=s->last_generation){++s->duplicates;++s->rejected;return;}
    if(!s->last_generation||id->generation!=s->last_generation+1||
       id->owner!=s->identity.owner||id->primary!=s->identity.primary||
       id->history!=s->identity.history||id->settings!=s->identity.settings||
       id->motion_mode!=s->identity.motion_mode||h->epoch!=s->epoch||h->reset_event!=s->reset_event)
        s->cold_floor=id->generation;
    s->identity=*id;s->epoch=h->epoch;s->reset_event=h->reset_event;
    s->graph=h->prepared_graph;s->last_generation=id->generation;s->armed=1;
    if(id->motion_mode==G6MC_NATIVE){
        __atomic_store_n(&s->result,G6MC_UNMODIFIED,__ATOMIC_RELAXED);
        __atomic_store_n(&s->applied_generation,id->generation,__ATOMIC_RELEASE);
    }
}
void g6mc_graph_postfx(struct g6mc_state* s,const struct g6hs_context* h){
    g6mc_graph(s,h);
    if(s&&s->armed&&s->identity.motion_mode==G6MC_NATIVE){
        s->postfx=1;s->result=G6MC_REJECTED;
        __atomic_store_n(&s->applied_generation,0,__ATOMIC_RELEASE);
    }
}
int g6mc_prepared(struct g6mc_state* s,const struct g6hs_context* h,void* pointer){
    if(!s)return G6MC_REJECTED;
    if(!s->armed||!h||!h->active||!h->prepared||h->failed||
       !identity(&s->identity,&h->identity)||s->graph!=h->prepared_graph||
       s->epoch!=h->epoch||s->reset_event!=h->reset_event||
       (uint64_t)(uintptr_t)pointer!=s->identity.primary+0x770)return reject(s);
    if(s->identity.motion_mode==G6MC_NATIVE&&!s->postfx)return G6MC_UNMODIFIED;
    if(__atomic_load_n(&s->applied_generation,__ATOMIC_ACQUIRE)){
        /* A second native prepare could have replaced the viewport again.
           Never advertise the first mutation for a later unmodified copy. */
        ++s->duplicates;return reject(s);
    }
    const struct g6hc_camera* c=&h->camera;
    if(c->generation!=s->identity.generation||c->owner!=s->identity.owner||
       c->eye!=s->identity.eye||c->history!=s->identity.history||c->settings!=s->identity.settings)return reject(s);
    unsigned char* v=pointer;
    /* Once per prepare, not per draw. Captured current facts must still be the
       exact native data, so a later mutation cannot inherit the frozen token. */
    if(!equal(v+0x280,c->view,64)||!equal(v+0x2c0,c->projection,64)||
       !equal(v+0x400,c->origin,16)||!equal(v+0x708,c->jitter,8))return reject(s);
    const struct g6hc_camera* p=&h->previous[c->eye];
    if(p->generation<s->cold_floor||c->generation<2||p->generation!=c->generation-2)p=0;
    static const unsigned char current[480]={0};unsigned char previous[480];
    int result=g6hc_build(previous,current,c,p);
    if(!result)return reject(s);
    /* Production GPU composition publishes private consumer constants only.
       Shared N-1 effects must keep their original native common-CB source. */
    if(!s->postfx){copy(v+0x380,previous+0xe0,64);copy(v+0x3c0,previous+0x120,64);}
    copy(s->previous_view,previous+0xe0,64);copy(s->previous_projection,previous+0x120,64);
    s->reference_generation=result==G6MC_WARM?p->generation:c->generation;
    ++s->applied;if(result==G6MC_WARM)++s->warm;else ++s->cold;
    __atomic_store_n(&s->result,result,__ATOMIC_RELAXED);
    __atomic_store_n(&s->applied_generation,c->generation,__ATOMIC_RELEASE);
    return result;
}
int g6mc_previous(const struct g6mc_state* s,uint64_t generation,float view[16],float projection[16]){
    int result=g6mc_query(s,generation,0);
    if(result<=0||!view||!projection)return G6MC_REJECTED;
    copy(view,s->previous_view,64);copy(projection,s->previous_projection,64);return result;
}
int g6mc_query(const struct g6mc_state* s,uint64_t generation,struct g6mc_reference* out){
    if(!s||!generation||__atomic_load_n(&s->applied_generation,__ATOMIC_ACQUIRE)!=generation)return G6MC_REJECTED;
    int result=__atomic_load_n(&s->result,__ATOMIC_ACQUIRE);
    if(result<0||!s->armed||s->identity.generation!=generation)return G6MC_REJECTED;
    if(out){out->generation=generation;out->reference_generation=s->reference_generation;
        out->mode=s->identity.motion_mode;out->eye=s->identity.eye;out->result=result;}
    return result;
}
