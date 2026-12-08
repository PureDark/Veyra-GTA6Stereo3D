#include "motion_upload.h"

int g6mu_begin(struct g6mu_scope* s,void* context,uint16_t handle,
               const void* source,uint16_t bytes,const struct g6mu_native* native){
    if(!s||s->binding.active||!native||!native->upload)return 0;
    s->gpu=0;s->bytes=0;
    if(!g6cb_begin_bytes(&s->binding,context,handle,source,bytes,&native->binding))return 0;
    unsigned char* c=context;unsigned index=handle>>2;
    /* Match the raw-to-uploaded transition at 16096f2..160972d. The source
       stays valid across this synchronous copy, not across later GPU work. */
    *(uint16_t*)(c+G6CB_LENGTHS+index*2)=0;
    void* uploaded=native->upload(c+G6CB_ARENA,index,source,bytes);
    unsigned char* expected=c+G6CB_DESCRIPTORS+index*G6CB_DESCRIPTOR_BYTES;
    if(uploaded!=expected){g6cb_end(&s->binding);return 0;}
    *(void**)(c+G6CB_POINTERS+index*8)=uploaded;
    uint64_t gpu=*(uint64_t*)(expected+0x18);
    if(!gpu||(gpu&15)||*(uint32_t*)(expected+8)!=(unsigned)bytes/16||
       (*(uint16_t*)(expected+0xc)&0xfff)!=0x10||
       *(uint64_t*)(c+G6CB_POOLS+index*8)!=gpu){
        g6cb_end(&s->binding);return 0;
    }
    for(unsigned i=0;i<G6CB_DESCRIPTOR_BYTES;++i)s->descriptor[i]=expected[i];
    s->gpu=gpu;s->bytes=bytes;
    return 1;
}
int g6mu_end(struct g6mu_scope* s){
    if(!s||!g6cb_end(&s->binding))return 0;
    s->gpu=0;s->bytes=0;
    return 1;
}
