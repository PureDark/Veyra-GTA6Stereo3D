#include "history_context.h"
static int equal(const void* a,const void* b,unsigned n){const unsigned char* x=a;const unsigned char* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static uint64_t hash(const void* p,unsigned n){const unsigned char* b=p;uint64_t h=14695981039346656037ull;while(n--){h^=*b++;h*=1099511628211ull;}return h;}
static int finite(float f){union {float f;uint32_t u;}v={f};return (v.u&0x7f800000u)!=0x7f800000u;}
static int close(float a,float b){float d=a-b;return finite(a)&&finite(b)&&d<0.00001f&&d>-.00001f;}
int g6hs_identify(const struct g6x_record* r,const struct g6x_viewport* v,struct g6hs_identity* out){
    if(!r||!v||!out||!r->primary||!r->owner||r->candidates!=1||r->status&~96u)return 0;
    unsigned stable=v->address==r->primary+0x20?G6X_SOURCE_STABLE:v->address==r->primary+0x770?G6X_RENDER_STABLE:0;
    if(!stable||!(r->status&stable))return 0;
    uint64_t view=hash(v->matrices,64),inverse=hash(v->matrices+32,64);int found=0;
    struct g6hs_identity result={0};
    for(unsigned i=0;i<4;++i){const struct g6x_fact* f=&r->facts[i];
        if(!f->generation||!f->stamp||f->eye>1||r->stamp<f->stamp||r->stamp-f->stamp>250000)continue;
        if(f->view_hash!=view||f->inverse_hash!=inverse||!close(v->matrices[16],f->focal_centre[0])||!close(v->matrices[21],f->focal_centre[1]))continue;
        if(!equal(v->matrices+24,f->focal_centre+2,8)||!equal(v->lens_jitter+4,f->jitter,8)||!equal(v->tail,f->jitter+2,8))continue;
        if(f->motion_mode>1)return 0;
        struct g6hs_identity id={f->generation,r->owner,r->primary,f->eye,f->history,f->settings,f->motion_mode};
        if(found&&(result.generation!=id.generation||result.eye!=id.eye||result.history!=id.history||result.settings!=id.settings||result.motion_mode!=id.motion_mode))return 0;
        result=id;found=1;
    }
    if(found)*out=result;return found;
}
void g6hs_finish(struct g6hs_context* h){
    if(!h||!h->active)return;
    const unsigned good=h->prepared&&h->advanced&&h->seen_taa&&!h->failed;
    if(h->sr&&h->sr->in_frame)h->sr_result=g6sr_finish(h->sr,h->identity.generation,good&&h->seen_sr);
    if(h->gi&&h->gi->busy)h->gi_result=g6g_end(h->gi,h->identity.generation,good&&h->seen_gi);
    if(good)h->previous[h->identity.eye]=h->camera;
    else h->previous[h->identity.eye].generation=0;
    h->last_generation=h->identity.generation;h->active=0;++h->finished;
}
static void suspend(struct g6hs_context* h){
    ++h->epoch;++h->reset_event;
    if(h->sr&&h->sr->attached)h->sr_result=g6sr_suspend(h->sr,h->epoch);
    if(h->gi&&h->gi->ready)h->gi_result=g6g_suspend(h->gi,h->reset_event);
    h->previous[0].generation=h->previous[1].generation=0;
    h->identity.generation=0;
}
void g6hs_graph(struct g6hs_context* h,const struct g6x_record* r,int enabled){
    if(!h||!r||r->kind!=G6X_GRAPH)return;
    g6hs_finish(h);++h->graphs;
    if(h->paired&&(!h->sr||!h->sr->attached||!h->sr->original_defined||!h->gi||!h->gi->ready||!h->gi_inputs||!h->seed_hook))enabled=0;
    struct g6hs_identity id;
    if(!enabled||!g6hs_identify(r,&r->source,&id)||id.generation<=h->last_generation){
        if(h->identity.generation)suspend(h);++h->rejected;return;
    }
    if(h->identity.owner!=id.owner||h->identity.history!=id.history||h->identity.settings!=id.settings||h->identity.motion_mode!=id.motion_mode||(h->last_generation&&id.generation!=h->last_generation+1)){
        ++h->epoch;++h->reset_event;
        if(h->sr&&h->sr->attached)g6sr_reset(h->sr,h->epoch);
        if(h->gi&&h->gi->ready)g6g_reset(h->gi,h->reset_event,G6G_RESET_LIFECYCLE);
        h->previous[0].generation=h->previous[1].generation=0;
    }
    h->identity=id;h->prepared_graph=r->graph;
    h->prepared=h->advanced=h->seen_sr=h->seen_gi=h->seen_taa=h->failed=0;
    h->sr_result=h->sr?g6sr_select(h->sr,id.eye,id.generation,h->epoch):G6SR_NOT_READY;
    unsigned guards=G6G_SERIAL_SCOPE|(h->gi_inputs?G6G_SAME_EYE_INPUTS:0)|(h->seed_hook?G6G_SEED_HOOK:0);
    h->gi_result=h->gi?g6g_begin(h->gi,id.eye,id.generation,h->gi->layout,guards):G6G_NOT_READY;
    h->active=(h->sr_result==G6SR_OK||h->gi_result==G6G_OK);
    if(h->paired&&(h->sr_result!=G6SR_OK||h->gi_result!=G6G_OK)){
        /* SR consumes current GI data too. Undo a partial selection at this
           same joined boundary, before any worker can record either bank. */
        h->failed=1;g6hs_finish(h);suspend(h);
    }
    if(h->active)++h->accepted;else ++h->rejected;
}
static int fail_scope(struct g6hs_context* h){
    h->failed=1;h->prepared=0;++h->reset_event;
    if(h->sr&&h->sr->in_frame)g6sr_reset(h->sr,h->epoch);
    if(h->gi&&h->gi->busy)g6g_reset(h->gi,h->reset_event,G6G_RESET_FORCED);
    h->previous[0].generation=h->previous[1].generation=0;return 0;
}
int g6hs_prepared(struct g6hs_context* h,const struct g6x_record* r,const void* viewport){
    if(!h||!h->active||!r||r->kind!=G6X_PREPARE_OUT||r->graph!=h->prepared_graph||r->primary!=h->identity.primary)return 0;
    struct g6hs_identity id;
    if(h->failed||!g6hs_identify(r,&r->render,&id)||id.owner!=h->identity.owner||id.generation!=h->identity.generation||id.eye!=h->identity.eye||id.history!=h->identity.history||id.settings!=h->identity.settings||id.motion_mode!=h->identity.motion_mode)return fail_scope(h);
    if((uint64_t)viewport!=id.primary+0x770)return fail_scope(h);
    if(!g6hc_capture(&h->camera,viewport,id.generation,id.owner,id.eye,id.history,id.settings))return fail_scope(h);
    h->prepared=1;return 1;
}
int g6hs_advance(struct g6hs_context* h,int reset){
    if(!h||!h->active||h->advanced)return 0;
    reset|=h->failed;
    if(reset){++h->reset_event;if(h->gi&&h->gi->busy)g6g_reset(h->gi,h->reset_event,G6G_RESET_FORCED);h->previous[0].generation=h->previous[1].generation=0;}
    if(h->sr&&h->sr->in_frame)h->sr_result=g6sr_after_advance(h->sr,reset);
    h->advanced=1;return 1;
}
int g6hs_sr(struct g6hs_context* h,const void* viewport){
    if(!h||!h->active||!h->prepared||(uint64_t)viewport!=h->identity.primary+0x770||!h->sr||!h->sr->in_frame)return 0;
    h->sr_result=g6sr_before_constants(h->sr,viewport);return h->sr_result==G6SR_OK;
}
int g6hs_gi_seed(struct g6hs_context* h,void* rows){
    if(!h||!h->active||!h->prepared||!h->gi||!h->gi->busy)return 0;
    h->gi_result=g6g_seed_previous(h->gi,h->identity.generation,rows);return h->gi_result==G6G_OK;
}
void g6hs_submitted(struct g6hs_context* h,int sr,int gi,int taa){
    if(!h||!h->active||!h->prepared)return;
    if(sr)h->seen_sr=1;if(gi)h->seen_gi=1;if(taa)h->seen_taa=1;
}
int g6hs_camera_cb(struct g6hs_context* h,unsigned char out[480],const unsigned char current[480]){
    if(!h||!h->active||!h->prepared)return 0;
    return g6hc_build(out,current,&h->camera,&h->previous[h->identity.eye]);
}
