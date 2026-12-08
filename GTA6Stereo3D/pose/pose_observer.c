#include "pose_observer.h"
#if defined(G6_POSE_OBSERVER_NATIVE)
#pragma clang section text=".g6_pose_observer_code" rodata=".g6_pose_observer_rodata"
#endif
__attribute__((section(".g6_pose_observer"),visibility("hidden"),aligned(8)))
struct g6po_observer g6n_pose_observer={.version=G6PO_VERSION,.bytes=sizeof(struct g6po_observer),.wh_bone=UINT32_MAX};

static void copy(void* dst,const void* src,unsigned n){
    unsigned char* d=dst;const volatile unsigned char* s=src;
    while(n--)*d++=*s++;
}
static void clear(void* dst,unsigned n){unsigned char* d=dst;while(n--)*d++=0;}
static uint16_t read16(uint64_t p){uint16_t v;copy(&v,(const void*)(uintptr_t)p,2);return v;}
static uint32_t read32(uint64_t p){uint32_t v;copy(&v,(const void*)(uintptr_t)p,4);return v;}
static uint64_t read64(uint64_t p){uint64_t v;copy(&v,(const void*)(uintptr_t)p,8);return v;}
/* Arithmetic/null checks only, not a virtual-memory mapping oracle. Native
 * hook ownership and successful rig_pose are required by the API contract. */
static int span(uint64_t p,uint64_t bytes){return p>=4096&&bytes&&p<=UINTPTR_MAX-bytes;}
static unsigned slot(const struct g6po_observer* s,unsigned bone){
    for(unsigned i=0;i<s->count;++i)if(s->joints[i].bone==bone)return i;
    return UINT32_MAX;
}
static void ready(struct g6po_observer* s,unsigned result){
    s->result=result;__atomic_store_n(&s->phase,G6PO_READY,__ATOMIC_RELEASE);
}
unsigned g6po_wanted(void){return __atomic_load_n(&g6n_pose_observer.phase,__ATOMIC_ACQUIRE)==G6PO_ARMED;}

