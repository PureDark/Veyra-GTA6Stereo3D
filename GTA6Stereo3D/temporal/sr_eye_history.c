#include "sr_eye_history.h"

static void copy(void *d, const void *s, size_t n) {
    uint8_t *a=d; const uint8_t *b=s;
    while(n--) *a++=*b++;
}
static void zero(void *d, size_t n) { uint8_t *a=d; while(n--) *a++=0; }
static int equal(const void *a, const void *b, size_t n) {
    const uint8_t *p=a,*q=b; while(n--) if(*p++!=*q++) return 0; return 1;
}
static void *underlying(void *p) { void *r=0; if(p) copy(&r,(uint8_t*)p+8,8); return r; }
static uint16_t u16(const void *p) { uint16_t v; copy(&v,p,2); return v; }
static uint64_t u64(const void *p) { uint64_t v; copy(&v,p,8); return v; }
static void put32(void *p,uint32_t v) { copy(p,&v,4); }
static void put64(void *p,uint64_t v) { copy(p,&v,8); }

void g6sr_native_ops(struct g6sr_ops *o) {
    zero(o,sizeof(*o));
#define FN(field, address) o->field=(__typeof__(o->field))(uintptr_t)(address)
    FN(texture,0x1fc6540); FN(resource,0x1fc7e10); FN(special,0x1fc71c0);
    FN(view,0x1fc9780); FN(second,0x1fca490);
    FN(release_texture,0x3dced50); FN(release_special,0x8916ef0);
    FN(release_view,0x1fc9f00); FN(release_second,0x1fcdf60); FN(release_resource,0x1087990);
    FN(linear_bytes,0x2653d90); FN(guard_acquire,0x9366530);
    FN(guard_release,0x9366540); FN(viewport_construct,0x1d6b950);
#undef FN
}
void g6sr_native_bindings(struct g6sr_bindings *b) {
    static const uintptr_t addresses[9]={0xb7f4460,0xb7f4490,0xb7f4540,0xb7f4570,0xb7f45a0,0xb7f45e0,0xb7f45f0,0xb7f4600,0xb7f4610};
    for(unsigned i=0;i<9;++i) b->resources[i]=(void**)addresses[i];
    b->index=(void*)0xb7f3e60; b->count=(void*)0xb7f3e70; b->weight=(void*)0xb7f3e74;
    b->enabled=(void*)0xb7f3e90; b->valid=(void*)0xb7f3e91; b->parameters=(void*)0xb7f3ea0;
    b->cb_count=(void*)0xb7f3eb0; b->cb_weight=(void*)0xb7f3eb4;
    b->previous=(void*)0xb7f4770; b->previous_guard=(void*)0xb7f4ea0;
}
static void resources_io(const struct g6sr_bindings *b,struct g6sr_resources *r,int save) {
    void **p[9]={r->aux,r->aux_view,r->special,r->view,r->second,r->extra,r->extra_view,r->signal,r->signal_view};
    for(unsigned i=0;i<9;++i) {
        size_t n=(i<5?6:2)*sizeof(void*);
        if(save) copy(p[i],b->resources[i],n); else copy(b->resources[i],p[i],n);
    }
}
static void cpu_io(const struct g6sr_bindings *b,struct g6sr_cpu *c,int save) {
#define FIELD(field,n) do { if(save) copy(&c->field,b->field,n); else copy(b->field,&c->field,n); } while(0)
    FIELD(index,16); FIELD(count,4); FIELD(weight,4); FIELD(enabled,1); FIELD(valid,1);
    FIELD(parameters,16); FIELD(cb_count,4); FIELD(cb_weight,4); FIELD(previous,G6SR_VIEWPORT_BYTES);
#undef FIELD
}
static void invalidate(struct g6sr_bank *b) {
    b->ready=0; b->seed_previous=1; b->cpu.valid=0;
    b->cpu.count=b->cpu.weight=b->cpu.cb_count=b->cpu.cb_weight=0;
}
static void *owner(const struct g6sr_resources *r,unsigned i) {
    if(i<4) return r->aux[i+2];
    if(i<10) return r->special[i-4];
    if(i<12) return r->extra[i-10];
    return r->signal[i-12];
}
static uint8_t format(unsigned i) { return i<10?0x2a:i<12?0x39:0x57; }
static int resource_valid(void *t,uint8_t f) {
    uint8_t *r=underlying(t);
    return r&&u16(r+0x38)&&u16(r+0x3a)&&u16(r+0x3c)==1&&r[0x3e]==1&&r[0x3f]==f&&r[0x42]==1&&u64(r+0x18);
}
static int resources_valid(const struct g6sr_resources *r) {
    if(r->aux[0]||r->aux[1]||r->aux_view[0]||r->aux_view[1]) return 0;
    for(unsigned i=0;i<14;++i) {
        void *t=owner(r,i), *u=underlying(t), *v;
        if(!resource_valid(t,format(i))) return 0;
        if(i<4) v=r->aux_view[i+2]; else if(i<10) v=r->view[i-4];
        else if(i<12) v=r->extra_view[i-10]; else v=r->signal_view[i-12];
        if(underlying(v)!=u) return 0;
        if(i>=4&&i<10&&underlying(r->second[i-4])!=u) return 0;
        for(unsigned j=0;j<i;++j) {
            void *prior=owner(r,j),*p=underlying(prior);
            if(t==prior||u==p||u64((uint8_t*)u+0x18)==u64((uint8_t*)p+0x18)) return 0;
        }
    }
    return 1;
}
static int visible_unchanged(struct g6sr_context *c) {
    struct g6sr_resources r; resources_io(&c->game,&r,1);
    return equal(&r,&c->bank[c->selected].resources,sizeof(r));
}
static void release_slot(const struct g6sr_ops *o,void **t,void **v,void **s,int special) {
    if(*v) o->release_view(*v); *v=0;
    if(s&&*s) o->release_second(*s); if(s) *s=0;
    if(*t) { if(special) o->release_special(*t); else o->release_texture(*t); } *t=0;
}
static void release_resources(const struct g6sr_ops *o,struct g6sr_resources *r) {
    for(unsigned i=2;i<6;++i) release_slot(o,&r->aux[i],&r->aux_view[i],0,0);
    for(unsigned i=0;i<2;++i) release_slot(o,&r->signal[i],&r->signal_view[i],0,0);
    for(unsigned i=0;i<6;++i) release_slot(o,&r->special[i],&r->view[i],&r->second[i],1);
    for(unsigned i=0;i<2;++i) release_slot(o,&r->extra[i],&r->extra_view[i],0,0);
}
struct staging { void *data; size_t bytes; };
static int make_slot(const struct g6sr_ops *o,struct staging *st,void *source,uint8_t f,void **t,void **v,void **s) {
    uint8_t desc[14]={0},vd[28]={0},wd[13]={0};
    static const uint32_t clear_bits[4]={0},extra_bits=0x43000000; /* 128.0f */
    uint8_t *r=underlying(source); uint32_t n;
    copy(desc,r+0x38,4); desc[4]=1; desc[6]=1; desc[7]=f; desc[8]=0xff; desc[10]=1;
    uint64_t expected=(uint64_t)u16(desc)*u16(desc+2)*(f==0x39?2:4);
    if(!expected||expected>UINT32_MAX) return G6SR_BAD_RESOURCES;
    n=o->linear_bytes(desc,0,1);
    if(n!=expected) return G6SR_BAD_RESOURCES; /* reviewed native format table only */
    if(n>st->bytes) {
        if(st->data) o->deallocate(o->user,st->data);
        st->data=o->allocate(o->user,n); st->bytes=0;
        if(!st->data) return G6SR_ALLOCATION_FAILED;
        zero(st->data,n); st->bytes=n;
    }
    struct g6sr_initial_data init={st->data,n,0};
    if(s) {
        r=o->resource(0,desc,1,2,&init,0xa8,0,(const float*)clear_bits,(const float*)&extra_bits,0);
        if(!r) return G6SR_ALLOCATION_FAILED;
        put32(wd+8,0xfff); *t=o->special(r,wd,0);
        o->release_resource(r); /* new allocation, wrapper retained its reference */
    } else *t=o->texture(0,0,0,desc,(const float*)clear_bits,&init,0x88,0);
    if(!*t) return G6SR_ALLOCATION_FAILED;
    r=underlying(*t);
    if(!resource_valid(*t,f)) return G6SR_BAD_RESOURCES;
    put64(vd,2); put64(vd+8,15); put32(vd+16,0xfff);
    *v=o->view(r,vd,0); if(!*v) return G6SR_ALLOCATION_FAILED;
    if(s) { vd[27]=1; *s=o->second(r,vd,0); if(!*s) return G6SR_ALLOCATION_FAILED; }
    return G6SR_OK;
}
static int clone_resources(const struct g6sr_ops *o,const struct g6sr_resources *src,struct g6sr_resources *dst) {
    struct staging st={0}; int result=G6SR_OK;
    zero(dst,sizeof(*dst));
#define MAKE(t,v,s,f) do { result=make_slot(o,&st,src->t,f,&dst->t,&dst->v,s); if(result) goto done; } while(0)
    for(unsigned i=0;i<6;++i) {
        MAKE(special[i],view[i],&dst->second[i],0x2a);
        if(i>=2) MAKE(aux[i],aux_view[i],0,0x2a);
    }
    for(unsigned i=0;i<2;++i) { MAKE(signal[i],signal_view[i],0,0x57); MAKE(extra[i],extra_view[i],0,0x39); }
#undef MAKE
    if(!resources_valid(dst)) { result=G6SR_BAD_RESOURCES; goto done; }
    for(unsigned i=0;i<14;++i) for(unsigned j=0;j<14;++j) {
        void *a=underlying(owner(src,i)),*b=underlying(owner(dst,j));
        if(a==b||u64((uint8_t*)a+0x18)==u64((uint8_t*)b+0x18)) { result=G6SR_BAD_RESOURCES; goto done; }
    }
done:
    if(st.data) o->deallocate(o->user,st.data);
    if(result) release_resources(o,dst);
    return result;
}
int g6sr_initialize(struct g6sr_context *c,const struct g6sr_ops *o,const struct g6sr_bindings *b) {
    if(!c||!o||!b||!o->texture||!o->resource||!o->special||!o->view||!o->second||
       !o->release_texture||!o->release_special||!o->release_view||!o->release_second||!o->release_resource||
       !o->linear_bytes||!o->guard_acquire||!o->guard_release||!o->viewport_construct||!o->allocate||!o->deallocate||
       !b->index||!b->count||!b->weight||!b->enabled||!b->valid||!b->parameters||!b->cb_count||!b->cb_weight||!b->previous||!b->previous_guard) return G6SR_BAD_ARGUMENT;
    for(unsigned i=0;i<9;++i) if(!b->resources[i]) return G6SR_BAD_ARGUMENT;
    zero(c,sizeof(*c)); copy(&c->ops,o,sizeof(*o)); copy(&c->game,b,sizeof(*b));
    return G6SR_OK;
}
int g6sr_prepare(struct g6sr_context *c,int original_defined) {
    if(!c||!c->ops.texture) return G6SR_BAD_ARGUMENT;
    if(c->in_frame) return G6SR_BUSY;
    struct g6sr_resources source;
    resources_io(&c->game,&source,1);
    if(!resources_valid(&source)) {
        c->failed=1; *c->game.valid=0;
        return G6SR_BAD_RESOURCES;
    }
    if(c->attached) release_resources(&c->ops,&c->bank[1-c->selected].resources);
    c->attached=0; c->selected=0; c->original_defined=0;
    zero(c->bank,sizeof(c->bank));
    copy(&c->bank[0].resources,&source,sizeof(source));
    cpu_io(&c->game,&c->bank[0].cpu,1);
    copy(&c->bank[1].cpu,&c->bank[0].cpu,sizeof(c->bank[0].cpu));
    int result=clone_resources(&c->ops,&source,&c->bank[1].resources);
    invalidate(&c->bank[0]); invalidate(&c->bank[1]);
    if(result) { c->failed=1; *c->game.valid=0; return result; }
    c->attached=1; c->failed=0; c->generation=0;
    c->original_defined=original_defined!=0;
    return G6SR_OK;
}
int g6sr_mark_original_defined(struct g6sr_context *c) {
    if(!c||!c->attached||c->selected||c->in_frame) return G6SR_NOT_READY;
    if(!visible_unchanged(c)) return G6SR_RESOURCES_CHANGED;
    cpu_io(&c->game,&c->bank[0].cpu,1); invalidate(&c->bank[0]);
    c->original_defined=1; return G6SR_OK;
}
void g6sr_reset(struct g6sr_context *c,uint64_t epoch) {
    if(!c) return;
    c->epoch=epoch;
    invalidate(&c->bank[0]); invalidate(&c->bank[1]);
    if(c->attached) {
        *c->game.valid=0;
        *c->game.count=*c->game.weight=*c->game.cb_count=*c->game.cb_weight=0;
    }
}
int g6sr_select(struct g6sr_context *c,uint32_t eye,uint64_t generation,uint64_t epoch) {
    if(!c||eye>1||!generation) return G6SR_BAD_ARGUMENT;
    if(!c->attached||c->failed||!c->original_defined) return G6SR_NOT_READY;
    if(c->in_frame) return G6SR_BUSY;
    if(!visible_unchanged(c)) { c->failed=1; return G6SR_RESOURCES_CHANGED; }
    if(epoch==c->epoch&&generation<=c->generation) return G6SR_IDENTITY_MISMATCH;
    if(epoch!=c->epoch) g6sr_reset(c,epoch);
    c->selected=eye;
    resources_io(&c->game,&c->bank[eye].resources,0);
    cpu_io(&c->game,&c->bank[eye].cpu,0);
    c->generation=generation; c->in_frame=1; c->advanced=0;
    return G6SR_OK;
}
int g6sr_after_advance(struct g6sr_context *c,int native_reset) {
    if(!c||!c->in_frame||c->advanced) return G6SR_NOT_READY;
    if(native_reset) g6sr_reset(c,c->epoch);
    if(!c->bank[c->selected].ready) *c->game.valid=0;
    c->advanced=1; return G6SR_OK;
}
int g6sr_before_constants(struct g6sr_context *c,const void *current) {
    if(!c||!c->in_frame||!c->advanced||!current) return G6SR_NOT_READY;
    struct g6sr_bank *b=&c->bank[c->selected];
    if(b->seed_previous) {
        if(!(*(volatile uint8_t*)c->game.previous_guard&1)) {
            if(c->ops.guard_acquire(c->game.previous_guard)) {
                c->ops.viewport_construct(c->game.previous);
                c->ops.guard_release(c->game.previous_guard);
            }
            if(!(*(volatile uint8_t*)c->game.previous_guard&1)) return G6SR_NOT_READY;
        }
        copy(c->game.previous,current,G6SR_VIEWPORT_BYTES);
        b->seed_previous=0;
    }
    return G6SR_OK;
}
int g6sr_finish(struct g6sr_context *c,uint64_t generation,int produced) {
    if(!c||!c->in_frame) return G6SR_NOT_READY;
    if(generation!=c->generation) return G6SR_IDENTITY_MISMATCH;
    if(!visible_unchanged(c)) { c->failed=1; c->in_frame=0; return G6SR_RESOURCES_CHANGED; }
    struct g6sr_bank *b=&c->bank[c->selected];
    cpu_io(&c->game,&b->cpu,1); b->generation=generation;
    if(c->advanced&&produced&&!b->seed_previous&&*c->game.enabled) b->ready=1;
    else invalidate(b);
    c->in_frame=0; c->advanced=0;
    return G6SR_OK;
}
int g6sr_release_inactive(struct g6sr_context *c) {
    if(!c) return G6SR_BAD_ARGUMENT;
    if(c->in_frame) return G6SR_BUSY;
    if(c->attached) {
        release_resources(&c->ops,&c->bank[1-c->selected].resources);
        c->attached=0;
    }
    return G6SR_OK;
}
int g6sr_suspend(struct g6sr_context *c,uint64_t epoch) {
    if(!c||!c->attached) return G6SR_NOT_READY;
    if(c->in_frame) return G6SR_BUSY;
    if(!visible_unchanged(c)) return G6SR_RESOURCES_CHANGED;
    cpu_io(&c->game,&c->bank[c->selected].cpu,1);
    g6sr_reset(c,epoch);
    c->selected=0;
    resources_io(&c->game,&c->bank[0].resources,0);
    cpu_io(&c->game,&c->bank[0].cpu,0);
    return G6SR_OK;
}
int g6sr_retire_inactive(struct g6sr_context *c,struct g6sr_resources *retired) {
    if(!c||!retired||!c->attached) return G6SR_NOT_READY;
    if(c->in_frame) return G6SR_BUSY;
    if(!visible_unchanged(c)) return G6SR_RESOURCES_CHANGED;
    copy(retired,&c->bank[1-c->selected].resources,sizeof(*retired));
    zero(&c->bank[1-c->selected].resources,sizeof(*retired));
    c->attached=0;
    return G6SR_OK;
}
void g6sr_collect_retired(const struct g6sr_ops *ops,struct g6sr_resources *retired) {
    if(ops&&retired) release_resources(ops,retired);
}
