#include "history_lux_snapshot.h"
#include "motion_dispatch.h"

static int overlaps(uint64_t a,unsigned an,uint64_t b,unsigned bn){
    return a<b+bn&&b<a+an;
}

int g6ls_record(const struct g6ls_arguments* a,const struct g6mu_native* upload,
                g6sync_reserve_fn reserve){
    if(!a||!a->context||!upload||!reserve||!a->shader||(a->shader&255)||
       !a->source||(a->source&15)||!a->destination||(a->destination&63)||
       a->source>UINT64_MAX-16||a->destination>UINT64_MAX-64||
       !a->generation||!a->fence||(a->fence&7)||a->fence>UINT64_MAX-8||
       !a->ticket||a->ticket==0xffffffffu)return 0;
    if(overlaps(a->source,16,a->destination,24)||
       overlaps(a->source,16,a->fence,8)||overlaps(a->destination,24,a->fence,8))return 0;
    struct g6ls_root root={.source=a->source,.destination=a->destination,.generation=a->generation};
    struct g6mu_scope scope={0};
    if(!g6mu_begin(&scope,a->context,a->handle,&root,sizeof(root),upload))return 0;
    uint32_t words[2*G6SYNC_BARRIER_WORDS+G6MD_WORDS];unsigned n=0;
    /* Finish this eye's readers before overwriting its slot, and acquire
       native Lux UAV writes before reading current. One DCB transaction. */
    n+=g6sync_barrier_commands(words+n,G6SYNC_BARRIER_WORDS,a->fence,a->ticket);
    n+=g6md_commands(words+n,G6MD_WORDS,a->shader,scope.gpu,1,1);
    n+=g6sync_barrier_commands(words+n,G6SYNC_BARRIER_WORDS,a->fence,a->ticket+1);
    uint32_t* out=reserve((unsigned char*)a->context+G6SYNC_DRAW_BUFFER,n);
    if(out){for(unsigned i=0;i<n;++i)out[i]=words[i];g6md_invalidate(a->context);}
    g6mu_end(&scope);return out!=0;
}
