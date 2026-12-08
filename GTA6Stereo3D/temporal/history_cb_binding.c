#include "history_cb_binding.h"

static void copy(void* out,const void* in,unsigned count){
    unsigned char* d=out;const unsigned char* s=in;
    for(unsigned i=0;i<count;++i)d[i]=s[i];
}
static void dirty(unsigned char* context,uint16_t handle){
    *(uint64_t*)(context+G6CB_DIRTY)|=0x1000ull<<(handle&3);
}
int g6cb_begin(struct g6cb_scope* s,void* context,uint16_t handle,
               const void* private_cb,const struct g6cb_native* native){
    return g6cb_begin_bytes(s,context,handle,private_cb,G6CB_BYTES,native);
}
int g6cb_begin_bytes(struct g6cb_scope* s,void* context,uint16_t handle,
               const void* private_cb,uint16_t bytes,const struct g6cb_native* native){
    unsigned index=handle>>2;
    if(!s||s->active||!context||!private_cb||!native||!native->retain||
       !native->replace||!handle||index>=G6CB_SLOT_COUNT||bytes<G6CB_BYTES||bytes>4096||(bytes&15))return 0;
    unsigned char* c=context;
    void* pointer=*(void**)(c+G6CB_POINTERS+index*8);
    uint16_t length=*(uint16_t*)(c+G6CB_LENGTHS+index*2);
    if(!pointer||(length&&length!=G6CB_BYTES&&length!=bytes))return 0;
    s->context=context;s->pointer=pointer;s->handle=handle;s->length=length;
    s->pool=*(void**)(c+G6CB_POOLS+index*8);s->native=*native;
    s->descriptor=!length&&pointer==c+G6CB_DESCRIPTORS+index*G6CB_DESCRIPTOR_BYTES;
    if(s->descriptor)copy(s->saved,pointer,G6CB_DESCRIPTOR_BYTES);
    /* Hold the previous upload alive even if dispatch consumes a new upload
       and the original slot was its last owner. replace transfers ownership. */
    if(s->pool)s->native.retain(c+G6CB_ARENA,s->pool);
    s->native.replace(c,index,0);
    *(const void**)(c+G6CB_POINTERS+index*8)=private_cb;
    *(uint16_t*)(c+G6CB_LENGTHS+index*2)=bytes;
    dirty(c,handle);s->active=1;
    return 1;
}
int g6cb_end(struct g6cb_scope* s){
    if(!s||!s->active)return 0;
    unsigned char* c=s->context;unsigned index=s->handle>>2;
    s->native.replace(c,index,s->pool);
    /* 8927130 returns this slot's inline 64-byte descriptor and overwrites it
       on every upload. Restoring only its pointer would retain private data. */
    if(s->descriptor)copy(s->pointer,s->saved,G6CB_DESCRIPTOR_BYTES);
    *(void**)(c+G6CB_POINTERS+index*8)=s->pointer;
    *(uint16_t*)(c+G6CB_LENGTHS+index*2)=s->length;
    dirty(c,s->handle);s->active=0;
    return 1;
}
