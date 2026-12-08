#include "gi_eye_history.h"

struct group_desc {
    uintptr_t owner,views[7];
    unsigned char start,roles,stride,format_a,format_b,mips;
    uint32_t packed;
};
static const struct group_desc groups[G6G_GROUPS]={
 {0xB7F00D0,{0xB7F00E0,0xB7F00F0,0xB7F0100,0xB7F0110,0xB7F0118,0xB7F0120,0xB7F0128},0,8,0,0,0,4,0x00ff2a01},
 {0xB7F0170,{0xB7F0180},16,2,0,0,0,1,0x00ff3601},
 {0xB7F0190,{0xB7F01A0},20,2,56,45,0,0,0},
 {0xB7F01B0,{0xB7F01C0},24,2,12,45,0,0,0},
 {0xB7F0240,{0xB7F0250},28,2,2,255,50,0,0},
 {0xB7F0260,{0xB7F0270},32,2,1,255,62,0,0},
 {0xB7F02E0,{0xB7F02F0},36,2,4,255,42,0,0},
 {0xB7EFF10,{0xB7EFF20,0xB7EFF30},40,3,0,0,0,1,0x00ff2a01},
 {0xB7EFF60,{0xB7EFF70,0xB7EFF80},46,3,0,0,0,1,0x00ff2a01},
 {0xB7EFF90,{0xB7EFFA0},52,2,0,0,0,1,0x00ff3601},
 {0xB7EFFB0,{0xB7EFFC0},56,2,0,0,0,1,0x00ff3101},
 {0xB7EFFD0,{0xB7EFFE0},60,2,0,0,0,1,0x00ff3e01},
 {0xB7F0030,{0xB7F0040},64,2,0,0,0,1,0x00ff3901}
};
static void copy(void *dst,const void *src,size_t bytes) {
    unsigned char *d=dst; const unsigned char *s=src;
    while(bytes--) *d++=*s++;
}
static void zero(void *dst,size_t bytes) {
    unsigned char *d=dst; while(bytes--) *d++=0;
}
static int equal(const void *a,const void *b,size_t n) {
    const unsigned char *x=a,*y=b; while(n--) if(*x++!=*y++) return 0; return 1;
}
static uint32_t u32(const void *p) { uint32_t v; copy(&v,p,4); return v; }
static uintptr_t ptr(const void *p) { uintptr_t v; copy(&v,p,sizeof(v)); return v; }
static void set32(void *p,uint32_t v) { copy(p,&v,4); }
unsigned g6g_group_start(unsigned g) { return g<G6G_GROUPS?groups[g].start:G6G_HANDLES; }
unsigned g6g_group_roles(unsigned g) { return g<G6G_GROUPS?groups[g].roles:0; }
uintptr_t g6g_alias_address(unsigned i) {
    unsigned g; for(g=0;g<G6G_GROUPS;g++) {
        const struct group_desc *d=&groups[g];
        if(i>=d->start && i<d->start+2u*d->roles) {
            unsigned x=i-d->start,slot=x/d->roles,role=x%d->roles;
            if(!role) return d->owner+8u*slot;
            return d->views[role-1]+((g==0 && role>=4)?32u:8u)*slot;
        }
    } return 0;
}
void g6g_ps5_map(struct g6g_map *m) {
    unsigned i; zero(m,sizeof(*m));
    for(i=0;i<G6G_HANDLES;i++) m->alias[i]=(volatile uintptr_t*)g6g_alias_address(i);
    m->index=(volatile int32_t*)0xB7EFE5C;
    m->sequence=(volatile int32_t*)0xB7EFE58;
    m->published=(volatile int32_t*)0xB7EFEE0;
    m->warmup=(volatile int32_t*)0xB7EFEC8;
    m->countdown=(volatile int32_t*)0xAD0E2C0;
    m->continuity=(volatile unsigned char*)0xB7EFEB8;
    m->valid=(volatile unsigned char*)0xB7EFEC1;
    m->reset=(volatile unsigned char*)0xAD0E2BC;
    m->vector=(volatile unsigned char*)0xB7EFED0;
    m->rows=(volatile unsigned char*)0xB7F0510;
}
void g6g_ps5_api(struct g6g_api *a) {
    zero(a,sizeof(*a));
    a->buffer=(g6g_create_buffer_fn)0x29D58D0;
    a->texture=(g6g_create_texture_fn)0x1FC6540;
    a->buffer_view=(g6g_create_buffer_view_fn)0x175DB40;
    a->view=(g6g_create_view_fn)0x1FC9780;
    a->special_view=(g6g_create_view_fn)0x1FCA490;
    a->linear_bytes=(g6g_linear_bytes_fn)0x2653D90;
    a->release_buffer=(g6g_release_fn)0x1095770;
    a->release_texture=(g6g_release_fn)0x3DCED50;
    a->release_d0=(g6g_release_fn)0x8916EF0;
    a->release_view=(g6g_release_fn)0x1FC9F00;
    a->release_special_view=(g6g_release_fn)0x1FCDF60;
    a->view_template[0]=(const unsigned char*)0x9EB0C60;
    a->view_template[1]=(const unsigned char*)0x9EADB60;
    a->view_template[2]=(const unsigned char*)0x9EBCFB0;
    a->view_template[3]=(const unsigned char*)0x9EAC1B0;
    a->view_template[4]=(const unsigned char*)0x9EAA710;
}
void g6g_plan_init(struct g6g_plan *p,uint64_t layout) { zero(p,sizeof(*p)); p->layout=layout; }
static int find_owner(uintptr_t va,unsigned *slot) {
    unsigned g; for(g=0;g<G6G_GROUPS;g++) {
        if(va==groups[g].owner || va==groups[g].owner+8) {
            *slot=(unsigned)((va-groups[g].owner)/8); return (int)g;
        }
    } return -1;
}
static int texture_desc_valid(unsigned g,const unsigned char *p) {
    return (p[0]||p[1]) && (p[2]||p[3]) && p[4]==1 && !p[5] &&
        u32(p+6)==groups[g].packed && p[10]==groups[g].mips &&
        !p[11] && !p[12] && !p[13];
}
int g6g_plan_texture(struct g6g_plan *p,uintptr_t va,const void *desc) {
    unsigned slot; int g=find_owner(va,&slot); struct g6g_recipe *r;
    if(!p||!desc||g<0||groups[g].stride) return G6G_ARGUMENT;
    r=&p->group[g];
    if(!texture_desc_valid((unsigned)g,desc) || (r->seen&&!equal(r->desc,desc,14))) {
        r->seen=0x80; return G6G_PLAN;
    }
    copy(r->desc,desc,14); r->seen|=(unsigned char)(1u<<slot); return G6G_OK;
}
int g6g_plan_buffer(struct g6g_plan *p,uintptr_t va,uint32_t count,uint32_t stride,
                    uint32_t kind,uint32_t flags,uint32_t mode,uint32_t fa,uint32_t fb) {
    unsigned slot; int g=find_owner(va,&slot); struct g6g_recipe *r;
    if(!p||g<0||!groups[g].stride) return G6G_ARGUMENT;
    r=&p->group[g];
    if(!count || stride!=groups[g].stride || kind!=1 || flags!=0x88 || mode ||
       fa!=groups[g].format_a || fb!=groups[g].format_b || (r->seen&&r->count!=count)) {
        r->seen=0x80; return G6G_PLAN;
    }
    r->count=count; r->seen|=(unsigned char)(1u<<slot); return G6G_OK;
}
static int valid_map(const struct g6g_map *m) {
    unsigned i,j;
    if(!m||!m->index||!m->sequence||!m->published||!m->warmup||!m->countdown||
       !m->continuity||!m->valid||!m->reset||!m->vector||!m->rows) return 0;
    for(i=0;i<G6G_HANDLES;i++) {
        if(!m->alias[i]) return 0;
        for(j=0;j<i;j++) if(m->alias[i]==m->alias[j]) return 0;
    }
    return 1;
}
static int valid_api(const struct g6g_api *a) {
    unsigned i;
    if(!a||!a->buffer||!a->texture||!a->buffer_view||!a->view||!a->special_view||
       !a->linear_bytes||!a->release_buffer||!a->release_texture||!a->release_d0||
       !a->release_view||!a->release_special_view||!a->stage_alloc||!a->stage_free||
       !a->max_stage_bytes) return 0;
    for(i=0;i<5;i++) if(!a->view_template[i]) return 0;
    return 1;
}
static void read_cpu(struct g6g_cpu *c,const struct g6g_map *m) {
    unsigned i;
    c->index=*m->index; c->sequence=*m->sequence; c->published=*m->published;
    c->warmup=*m->warmup; c->countdown=*m->countdown;
    c->continuity=*m->continuity; c->valid=*m->valid; c->reset=*m->reset;
    for(i=0;i<16;i++) c->vector[i]=m->vector[i];
    for(i=0;i<48;i++) c->rows[i]=m->rows[i];
}
static void write_cpu(const struct g6g_cpu *c,const struct g6g_map *m) {
    unsigned i;
    *m->index=c->index; *m->sequence=c->sequence; *m->published=c->published;
    *m->warmup=c->warmup; *m->countdown=c->countdown;
    *m->continuity=c->continuity; *m->valid=c->valid; *m->reset=c->reset;
    for(i=0;i<16;i++) m->vector[i]=c->vector[i];
    for(i=0;i<48;i++) m->rows[i]=c->rows[i];
}
static void invalidate(struct g6g_eye *e,unsigned kind) {
    e->cpu.valid=0; e->cpu.reset=1; e->cpu.warmup=4; e->seed_needed=1;
    if(kind==G6G_RESET_LIFECYCLE) e->cpu.countdown=4;
}
static int aliases_match(const struct g6g_state *s) {
    unsigned i; for(i=0;i<G6G_HANDLES;i++)
        if(*s->map.alias[i]!=s->eye[s->active].handle[i]) return 0;
    return 1;
}
static void install(struct g6g_state *s,unsigned eye) {
    unsigned i; for(i=0;i<G6G_HANDLES;i++) *s->map.alias[i]=s->eye[eye].handle[i];
    write_cpu(&s->eye[eye].cpu,&s->map); s->active=eye;
}
static int is_special(unsigned g,unsigned role) {
    return (g==0 && (role==1||role==2)) || ((g==7||g==8)&&role==2);
}
static void release_handles(const struct g6g_api *a,uintptr_t *h) {
    unsigned g,slot,r;
    /* Ordinary D0 views precede its two special views, as in 6701DE0. */
    for(g=0;g<G6G_GROUPS;g++) for(slot=0;slot<2;slot++) {
        unsigned b=groups[g].start+slot*groups[g].roles;
        for(r=1;r<groups[g].roles;r++) if(!is_special(g,r)&&h[b+r]) {
            a->release_view((void*)h[b+r]); h[b+r]=0;
        }
        for(r=1;r<groups[g].roles;r++) if(is_special(g,r)&&h[b+r]) {
            a->release_special_view((void*)h[b+r]); h[b+r]=0;
        }
        if(h[b]) {
            g6g_release_fn release=groups[g].stride?a->release_buffer:
                (g==0?a->release_d0:a->release_texture);
            release((void*)h[b]); h[b]=0;
        }
    }
}
static uintptr_t allocation(uintptr_t owner,unsigned g) {
    uintptr_t resource=groups[g].stride?owner:ptr((const unsigned char*)owner+8);
    return resource?ptr((const unsigned char*)resource+0x18):0;
}
static int unique_handle(const struct g6g_state *s,uintptr_t h) {
    unsigned eye,i;
    for(eye=0;eye<2;eye++) for(i=0;i<G6G_HANDLES;i++) if(s->eye[eye].handle[i]==h) return 0;
    return h!=0;
}
static int unique_allocation(const struct g6g_state *s,uintptr_t owner,unsigned group) {
    unsigned eye,g,slot; uintptr_t a=allocation(owner,group);
    if(!a) return 0;
    for(eye=0;eye<2;eye++) for(g=0;g<G6G_GROUPS;g++) for(slot=0;slot<2;slot++) {
        uintptr_t h=s->eye[eye].handle[groups[g].start+slot*groups[g].roles];
        if(h && allocation(h,g)==a) return 0;
    }
    return 1;
}
static void *make_view(struct g6g_state *s,unsigned g,unsigned role,void *owner) {
    unsigned char desc[28]; unsigned t=0; const struct g6g_api *a=&s->api;
    if(groups[g].stride) {
        uint32_t range[3]={0,0xffffffffu,0};
        return a->buffer_view(owner,range,0);
    }
    zero(desc,sizeof(desc));
    if(g==0) { if(role<=2) t=1; else if(role>=4) t=role-3; }
    copy(desc,a->view_template[t],16); set32(desc+16,4095);
    if(is_special(g,role)) {
        desc[27]=1;
        if(g==0&&role==1) set32(desc+8,4);
    } else if(t==0) {
        unsigned f=((const unsigned char*)owner)[0x13];
        if((f<=0x37 && ((UINT64_C(0x80010000100000)>>f)&1)) || f==0x76) desc[24]=1;
    }
    return (is_special(g,role)?a->special_view:a->view)
        ((void*)ptr((const unsigned char*)owner+8),desc,0);
}
int g6g_create(struct g6g_state *s,const struct g6g_map *m,const struct g6g_api *a,
               const struct g6g_plan *p,unsigned guards) {
    size_t bytes[G6G_GROUPS],max_bytes=0; void *stage=0;
    unsigned g,i,slot,role; int result=G6G_PLAN;
    if(!s||!p||!p->layout||!valid_map(m)||!valid_api(a)) return G6G_ARGUMENT;
    if(s->ready||s->busy) return G6G_BUSY;
    if((guards&(G6G_ALLOCATOR_THREAD|G6G_RESOURCES_IDLE))!=(G6G_ALLOCATOR_THREAD|G6G_RESOURCES_IDLE)) return G6G_CONTEXT;
    for(g=0;g<G6G_GROUPS;g++) {
        const struct group_desc *d=&groups[g]; const struct g6g_recipe *r=&p->group[g];
        unsigned absent=1;
        for(i=0;i<2u*d->roles;i++) if(*m->alias[d->start+i]) absent=0;
        bytes[g]=0;
        if(g==10&&absent&&!r->seen) continue;
        if(r->seen!=3) return G6G_PLAN;
        for(i=0;i<2u*d->roles;i++) if(!*m->alias[d->start+i]) return G6G_ALIAS;
        if(d->stride) {
            if(!r->count || r->count>SIZE_MAX/d->stride) return G6G_PLAN;
            bytes[g]=(size_t)r->count*d->stride;
        } else {
            if(!texture_desc_valid(g,r->desc)) return G6G_PLAN;
            /* Known formats are <=16 bytes/texel; bound native uint32 math. */
            uint32_t w=r->desc[0]|((uint32_t)r->desc[1]<<8);
            uint32_t h=r->desc[2]|((uint32_t)r->desc[3]<<8);
            if((uint64_t)w*h*32>UINT32_MAX) return G6G_PLAN;
            bytes[g]=a->linear_bytes(r->desc,0,1);
        }
        if(!bytes[g]||bytes[g]>a->max_stage_bytes) return G6G_PLAN;
        if(bytes[g]>max_bytes) max_bytes=bytes[g];
    }
    zero(s,sizeof(*s)); copy(&s->map,m,sizeof(*m)); copy(&s->api,a,sizeof(*a)); s->layout=p->layout;
    for(i=0;i<G6G_HANDLES;i++) s->eye[0].handle[i]=*m->alias[i];
    read_cpu(&s->eye[0].cpu,m);
    if((unsigned)s->eye[0].cpu.index>1) goto failed;
    stage=a->stage_alloc(a->user,max_bytes);
    if(!stage) { result=G6G_ALLOCATION; goto failed; }
    for(g=0;g<G6G_GROUPS;g++) if(bytes[g]) {
        const struct group_desc *d=&groups[g]; const struct g6g_recipe *r=&p->group[g];
        struct g6g_initial_data init;
        zero(stage,bytes[g]);
        if(g==3) for(i=0;i<r->count;i++) set32((unsigned char*)stage+12u*(size_t)i+4,0xbf800000u);
        init.source=stage; init.bytes=bytes[g]; init.external=0;
        for(slot=0;slot<2;slot++) {
            unsigned b=d->start+slot*d->roles; void *owner;
            if(d->stride) owner=a->buffer(r->count,d->stride,1,&init,0x88,0,d->format_a,d->format_b,0);
            else {
                unsigned char zero16[16]; uint32_t clear=0x43000000;
                zero(zero16,16);
                owner=a->texture(0,0,0,r->desc,zero16,&init,0x88,d->packed==0x00ff2a01?&clear:0);
            }
            if(!owner) { result=G6G_ALLOCATION; goto failed; }
            /* Do not release a borrowed pointer returned by a broken helper. */
            if(!unique_handle(s,(uintptr_t)owner)) { result=G6G_ALIAS; goto failed; }
            if(!unique_allocation(s,(uintptr_t)owner,g)) {
                (d->stride?a->release_buffer:(g==0?a->release_d0:a->release_texture))(owner);
                result=G6G_ALIAS; goto failed;
            }
            s->eye[1].handle[b]=(uintptr_t)owner;
            for(role=1;role<d->roles;role++) {
                void *view=make_view(s,g,role,owner);
                if(!view) { result=G6G_ALLOCATION; goto failed; }
                if(!unique_handle(s,(uintptr_t)view)) { result=G6G_ALIAS; goto failed; }
                s->eye[1].handle[b+role]=(uintptr_t)view;
            }
        }
    }
    a->stage_free(a->user,stage);
    invalidate(&s->eye[0],G6G_RESET_LIFECYCLE);
    invalidate(&s->eye[1],G6G_RESET_LIFECYCLE);
    s->ready=1; install(s,0); return G6G_OK;
failed:
    release_handles(&s->api,s->eye[1].handle);
    if(stage) a->stage_free(a->user,stage);
    zero(s,sizeof(*s)); return result;
}
int g6g_begin(struct g6g_state *s,unsigned eye,uint64_t token,uint64_t layout,unsigned guards) {
    const unsigned required=G6G_SERIAL_SCOPE|G6G_SAME_EYE_INPUTS|G6G_SEED_HOOK;
    if(!s||eye>1||!token) return G6G_ARGUMENT;
    if(!s->ready) return G6G_NOT_READY;
    if(s->busy) return G6G_BUSY;
    if(layout!=s->layout||token<=s->last_token) return G6G_TOKEN;
    if((guards&required)!=required) return G6G_CONTEXT;
    if(!aliases_match(s)) return G6G_ALIAS;
    read_cpu(&s->eye[s->active].cpu,&s->map);
    if((unsigned)s->eye[s->active].cpu.index>1) return G6G_CONTEXT;
    install(s,eye); s->token=token; s->busy=1; s->seeded=0; return G6G_OK;
}
int g6g_seed_previous(struct g6g_state *s,uint64_t token,void *rows) {
    unsigned i;
    if(!s||!rows) return G6G_ARGUMENT;
    if(!s->ready||!s->busy||token!=s->token) return G6G_TOKEN;
    if(s->eye[s->active].seed_needed) {
        for(i=0;i<48;i++) ((unsigned char*)rows)[i]=s->map.rows[i];
        s->seeded=1;
    } return G6G_OK;
}
int g6g_end(struct g6g_state *s,uint64_t token,unsigned submitted) {
    int result=G6G_OK; struct g6g_eye *e;
    if(!s||!s->ready||!s->busy||token!=s->token) return G6G_TOKEN;
    if(!aliases_match(s)) return G6G_ALIAS;
    e=&s->eye[s->active]; read_cpu(&e->cpu,&s->map);
    if(submitted&&e->seed_needed&&!s->seeded) { result=G6G_SEED; submitted=0; }
    if(submitted) e->seed_needed=0;
    else { invalidate(e,G6G_RESET_FORCED); write_cpu(&e->cpu,&s->map); }
    s->last_token=token; s->token=0; s->busy=0; return result;
}
int g6g_reset(struct g6g_state *s,uint64_t event,unsigned kind) {
    if(!s||!event||(kind!=G6G_RESET_LIFECYCLE&&kind!=G6G_RESET_FORCED)) return G6G_ARGUMENT;
    if(!s->ready) return G6G_NOT_READY;
    if(event<=s->last_reset) return G6G_TOKEN;
    if(!aliases_match(s)) return G6G_ALIAS;
    read_cpu(&s->eye[s->active].cpu,&s->map);
    invalidate(&s->eye[0],kind); invalidate(&s->eye[1],kind);
    write_cpu(&s->eye[s->active].cpu,&s->map);
    s->last_reset=event; s->seeded=0; return G6G_OK;
}
int g6g_suspend(struct g6g_state *s,uint64_t event) {
    int result;
    if(!s) return G6G_ARGUMENT;
    if(s->busy) return G6G_BUSY;
    result=g6g_reset(s,event,G6G_RESET_LIFECYCLE);
    if(result!=G6G_OK) return result;
    install(s,0); return G6G_OK;
}
int g6g_retire(struct g6g_state *s,struct g6g_retired *r) {
    if(!s||!r) return G6G_ARGUMENT;
    if(!s->ready) return G6G_NOT_READY;
    if(s->busy||r->ready) return G6G_BUSY;
    if(!aliases_match(s)) return G6G_ALIAS;
    read_cpu(&s->eye[s->active].cpu,&s->map);
    invalidate(&s->eye[0],G6G_RESET_LIFECYCLE); install(s,0);
    copy(r->handle,s->eye[1].handle,sizeof(r->handle));
    copy(&r->api,&s->api,sizeof(r->api)); r->ready=1;
    zero(s,sizeof(*s)); return G6G_OK;
}
int g6g_collect_retired(struct g6g_retired *r,unsigned guards) {
    const unsigned required=G6G_ALLOCATOR_THREAD|G6G_RESOURCES_IDLE;
    if(!r) return G6G_ARGUMENT;
    if(!r->ready) return G6G_NOT_READY;
    if((guards&required)!=required) return G6G_CONTEXT;
    release_handles(&r->api,r->handle); zero(r,sizeof(*r)); return G6G_OK;
}
int g6g_detach(struct g6g_state *s,unsigned guards) {
    const unsigned required=G6G_ALLOCATOR_THREAD|G6G_RESOURCES_IDLE;
    if(!s) return G6G_ARGUMENT;
    if(!s->ready) return G6G_NOT_READY;
    if(s->busy) return G6G_BUSY;
    if((guards&required)!=required) return G6G_CONTEXT;
    if(!aliases_match(s)) return G6G_ALIAS;
    read_cpu(&s->eye[s->active].cpu,&s->map);
    invalidate(&s->eye[0],G6G_RESET_LIFECYCLE); install(s,0);
    release_handles(&s->api,s->eye[1].handle); zero(s,sizeof(*s)); return G6G_OK;
}
