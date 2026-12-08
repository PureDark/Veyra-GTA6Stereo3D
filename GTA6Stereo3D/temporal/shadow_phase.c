#include "shadow_phase.h"
#include "shadow_phase_data.h"
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static void copy(void* d,const void* p,unsigned n){uint8_t* a=d;const uint8_t* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const uint8_t* x=a;const uint8_t* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static uint32_t hash(const void* p,unsigned n){const uint8_t* b=p;uint32_t h=2166136261u;while(n--)h=(h^*b++)*16777619u;return h;}
int g6sp_prepare(struct g6sp_state* s,const uint64_t slots[G6SP_COUNT],uint64_t pool){
    if(!s||!slots||s->rejected||!ptr(pool)||(pool&255)||pool+G6SP_POOL_BYTES>=0x4000000000ull)return 0;
    if(s->ready){
        for(unsigned i=0;i<G6SP_COUNT;++i)if(s->program[i].slot!=slots[i])return 0;
        return 1;
    }
    uint64_t cursor=pool;
    for(unsigned i=0;i<G6SP_COUNT;++i){
        const struct g6sp_spec* p=g6sp_specs+i;
        if(!ptr(slots[i]))return 0;
        for(unsigned j=0;j<i;++j)if(slots[i]==slots[j])goto reject;
        uint64_t original=*(const uint64_t*)slots[i];if(!ptr(original))return 0;
        uint64_t wrapper=*(const uint64_t*)(original+0x100);if(!ptr(wrapper))return 0;
        uint64_t table=*(const uint64_t*)(wrapper+0x20),code=*(const uint64_t*)(wrapper+0x10);
        if(!ptr(table)||!ptr(code)||(code&255))return 0;
        const uint32_t* t=(const void*)table;
        if(t[0]!=0x20c||t[2]!=0x20d||t[3]||t[4]!=0x22a||t[8]!=0x212||
           ((uint64_t)t[1]<<8)!=code||(t[5]&0xffffff)!=p->bytes||hash((const void*)code,p->bytes)!=p->hash)goto reject;
        unsigned metadata=(p->bytes+255)&~255u,size=metadata+0x300;
        if(size>pool+G6SP_POOL_BYTES-cursor)goto reject;
        copy((void*)cursor,(const void*)code,p->bytes);
        for(unsigned j=0;j<p->count;++j){
            const struct g6sp_patch* patch=p->patch+j;
            if(patch->offset+8>p->bytes||!equal((const void*)(code+patch->offset),patch->before,8))goto reject;
            copy((void*)(cursor+patch->offset),patch->after,8);
        }
        uint64_t nt=cursor+metadata,nw=nt+0x80,np=nt+0x100;
        copy((void*)nt,(const void*)table,80);*(uint32_t*)(nt+4)=(uint32_t)(cursor>>8);
        copy((void*)nw,(const void*)wrapper,0x80);
        *(uint64_t*)(nw+0x10)=cursor;*(uint64_t*)(nw+0x20)=nt;
        copy((void*)np,(const void*)original,0x150);*(uint64_t*)(np+0x100)=nw;
        s->program[i]=(struct g6sp_program){slots[i],original,np};cursor+=size;
    }
    s->used_bytes=(uint32_t)(cursor-pool);__asm__ volatile("sfence":::"memory");s->ready=1;return 1;
reject:
    ++s->rejected;return 0;
}
int g6sp_select(struct g6sp_state* s){
    if(!s||!s->ready||s->rejected||s->selected)return 0;
    for(unsigned i=0;i<G6SP_COUNT;++i)if(*(const uint64_t*)s->program[i].slot!=s->program[i].original){++s->rejected;return 0;}
    for(unsigned i=0;i<G6SP_COUNT;++i)*(uint64_t*)s->program[i].slot=s->program[i].owned;
    s->selected=1;++s->selections;return 1;
}
int g6sp_restore(struct g6sp_state* s){
    if(!s||!s->ready||!s->selected)return 1;
    int ok=1;
    for(unsigned i=0;i<G6SP_COUNT;++i){
        const struct g6sp_program* p=s->program+i;uint64_t* slot=(void*)p->slot;
        if(*slot==p->owned)*slot=p->original;else if(*slot!=p->original)ok=0;
    }
    s->selected=0;++s->restores;if(!ok)++s->rejected;return ok;
}
