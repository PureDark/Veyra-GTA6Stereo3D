#include "motion_record.h"
#include "motion_dispatch.h"
static int fence_ok(const struct g6mr_fence* f){return f->address&&!(f->address&7)&&f->ticket;}
int g6mr_record(const struct g6mr_arguments* a,const struct g6mu_native* upload,g6sync_reserve_fn reserve){
    if(!a||!a->context||!a->root||!upload||!reserve||!a->shader||(a->shader&255)||
       a->shader>UINT64_MAX-G6MF_RESTORE||a->operation>G6MR_RESTORE||a->wait_count>G6MR_MAX_WAIT||
       !fence_ok(&a->complete)||!fence_ok(&a->scratch)||a->scratch.address==a->complete.address)return 0;
    for(unsigned i=0;i<a->wait_count;++i)if(!fence_ok(&a->waits[i])||
       (a->waits[i].address==a->complete.address&&a->waits[i].ticket>=a->complete.ticket))return 0;
    struct g6mu_scope scope={0};
    if(!g6mu_begin(&scope,a->context,a->handle,a->root,sizeof(*a->root),upload))return 0;
    uint32_t words[G6MR_MAX_WAIT*G6SYNC_WAIT_WORDS+2*G6MD_WORDS+2*G6SYNC_BARRIER_WORDS];
    unsigned n=0;
    for(unsigned i=0;i<a->wait_count;++i)n+=g6sync_wait_commands(words+n,G6SYNC_WAIT_WORDS,a->waits[i].address,a->waits[i].ticket);
    if(a->operation==G6MR_COMPOSE){
        n+=g6md_commands(words+n,G6MD_WORDS,a->shader+G6MF_CAPTURE,scope.gpu,240,135);
        n+=g6sync_barrier_commands(words+n,G6SYNC_BARRIER_WORDS,a->scratch.address,a->scratch.ticket);
    }
    n+=g6md_commands(words+n,G6MD_WORDS,a->shader+(a->operation==G6MR_COMPOSE?G6MF_COMPOSE:G6MF_RESTORE),scope.gpu,240,135);
    n+=g6sync_barrier_commands(words+n,G6SYNC_BARRIER_WORDS,a->complete.address,a->complete.ticket);
    uint32_t* out=reserve((unsigned char*)a->context+G6SYNC_DRAW_BUFFER,n);
    if(out){for(unsigned i=0;i<n;++i)out[i]=words[i];g6md_invalidate(a->context);}
    g6mu_end(&scope);return out!=0;
}
