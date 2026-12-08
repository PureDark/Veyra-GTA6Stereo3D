#include "history_lux_bank.h"
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static void copy(void* d,const void* p,unsigned n){uint8_t* a=d;const uint8_t* b=p;while(n--)*a++=*b++;}
static uint64_t code(uint64_t program,uint64_t* wrapper,uint64_t* table){
    if(!ptr(program))return 0;
    *wrapper=*(const uint64_t*)(program+0x100);if(!ptr(*wrapper))return 0;
    *table=*(const uint64_t*)(*wrapper+0x20);if(!ptr(*table))return 0;
    const uint32_t* t=(const void*)*table;
    uint64_t a=(uint64_t)t[1]<<8;
    if(t[0]!=0x20c||t[2]!=0x20d||t[3]||t[4]!=0x22a||t[8]!=0x212||
       !ptr(a)||(a&255)||*(const uint64_t*)(*wrapper+0x10)!=a)return 0;
    return a;
}
int g6lb_prepare(struct g6lb_state* s,const struct g6lb_input in[G6LX_PATCH_COUNT],
                uint64_t pool,unsigned bytes,uint64_t snapshots){
    if(!s||!in||s->rejected||!ptr(pool)||(pool&255)||!bytes||
       pool+bytes<pool||pool+bytes>=0x4000000000ull||!ptr(snapshots)||(snapshots&63))return 0;
    if(s->ready)return 1;
    uint64_t cursor=pool;
    for(unsigned i=0;i<G6LX_PATCH_COUNT;++i){
        const struct g6lb_input* p=in+i;const struct g6lx_patch* patch=g6lx_patches+i;
        uint64_t w,t,original=code(p->original,&w,&t);
        if(!ptr(p->slot)||*(const uint64_t*)p->slot!=p->original||!original||
           (*(const uint32_t*)(t+20)&0xffffff)!=patch->native_bytes||
           !g6lx_validate_native((const void*)original,patch->native_bytes,patch))goto reject;
        uint64_t source=code(p->source,&w,&t);
        if(!source||p->source_bytes<patch->native_bytes||p->source_bytes>0x10000||p->special>G6LB_NATIVE)goto reject;
        struct g6lb_program* out=s->programs+i;
        out->slot=p->slot;out->original=p->original;out->source=p->source;out->special=p->special;
        if(p->special==G6LB_NATIVE){out->owned[0]=out->owned[1]=0;continue;}
        unsigned suffix=(p->source_bytes+3)&~3u;
        unsigned tail_bytes=g6lx_suffix_bytes(patch);if(!tail_bytes)goto reject;
        unsigned metadata=(suffix+tail_bytes+255)&~255u;
        unsigned size=metadata+0x300;
        for(unsigned eye=0;eye<2;++eye){
            if(size>pool+bytes-cursor)goto reject;
            uint64_t at=snapshots+eye*64;
            uint32_t descriptor[4]={(uint32_t)at,0x00100000u|(uint32_t)(at>>32),1,0x5204};
            copy((void*)cursor,(const void*)source,p->source_bytes);
            if(!g6lx_patch_code((void*)cursor,metadata,patch,descriptor,suffix))goto reject;
            uint64_t nt=cursor+metadata,nw=nt+0x80,np=nt+0x100;
            copy((void*)nt,(const void*)t,80);*(uint32_t*)(nt+4)=(uint32_t)(cursor>>8);
            copy((void*)nw,(const void*)w,0x80);
            *(uint64_t*)(nw+0x10)=cursor;*(uint64_t*)(nw+0x20)=nt;
            copy((void*)np,(const void*)p->source,0x150);*(uint64_t*)(np+0x100)=nw;
            out->owned[eye]=np;cursor+=size;
        }
    }
    s->used_bytes=cursor-pool;__asm__ volatile("sfence":::"memory");s->ready=1;return 1;
reject:
    ++s->rejected;return 0;
}
int g6lb_restore(struct g6lb_state* s){
    if(!s||!s->ready||!s->selected)return 1;
    int ok=1;
    for(unsigned i=0;i<G6LX_PATCH_COUNT;++i){
        const struct g6lb_program* p=s->programs+i;if(p->special)continue;
        uint64_t* slot=(void*)p->slot;
        if(*slot==p->owned[0]||*slot==p->owned[1])*slot=p->original;
        else if(*slot!=p->original)ok=0;
    }
    s->selected=0;++s->restores;if(!ok)++s->rejected;return ok;
}
int g6lb_select(struct g6lb_state* s,unsigned eye){
    if(!s||!s->ready||s->rejected||eye>1||s->selected)return 0;
    for(unsigned i=0;i<G6LX_PATCH_COUNT;++i){
        const struct g6lb_program* p=s->programs+i;
        if(*(const uint64_t*)p->slot!=p->original){++s->rejected;return 0;}
    }
    for(unsigned i=0;i<G6LX_PATCH_COUNT;++i){
        const struct g6lb_program* p=s->programs+i;
        if(!p->special)*(uint64_t*)p->slot=p->owned[eye];
    }
    s->eye=eye;s->selected=1;++s->selections;return 1;
}
uint64_t g6lb_wrap(const struct g6lb_state* s,uint64_t original,uint64_t source){
    if(!s||!s->selected)return source;
    for(unsigned i=0;i<G6LX_PATCH_COUNT;++i){
        const struct g6lb_program* p=s->programs+i;
        if(p->special==G6LB_WRAPPED&&p->original==original&&p->source==source)return p->owned[s->eye];
    }
    return 0;
}