uint64_t g6po_begin(const struct g6po_input* in,const void* local,const void* accum){
    struct g6po_observer* s=&g6n_pose_observer;
    if(__atomic_load_n(&s->phase,__ATOMIC_RELAXED)!=G6PO_ARMED)return 0;
    unsigned expected=G6PO_ARMED;
    if(!__atomic_compare_exchange_n(&s->phase,&expected,G6PO_WRITING,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))return 0;
    if(++s->serial==0)++s->serial;
    s->version=G6PO_VERSION;s->bytes=sizeof(*s);
    clear(&s->result,sizeof(*s)-offsetof(struct g6po_observer,result));
    s->wh_bone=UINT32_MAX;s->wh_hash=0x7d177861u;
    if(!in||!local||!accum){ready(s,G6PO_BAD_INPUT);return 0;}
    copy(&s->identity,&in->identity,sizeof(s->identity));copy(&s->before,&in->stamp,sizeof(s->before));
    const struct g6po_identity* id=&s->identity;
    unsigned n=id->n,segments=id->segment_count,count=in->count;
    if(!n||n>G6PO_MAX_BONES||!segments||segments>G6PO_SEGMENTS||!count||count>G6PO_JOINTS||
       !span(id->schema,480)||!span(id->pose,48+98ull*n)||!span(id->mapping,10ull*n)||!span(id->channels,16)||
       !span((uintptr_t)local,48ull*n)||!span((uintptr_t)accum,48ull*n)){
        ready(s,G6PO_BAD_INPUT);return 0;
    }
    if(read64(id->schema)!=id->pose||read32(id->schema+0x14)!=segments||
       read32(id->schema+0x1d4)!=n||read32(id->schema+0x1d8)!=n){ready(s,G6PO_BAD_LAYOUT);return 0;}
    for(unsigned b=0;b<n;++b)if(read16(id->pose+0x30+96ull*n+2ull*b)!=b){ready(s,G6PO_BAD_LAYOUT);return 0;}
    unsigned first=0,wh_count=0;
    for(unsigned k=0;k<segments;++k){
        struct g6po_segment* seg=&s->segments[k];
        seg->segment=read64(id->schema+0x18+8ull*k);seg->first=first;
        if(!span(seg->segment,0x6e)){ready(s,G6PO_BAD_LAYOUT);return 0;}
        seg->count=read16(seg->segment+0x6c);seg->records=read64(seg->segment+0x28);
        if(seg->count>n-first||(seg->count&&!span(seg->records,80ull*seg->count))){ready(s,G6PO_BAD_LAYOUT);return 0;}
        for(unsigned b=0;b<seg->count;++b)if(read32(seg->records+80ull*b+0x1c)==s->wh_hash){s->wh_bone=first+b;++wh_count;}
        first+=seg->count;
    }
    if(first!=n){ready(s,G6PO_BAD_LAYOUT);return 0;}
    s->count=count;
    for(unsigned i=0;i<count;++i){
        struct g6po_joint* j=&s->joints[i];j->bone=in->controlled[i];j->first_overlap_bone=UINT32_MAX;
        if(j->bone>=n){ready(s,G6PO_BAD_INPUT);return 0;}
        for(unsigned k=0;k<i;++k)if(s->joints[k].bone==j->bone){ready(s,G6PO_BAD_INPUT);return 0;}
        unsigned k=0;while(k<segments&&(j->bone<s->segments[k].first||j->bone>=s->segments[k].first+s->segments[k].count))++k;
        if(k==segments){ready(s,G6PO_BAD_LAYOUT);return 0;}
        j->segment=k;j->local_index=j->bone-s->segments[k].first;
        uint64_t record=s->segments[k].records+80ull*j->local_index;
        j->bone_hash=read32(record+0x1c);copy(j->bind_rotation,(const void*)(uintptr_t)record,16);
        copy(j->mapping_words,(const void*)(uintptr_t)(id->mapping+10ull*j->bone),10);
        j->rotation_index=j->mapping_words[1]&0x7fffu;
        uint64_t rotation=id->channels+4ull*j->rotation_index;
        if(!span(id->channels,4ull*j->rotation_index+16)){ready(s,G6PO_BAD_INPUT);return 0;}
        copy(j->channel_before,(const void*)(uintptr_t)rotation,16);
        copy(j->local_before,(const unsigned char*)local+48ull*j->bone,16);
        unsigned equal=1;
        for(unsigned c=0;c<4;++c){
            uint32_t value=j->channel_before[c];
            if(value==UINT32_MAX){value=j->bind_rotation[c];j->flags|=G6PO_J_SENTINEL;}
            if(value!=j->local_before[c])equal=0;
        }
        if(equal)j->flags|=G6PO_J_NATIVE_MATCH;
    }
    /* Scan only 10B mapping records, never the complete channel buffer. Every
     * original T/R/S vector spans four float slots, including component W. */
    for(unsigned i=0;i<count;++i){
        struct g6po_joint* j=&s->joints[i];unsigned a=j->rotation_index;
        for(unsigned b=0;b<n;++b)for(unsigned field=0;field<3;++field){
            if(b==j->bone&&field==1)continue;
            unsigned index=read16(id->mapping+10ull*b+2ull*field)&0x7fffu;
            if(index>=a+4||a>=index+4)continue;
            unsigned field_bit=1u<<field,other=slot(s,b);
            j->overlap_fields|=field_bit;++j->overlap_count;
            j->flags|=index==a?G6PO_J_OVERLAP_EXACT:G6PO_J_OVERLAP_PARTIAL;
            if(other==UINT32_MAX)j->flags|=G6PO_J_OVERLAP_UNCONTROLLED;
            else j->controlled_overlap_mask|=1u<<other;
            if(j->first_overlap_bone==UINT32_MAX){j->first_overlap_bone=b;j->first_overlap_field=field_bit;}
        }
    }
    if(wh_count==1){s->flags|=G6PO_F_WH_FOUND;copy(s->wh_accum_before,(const unsigned char*)accum+48ull*s->wh_bone,48);}
    else {if(wh_count>1)s->flags|=G6PO_F_WH_DUPLICATE;s->wh_bone=UINT32_MAX;}
    s->stages=G6PO_BEFORE;
    return s->serial;
}

void g6po_finish(uint64_t token,const struct g6po_stamp* after,const void* local,const void* accum,
                 const unsigned char* changed,unsigned outcome){
    struct g6po_observer* s=&g6n_pose_observer;
    if(!token||__atomic_load_n(&s->phase,__ATOMIC_ACQUIRE)!=G6PO_WRITING||s->serial!=token)return;
    if(after)copy(&s->after,after,sizeof(s->after));
    outcome&=G6PO_SOLVED|G6PO_COMMITTED;
    if((outcome&G6PO_COMMITTED)&&!(outcome&G6PO_SOLVED)){ready(s,G6PO_BAD_INPUT);return;}
    if(local&&accum&&changed){
        for(unsigned i=0;i<s->count;++i){
            struct g6po_joint* j=&s->joints[i];
            copy(j->local_after,(const unsigned char*)local+48ull*j->bone,16);j->changed=changed[j->bone];
            copy(j->channel_after,(const void*)(uintptr_t)(s->identity.channels+4ull*j->rotation_index),16);
            unsigned equal=1;for(unsigned c=0;c<4;++c)if(j->channel_before[c]!=j->channel_after[c])equal=0;
            if(equal)j->flags|=G6PO_J_CHANNEL_UNCHANGED;
        }
        if(s->flags&G6PO_F_WH_FOUND)copy(s->wh_accum_after,(const unsigned char*)accum+48ull*s->wh_bone,48);
        s->stages|=G6PO_AFTER;
    }
    s->stages|=outcome;
    ready(s,(outcome&G6PO_SOLVED)&&(s->stages&G6PO_AFTER)?G6PO_OK:G6PO_ABORTED);
}
