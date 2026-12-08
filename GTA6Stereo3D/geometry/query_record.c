#include "query_record.h"
#include "query_dispatch.h"
#include "query_shader_data.h"
#include "motion_dispatch.h"
#include "query_memory.h"
_Static_assert(sizeof(g6bq_shader_bytes)<=G6BQ_BANK_BASE,"shader capacity");
_Static_assert(G6BQ_RAYS_OFFSET+G6BQ_MAX_RAYS*sizeof(struct g6bq_ray)<=G6BQ_HITS_OFFSET,"rays capacity");
_Static_assert(G6BQ_HITS_OFFSET+G6BQ_MAX_RAYS*sizeof(struct g6bq_hit)<=G6BQ_STACKS_OFFSET,"hits capacity");
_Static_assert(G6BQ_STACKS_OFFSET+G6BQ_MAX_RAYS*G6BQ_STACK_WORDS*4<=G6BQ_BANK_STRIDE,"stack capacity");
static void publish(void){__asm__ volatile("sfence":::"memory");}
int g6bq_initialize(struct g6bq_pool* p,uint64_t gpu,uint64_t bytes){
    if(!p||p->initialized||!gpu||(gpu&255)||bytes<G6BQ_POOL_BYTES||gpu>UINT64_MAX-G6BQ_POOL_BYTES)return 0;
    memset(p,0,sizeof(*p));p->gpu=gpu;
    memcpy((void*)(uintptr_t)gpu,g6bq_shader_bytes,sizeof(g6bq_shader_bytes));
    memset((void*)(uintptr_t)(gpu+G6BQ_TIMING_OFFSET),0,0x200);
    for(unsigned i=0;i<2;++i){
        uint64_t t=gpu+G6BQ_TIMING_OFFSET+i*QT_STRIDE;
        if(qt_init(&p->bank[i].timing,&p->bank[i].timing_slot,1,t,
                   (void*)(uintptr_t)t,QT_STRIDE,1)!=QT_OK)return 0;
    }
    publish();p->initialized=1;return 1;
}
int g6bq_record(struct g6bq_pool* p,void* ctx,g6sync_reserve_fn reserve,uint64_t scene,
               const uint32_t filter[4],const struct g6bq_ray* rays,uint32_t count,uint64_t frame,unsigned enabled){
    if(!p||!p->initialized||!ctx||!reserve||!scene||(scene&255)||!filter||!rays||
       !count||count>G6BQ_MAX_RAYS||!frame||enabled>1||p->ticket>=0xfffffffeu)return -1;
    /* Observed native slot 89: linear 116-byte records, 32-bit typed view.
       Refuse unknown SRD controls instead of interpreting swizzled addressing. */
    if(filter[3]!=0x5204||(filter[1]&0xffff0000u)!=(0x74u<<16)||!filter[2])return -1;
    uint64_t f=filter[0]|((uint64_t)(filter[1]&0xffff)<<32);
    if(!f||(f&3))return -1;
    unsigned i;for(i=0;i<2;++i)if(p->bank[i].phase==G6BQ_FREE)break;
    if(i==2)return -2;
    struct g6bq_bank* b=&p->bank[i];
    if(qt_reserve(&b->timing,frame,enabled,&b->handle)!=QT_OK)return -1;
    uint64_t base=p->gpu+G6BQ_BANK_BASE+i*G6BQ_BANK_STRIDE;
    struct g6bq_root root={scene,base+G6BQ_RAYS_OFFSET,base+G6BQ_HITS_OFFSET,
        base+G6BQ_STACKS_OFFSET,f,(uint64_t)filter[2]*0x74,count,8192,frame};
    memcpy((void*)(uintptr_t)base,&root,sizeof(root));
    memcpy((void*)(uintptr_t)root.rays,rays,count*sizeof(*rays));
    /* Clear diagnostic outputs so a completion-only OFF sample cannot reuse hits. */
    memset((void*)(uintptr_t)root.hits,0,count*sizeof(struct g6bq_hit));
    uint32_t words[G6SYNC_BARRIER_WORDS+QT_BEGIN_WORDS+G6BQ_DISPATCH_WORDS+QT_END_WORDS];
    unsigned n=g6sync_barrier_commands(words,sizeof(words)/4,p->gpu+G6BQ_FENCE_OFFSET+i*64,++p->ticket);
    if(!n||qt_begin(&b->timing,b->handle,words+n,QT_BEGIN_WORDS)!=QT_OK)goto cancel;
    n+=QT_BEGIN_WORDS;
    if(enabled){unsigned k=g6bq_commands(words+n,G6BQ_DISPATCH_WORDS,p->gpu,base,count);if(!k)goto cancel;n+=k;}
    if(qt_end(&b->timing,b->handle,words+n,QT_END_WORDS)!=QT_OK)goto cancel;
    n+=QT_END_WORDS;publish();
    /* One reservation: no path can publish only a begin packet and then fail. */
    uint32_t* dst=reserve((unsigned char*)ctx+G6SYNC_DRAW_BUFFER,n);
    if(!dst)goto cancel;
    memcpy(dst,words,n*4);g6md_invalidate(ctx);
    b->frame=frame;b->count=count;b->phase=G6BQ_SUBMITTED;
    if(qt_submitted(&b->timing,b->handle)!=QT_OK){b->phase=G6BQ_BROKEN;return -1;}
    return (int)i;
cancel:
    qt_cancel(&b->timing,b->handle);return -1;
}
int g6bq_poll(struct g6bq_pool* p,unsigned i){
    if(!p||!p->initialized||i>=2)return -1;
    struct g6bq_bank* b=&p->bank[i];
    if(b->phase==G6BQ_READY)return 1;
    if(b->phase!=G6BQ_SUBMITTED)return -1;
    int rc=qt_collect(&b->timing,b->handle,&b->sample);
    if(rc==QT_OK){b->phase=G6BQ_READY;return 1;}
    if(rc==QT_INVALID){b->phase=G6BQ_BROKEN;return -1;}
    return 0;
}
int g6bq_release(struct g6bq_pool* p,unsigned i,uint64_t frame){
    if(!p||i>=2||p->bank[i].phase!=G6BQ_READY||p->bank[i].frame!=frame)return 0;
    p->bank[i].phase=G6BQ_FREE;return 1;
}
