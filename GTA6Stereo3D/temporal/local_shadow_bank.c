#include "local_shadow_bank.h"

static void copy(void* d,const void* p,size_t n){uint8_t* a=d;const uint8_t* b=p;while(n--)*a++=*b++;}
static int handles_equal(const struct g6ls_image* a,const struct g6ls_image* b){
    for(unsigned i=0;i<G6LS_HANDLES;++i)if(a->handle[i]!=b->handle[i])return 0;return 1;
}
uintptr_t g6ls_alias_address(unsigned i){
    static const uintptr_t owners[G6LS_GROUPS]={0xBDAACB0,0xBDAACD0,0xBDAAD00,0xBDAAD20,0xBDAAD40};
    return i<G6LS_HANDLES?owners[i/4]+8u*(i%4):0;
}
static int cpu_valid(const struct g6ls_cpu* c){
    if(c->shadow_index>1||c->id_index>1||c->light_count>0x180)return 0;
    for(unsigned i=0;i<2;++i){
        const struct g6ls_id_map* m=&c->ids[i];
        if(!m->groups){if(m->entries||m->buckets)return 0;}
        else if((m->groups&(m->groups-1))||m->groups>0x10000||
                m->entries>16u*m->groups||!m->buckets||(m->buckets&15))return 0;
    }
    return !c->ids[0].buckets||c->ids[0].buckets!=c->ids[1].buckets;
}
static int image_valid(const struct g6ls_image* a,unsigned enabled){
    if(!cpu_valid(&a->cpu))return 0;
    for(unsigned i=0;i<G6LS_HANDLES;++i){
        if(!!a->handle[i]!=!!(enabled&(1u<<(i/4))))return 0;
        for(unsigned j=0;j<i;++j)if(a->handle[i]&&a->handle[i]==a->handle[j])return 0;
    }return 1;
}
static int maps_separate(const struct g6ls_image* a,const struct g6ls_image* b){
    for(unsigned i=0;i<2;++i)for(unsigned j=0;j<2;++j)
        if(a->cpu.ids[i].buckets&&a->cpu.ids[i].buckets==b->cpu.ids[j].buckets)return 0;
    return 1;
}
static int separate(const struct g6ls_image* a,const struct g6ls_image* b){
    for(unsigned i=0;i<G6LS_HANDLES;++i)for(unsigned j=0;j<G6LS_HANDLES;++j)
        if(a->handle[i]&&a->handle[i]==b->handle[j])return 0;
    return maps_separate(a,b);
}
int g6ls_init(struct g6ls_bank* b,uint64_t layout,uint32_t enabled,
             const struct g6ls_image* original,const struct g6ls_image owned[2]){
    if(!b||!original||!owned||!layout||(enabled&~31u)||(enabled&27u)!=27u)return G6LS_ARGUMENT;
    if(b->ready||b->active)return G6LS_BUSY;
    if(!image_valid(original,enabled)||!image_valid(&owned[0],enabled)||!image_valid(&owned[1],enabled)||
       !separate(original,&owned[0])||!separate(original,&owned[1])||!separate(&owned[0],&owned[1]))return G6LS_ALIAS;
    copy(&b->original,original,sizeof(*original));
    for(unsigned i=0;i<2;++i){copy(&b->eye[i].image,&owned[i],sizeof(owned[i]));b->eye[i].valid=b->eye[i].phase=0;b->eye[i].last_frame=0;}
    b->layout=layout;b->enabled=enabled;b->epoch=b->frame=0;b->active=b->faulted=0;b->ready=1;return G6LS_OK;
}
int g6ls_invalidate(struct g6ls_bank* b,uint64_t epoch){
    if(!b||!b->ready)return G6LS_ARGUMENT;
    if(b->active)return G6LS_BUSY;
    b->epoch=epoch;b->eye[0].valid=b->eye[1].valid=0;b->eye[0].phase=b->eye[1].phase=0;return G6LS_OK;
}
int g6ls_begin(struct g6ls_bank* b,unsigned eye,uint64_t frame,uint64_t epoch,struct g6ls_image* n){
    if(!b||!n||eye>1||!frame||!b->ready||b->faulted)return G6LS_ARGUMENT;
    if(b->active)return G6LS_BUSY;
    if(frame<=b->eye[eye].last_frame)return G6LS_STALE;
    if(!handles_equal(n,&b->original)||!cpu_valid(&n->cpu)||
       !maps_separate(n,&b->eye[0].image)||!maps_separate(n,&b->eye[1].image))return G6LS_ALIAS;
    if(b->epoch!=epoch)g6ls_invalidate(b,epoch);
    copy(&b->original.cpu,&n->cpu,sizeof(n->cpu));
    copy(n,&b->eye[eye].image,sizeof(*n));b->active=eye+1;b->frame=frame;return G6LS_OK;
}
int g6ls_finish(struct g6ls_bank* b,uint64_t frame,int complete,struct g6ls_image* n){
    if(!b||!n||!b->active||frame!=b->frame)return G6LS_STALE;
    struct g6ls_eye* e=&b->eye[b->active-1];
    if(!handles_equal(n,&e->image)||!cpu_valid(&n->cpu)||
       !maps_separate(n,&b->original)||!maps_separate(n,&b->eye[2-b->active].image)){
        b->faulted=1;e->valid=0;return G6LS_ALIAS;
    }
    copy(&e->image.cpu,&n->cpu,sizeof(n->cpu));e->valid=!!complete;e->last_frame=frame;
    if(complete)++e->phase;
    copy(n,&b->original,sizeof(*n));b->active=0;return G6LS_OK;
}
int g6ls_warm(const struct g6ls_bank* b){return b&&b->active&&!b->faulted&&b->eye[b->active-1].valid;}
