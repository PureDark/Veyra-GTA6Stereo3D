#include "gi_probe_scope.h"
#include "gi_probe_scope_data.h"
_Static_assert(sizeof(struct g6pq_scope)==224,"GI28 assembly stack scope layout");
static void copy(void* d,const void* p,unsigned n){uint8_t* a=d;const uint8_t* b=p;while(n--)*a++=*b++;}
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
int g6pq_prepare(struct g6pq_state* s,uint64_t scratch,uint64_t original){
    if(!s)return 0;
    if(s->ready)return s->normal.original==original&&s->cold.original==original;
    if(!g6pc_prepare(&s->normal,scratch,original)||
       !g6pc_prepare(&s->cold,scratch+G6PC_SCRATCH_BYTES,original))return 0;
    copy((void*)(scratch+0x5500),g6pq_normal_suffix,sizeof(g6pq_normal_suffix));
    copy((void*)(scratch+G6PC_SCRATCH_BYTES+0x5500),g6pq_cold_suffix,sizeof(g6pq_cold_suffix));
    __asm__ volatile("sfence":::"memory");s->ready=1;return 1;
}
uint64_t g6pq_program(const struct g6pq_state* s,uint64_t original,int force_cold){
    return s&&s->ready?g6pc_program(force_cold?&s->cold:&s->normal,original):0;
}
unsigned g6pq_normal_code_bytes(void){return 0x5500+sizeof(g6pq_normal_suffix);}
int g6pq_begin(struct g6pq_scope* s,void* context,const struct g6pq_arguments* a){
    if(!s||s->active||!context||!a||!a->cold_program)return 0;
    uint8_t* c=context;uint64_t original=*(const uint64_t*)(c+0x10);
    if(!original||original==a->cold_program||original==a->normal_program)return 0;
    uint64_t owned=a->cold_program;
    int tags=(!a->tag&&!a->expected_generation)||(ptr(a->tag)&&a->expected_generation);
    s->cold=1;
    if(a->normal_program&&a->source_cb&&tags){
        uint8_t payload[560];copy(payload,a->source_cb,544);
        *(uint64_t*)(payload+544)=a->tag;*(uint64_t*)(payload+552)=a->expected_generation;
        if(g6mu_begin(&s->upload,context,a->handle,payload,sizeof(payload),&a->native)){
            owned=a->normal_program;s->cold=0;
        }
    }
    s->context=context;s->original=original;s->owned=owned;
    *(uint64_t*)(c+0x10)=owned;*(uint64_t*)(c+0x20)|=0x20000;s->active=1;return 1;
}
int g6pq_end(struct g6pq_scope* s){
    if(!s||!s->active)return 0;
    uint8_t* c=s->context;
    if(s->upload.binding.active)g6mu_end(&s->upload);
    *(uint64_t*)(c+0x10)=s->original;*(uint64_t*)(c+0x20)|=0x20000;s->active=0;return 1;
}
