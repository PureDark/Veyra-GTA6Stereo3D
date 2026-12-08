#include "gi_probe_cold.h"
#include "gi_probe_cold_data.h"
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static void copy(void* d,const void* p,unsigned n){uint8_t* a=d;const uint8_t* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const uint8_t* x=a;const uint8_t* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static uint32_t hash(const void* p,unsigned n){const uint8_t* b=p;uint32_t h=2166136261u;while(n--)h=(h^*b++)*16777619u;return h;}
int g6pc_prepare(struct g6pc_state* s,uint64_t scratch,uint64_t program){
    if(!s||!ptr(scratch)||(scratch&255)||!ptr(program)||s->rejected)return 0;
    if(s->ready)return s->original==program;
    uint64_t wrapper=*(const uint64_t*)(program+0x100);
    if(!ptr(wrapper))return 0;
    uint64_t at=*(const uint64_t*)(wrapper+0x20),code=*(const uint64_t*)(wrapper+0x10);
    if(!ptr(at)||!ptr(code)||(code&255))return 0;
    const uint32_t* table=(const uint32_t*)at;
    if(table[0]!=0x20c||table[2]!=0x20d||table[3]||table[4]!=0x22a||table[5]!=0x280054d0u||
       table[8]!=0x212||table[9]!=0x402c0309u||table[10]!=0x213||table[11]!=0x8088||
       table[14]!=0x207||table[15]!=32||table[16]!=0x208||table[17]!=1||
       ((uint64_t)table[1]<<8)!=code||hash((const void*)code,0x54d0)!=0xdf574911u||
       !equal((const void*)(code+0x368),g6pc_original,8))goto invalid;
    uint64_t owned_table=scratch+0x6000,owned_wrapper=scratch+0x6100,owned_program=scratch+0x6200;
    copy((void*)scratch,(const void*)code,0x54d0);
    copy((void*)(scratch+0x368),g6pc_patch,sizeof(g6pc_patch));
    copy((void*)(scratch+0x5500),g6pc_suffix,sizeof(g6pc_suffix));
    copy((void*)owned_table,table,80);*(uint32_t*)(owned_table+4)=(uint32_t)(scratch>>8);
    copy((void*)owned_wrapper,(const void*)wrapper,0x80);
    *(uint64_t*)(owned_wrapper+0x10)=scratch;*(uint64_t*)(owned_wrapper+0x20)=owned_table;
    copy((void*)owned_program,(const void*)program,0x150);*(uint64_t*)(owned_program+0x100)=owned_wrapper;
    s->original=program;s->owned=owned_program;__asm__ volatile("sfence":::"memory");s->ready=1;return 1;
invalid:
    ++s->rejected;return 0;
}
uint64_t g6pc_program(const struct g6pc_state* s,uint64_t program){return s&&s->ready&&s->original==program?s->owned:0;}
