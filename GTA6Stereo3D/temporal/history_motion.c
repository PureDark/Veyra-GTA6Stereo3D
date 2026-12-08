#include "history_motion.h"
#include "gi_motion_shader_data.h"
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const unsigned char* x=a;const unsigned char* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static uint32_t hash(const void* p,unsigned n){const unsigned char* b=p;uint32_t h=2166136261u;while(n--)h=(h^*b++)*16777619u;return h;}
void g6hm_direct_parameters(struct g6hm_parameters* p,uint64_t tag,uint64_t generation,int valid){
    if(!p)return;
    unsigned char* b=(void*)p;for(unsigned i=0;i<sizeof(*p);++i)b[i]=0;
    p->reserved0=1;p->valid=!!valid&&tag&&!(tag&7)&&generation;
    p->reserved2[0]=(uint32_t)tag;p->reserved2[1]=(uint32_t)(tag>>32);
    p->reserved2[2]=(uint32_t)generation;p->reserved2[3]=(uint32_t)(generation>>32);
}
int g6hm_prepare(struct g6hm_state* s,uint64_t scratch){
    if(!s||!ptr(scratch)||(scratch&255)||s->rejected)return 0;if(s->ready)return 1;
    uint64_t material=*(const uint64_t*)0xb7f0430ull;
    if(!ptr(material))return 0;
    unsigned technique=*(const uint8_t*)0xb7f0438ull;
    /* Only the inspected ScreenProbes technique has these pass indices. */
    if(technique!=1){++s->rejected;return 0;}
    uint64_t programs=*(const uint64_t*)(material+0xc60),techniques=*(const uint64_t*)(material+0xc68),passes=*(const uint64_t*)(material+0xc70);
    if(!ptr(programs)||!ptr(techniques)||!ptr(passes))return 0;
    unsigned base=(*(const uint32_t*)(techniques+4*technique)>>15)&511;
    for(unsigned i=0;i<2;++i){
        const struct g6g_motion_shader_patch* patch=&g6g_motion_shader_patches[i];
        unsigned index=*(const uint8_t*)(passes+24*(base+patch->pass_index)+5);
        uint64_t program=*(const uint64_t*)(programs+8*index);
        if(!ptr(program))return 0;
        uint64_t wrapper=*(const uint64_t*)(program+0x100);if(!ptr(wrapper))return 0;
        uint64_t at=*(const uint64_t*)(wrapper+0x20);if(!ptr(at))return 0;
        const uint32_t* table=(const uint32_t*)at;
        if(table[0]!=0x20c||table[2]!=0x20d||table[3]||table[4]!=0x22a||table[8]!=0x212||table[9]!=0x402c0306||
            table[14]!=0x207||table[15]!=8||table[16]!=0x208||table[17]!=4||(table[5]&0xffffff)!=patch->native_bytes)goto invalid;
        uint64_t code=(uint64_t)table[1]<<8;
        if(!ptr(code)||*(const uint64_t*)(wrapper+0x10)!=code||hash((const void*)code,patch->native_bytes)!=patch->native_fnv32||
            !equal((const void*)(code+patch->patch_x),patch->original_x,8)||!equal((const void*)(code+patch->patch_y),patch->original_y,8)||
            !equal((const void*)(code+patch->gate),patch->gate_original,8))goto invalid;
        uint64_t variant=scratch+i*0x10000,owned_table=variant+0xf000,owned_wrapper=variant+0xf100,owned_program=variant+0xf200;
        if(patch->suffix_offset+patch->suffix_bytes>0xf000)goto invalid;
        copy((void*)variant,(const void*)code,patch->native_bytes);
        copy((void*)(variant+patch->patch_x),patch->replacement_x,8);copy((void*)(variant+patch->patch_y),patch->replacement_y,8);
        copy((void*)(variant+patch->gate),patch->gate_replacement,8);
        copy((void*)(variant+patch->suffix_offset),i?g6g_motion_suffix_54:g6g_motion_suffix_53,patch->suffix_bytes);
        copy((void*)owned_table,table,80);uint32_t* out=(void*)owned_table;
        /* Preserve the native 0x22a register pair, as in the validated TAA
           suffix path; its hardware meaning is not a host byte-count field. */
        out[1]=(uint32_t)(variant>>8);
        out[9]=(table[9]&~patch->vgpr_mask)|patch->vgpr_value;
        copy((void*)owned_wrapper,(const void*)wrapper,0x80);
        *(uint64_t*)(owned_wrapper+0x10)=variant;*(uint64_t*)(owned_wrapper+0x20)=owned_table;
        copy((void*)owned_program,(const void*)program,0x150);*(uint64_t*)(owned_program+0x100)=owned_wrapper;
        s->programs[i].original=program;s->programs[i].owned=owned_program;s->programs[i].ready=1;
    }
    __asm__ volatile("sfence":::"memory");s->ready=1;return 1;
invalid:
    ++s->rejected;return 0;
}
uint64_t g6hm_program(const struct g6hm_state* s,uint64_t original){
    if(s&&s->ready)for(unsigned i=0;i<2;++i)if(s->programs[i].ready&&s->programs[i].original==original)return s->programs[i].owned;
    return 0;
}
unsigned g6hm_code_bytes(const struct g6hm_state* s,uint64_t owned){
    if(s&&s->ready)for(unsigned i=0;i<2;++i)if(s->programs[i].owned==owned)
        return g6g_motion_shader_patches[i].suffix_offset+g6g_motion_shader_patches[i].suffix_bytes;
    return 0;
}
