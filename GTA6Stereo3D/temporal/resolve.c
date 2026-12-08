#include "resolve.h"
#include "resolve_suffix.h"
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static void copy(void* to,const void* from,unsigned n){volatile unsigned char* d=to;const volatile unsigned char* s=from;while(n--)*d++=*s++;}
int g6t_resolve_prepare(struct g6t_resolve* state,const void* ctx,uint64_t scratch,const uint32_t targets[2][8]){
    if(!ctx||!scratch||!targets)return 0;
    uint64_t material=*(const uint64_t*)((const char*)ctx+0x1d8);
    if(!ptr(material))return 0;
    uint64_t programs=*(const uint64_t*)(material+0xc60);
    uint64_t techniques=*(const uint64_t*)(material+0xc68),passes=*(const uint64_t*)(material+0xc70);
    unsigned technique=*((const unsigned char*)ctx+0x1e0);
    if(!ptr(programs)||!ptr(techniques)||!ptr(passes)||technique>=*(const uint16_t*)(material+0xcf8))return 0;
    // Mirror the native Evaluate dispatch at 66ec4f1..66ec515: relative pass 0.
    // The old programs[2]-0xb0 heuristic found a NEIGHBOUR'S shader whenever
    // allocation order changed. Its hash could pass without that shader running.
    unsigned first=(*(const uint32_t*)(techniques+4*technique)>>15)&511;
    unsigned index=*(const unsigned char*)(passes+24*first+5);
    uint64_t program=((const uint64_t*)programs)[index];if(!ptr(program))return 0;
    uint64_t wrapper=*(const uint64_t*)(program+0x100);if(!ptr(wrapper))return 0;
    uint64_t address=*(const uint64_t*)(wrapper+0x20);if(!ptr(address)){++state->rejected;return 0;}
    volatile uint32_t* table=(volatile uint32_t*)address;
    if(state->ready){
        const uint64_t* owner=(const uint64_t*)(state->owned+0x2e00);
        if(owner[0]==wrapper+0x20&&owner[1]==program&&address==state->table&&
           *(const uint64_t*)(wrapper+0x10)==state->original)return 1;
        ++state->rejected;return 0;
    }
    // The native shader header supplies a table ADDRESS to LOAD_SH_REG_INDEX.
    // GPU execution happens after this CPU call returns. Never edit/restore
    // the table contents in place: queued packets would observe the restore.
    if(table[0]!=0x20c||table[2]!=0x20d||table[3]||table[4]!=0x22a||
       (table[5]&0xffffff)!=0x1e20||table[8]!=0x212||table[9]!=0x402c02cc||
       table[14]!=0x207||table[15]!=8||table[16]!=0x208||table[17]!=8){++state->rejected;return 0;}
    uint64_t code=(uint64_t)table[1]<<8;
    if(!ptr(code)||*(const uint64_t*)(wrapper+0x10)!=code){++state->rejected;return 0;}
    const volatile unsigned char* source=(const volatile unsigned char*)code;uint32_t hash=2166136261u;
    for(unsigned i=0;i<0x1e20;++i)hash=(hash^source[i])*16777619u;
    if(hash!=G6_RESOLVE_HASH){++state->rejected;return 0;}
    for(unsigned i=0;i<4;++i){
        uint64_t variant=scratch+i*0x3000,target=variant+0x2f00;
        copy((void*)variant,(const void*)code,0x1e20);
        copy((void*)(variant+0x1aec),g6_resolve_entry,sizeof(g6_resolve_entry));
        copy((void*)(variant+0x2000),g6_resolve_suffix,sizeof(g6_resolve_suffix));
        copy((void*)(variant+0x2000),g6_resolve_raw_suffix,sizeof(g6_resolve_raw_suffix));
        copy((void*)target,targets[i/2],32);
        uint32_t* words=(uint32_t*)(variant+0x2000);unsigned patched=0;
        for(unsigned j=0;j<sizeof(g6_resolve_raw_suffix)/4;++j){
            if(words[j]==0x55667788){words[j]=(uint32_t)target;patched|=1;}
            else if(words[j]==0x11223344){words[j]=(uint32_t)(target>>32);patched|=2;}
            else if(words[j]==0x33445566){words[j]=i%2+1;patched|=4;}
        }
        if(patched!=7){++state->rejected;return 0;}
        uint32_t* immutable=(uint32_t*)(variant+0x2c00);
        copy(immutable,(const void*)table,80);
        immutable[1]=(uint32_t)(variant>>8);
        immutable[9]=(table[9]&~63u)|13u; // 112 Wave32 VGPRs.
        *(volatile uint32_t*)(target+32)=0;
    }
    // CPU-only ownership record, outside the suffix/table/target ranges.
    ((uint64_t*)(scratch+0x2e00))[0]=wrapper+0x20;
    ((uint64_t*)(scratch+0x2e00))[1]=program;
    __asm__ volatile("sfence":::"memory");
    state->table=(uint64_t)table;state->original=code;state->owned=scratch;state->resources=table[9];
    state->ready=1;return 1;
}
int g6t_resolve_select(struct g6t_resolve* s,int slot,unsigned profile,uint64_t snapshot,const uint32_t depth[8],const uint32_t motion[8]){
    if(!s->ready||slot<0||slot>1||(profile!=1&&profile!=2)||s->selected||!snapshot||(snapshot&7)||!depth||!motion)return 0;
    volatile uint32_t* t=(volatile uint32_t*)s->table;
    volatile uint64_t* binding=(volatile uint64_t*)*(const uint64_t*)(s->owned+0x2e00);
    if(*binding!=s->table||t[1]!=(uint32_t)(s->original>>8)||t[9]!=s->resources){++s->rejected;return 0;}
    unsigned variant=(unsigned)slot*2+profile-1;
    uint64_t target=s->owned+variant*0x3000+0x2f00;
    *(volatile uint32_t*)(target+32)=0;
    // Caller has reserved this slot: both descriptor copies remain immutable
    // until the graphics producer and encoder have finished using the slot.
    *(volatile uint64_t*)(target+40)=snapshot;
    copy((void*)(target+48),depth,32);copy((void*)(target+80),motion,32);
    *(volatile uint64_t*)(target+112)=0;*(volatile uint64_t*)(target+120)=0;
    *(volatile uint32_t*)(target+128)=0;*(volatile uint32_t*)(target+132)=0x3f800000u;
    *(volatile uint64_t*)(target+136)=0;
    *(volatile uint64_t*)(target+176)=0;*(volatile uint64_t*)(target+184)=0;
    __asm__ volatile("sfence":::"memory");
    *binding=s->owned+variant*0x3000+0x2c00;s->selected=variant+1;
    __asm__ volatile("sfence":::"memory");return 1;
}
void g6t_resolve_ped(struct g6t_resolve* s,const uint32_t stencil[8],uint64_t output){
    if(!s||!s->selected||!output)return;
    uint64_t target=s->owned+(s->selected-1)*0x3000+0x2f00;
    copy((void*)(target+144),stencil,32);
    *(volatile uint64_t*)(target+136)=output;
    __asm__ volatile("sfence":::"memory");
}
void g6t_resolve_display(struct g6t_resolve* s,unsigned enabled,unsigned stops){
    if(!s||!s->ready||!s->selected||stops>31)return;
    uint64_t target=s->owned+(s->selected-1)*0x3000+0x2f00;
    // The slot is reserved and its constants stay unchanged through GPU use.
    *(volatile uint32_t*)(target+128)=enabled?1u:0u;
    *(volatile uint32_t*)(target+132)=(127u-stops)<<23;
    __asm__ volatile("sfence":::"memory");
}
void g6t_resolve_motion_gate(struct g6t_resolve* s,uint64_t tag,uint64_t generation){
    if(!s||!s->ready||!s->selected)return;
    uint64_t target=s->owned+(s->selected-1)*0x3000+0x2f00;
    *(volatile uint64_t*)(target+112)=tag;*(volatile uint64_t*)(target+120)=generation;
    __asm__ volatile("sfence":::"memory");
}
void g6t_resolve_restore(struct g6t_resolve* s){
    if(!s->ready||!s->selected)return;
    volatile uint64_t* binding=(volatile uint64_t*)*(const uint64_t*)(s->owned+0x2e00);
    uint64_t immutable=s->owned+(s->selected-1)*0x3000+0x2c00;
    if(*binding==immutable)*binding=s->table;
    else ++s->rejected;
    s->selected=0;__asm__ volatile("sfence":::"memory");
}

void g6t_resolve_raw_motion(struct g6t_resolve* s,uint64_t snapshot,const float lens_pixels[2]){
    if(!s||!s->ready||!s->selected||!snapshot||(snapshot&7)||!lens_pixels)return;
    uint64_t target=s->owned+(s->selected-1)*0x3000+0x2f00;
    *(volatile uint64_t*)(target+176)=snapshot;copy((void*)(target+184),lens_pixels,8);
    __asm__ volatile("sfence":::"memory");
}
