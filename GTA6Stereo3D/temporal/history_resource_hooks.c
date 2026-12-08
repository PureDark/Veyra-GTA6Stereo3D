#include "history_resource_hooks.h"

static struct g6r_hooks *active;
struct g6r_retired {
    struct g6r_retired *next;
    unsigned kind;
    struct g6sr_resources sr;
    struct g6sr_ops sr_ops;
    struct g6g_retired gi;
};
static void copy(void *d,const void *s,size_t n) { uint8_t *a=d; const uint8_t *b=s; while(n--) *a++=*b++; }
static void zero(void *d,size_t n) { uint8_t *a=d; while(n--) *a++=0; }
static int all_zero(const void *p,size_t n) { const uint8_t *a=p; while(n--) if(*a++) return 0; return 1; }
static uintptr_t tls(struct g6r_hooks *h) {
    uintptr_t p;
    if(h->tls) return h->tls(h->user);
    __asm__ volatile("movq %%fs:0,%0":"=r"(p)); return p;
}
void g6r_configure(struct g6r_hooks *h) { __atomic_store_n(&active,h,__ATOMIC_RELEASE); }
static struct g6r_recipe *recipe_for_owner(struct g6r_hooks *h,uintptr_t owner) {
    for(unsigned i=h->count;i>0;--i) if(h->captures[i-1].complete&&h->captures[i-1].owner==owner) return &h->captures[i-1];
    return 0;
}
int g6r_build_gi_plan(struct g6r_hooks *h) {
    if(!h||!h->gi_map||!h->layout) return G6G_ARGUMENT;
    if(h->overflow) return G6R_CAPTURE_OVERFLOW;
    g6g_plan_init(&h->plan,h->layout);
    for(unsigned group=0;group<G6G_GROUPS;++group) for(unsigned slot=0;slot<2;++slot) {
        unsigned i=g6g_group_start(group)+slot*g6g_group_roles(group);
        uintptr_t va=g6g_alias_address(i),owner=*h->gi_map->alias[i];
        if(!owner) { if(group!=10) return G6R_MISSING_RECIPE; continue; }
        struct g6r_recipe *r=recipe_for_owner(h,owner);
        if(!r) return G6R_MISSING_RECIPE;
        int result;
        if(r->kind==G6R_TEXTURE) {
            /* Match every constructor value assumed by g6g_create, not just
             * width/height. oldOwner may be non-null on native resize. */
            if((uint32_t)r->args[0]||r->args[1]||r->args[5]||(uint32_t)r->args[6]!=0x88||!all_zero(r->clear,16)||
               (r->desc[7]==0x2a?(!r->args[7]||r->extra!=0x43000000):r->args[7]!=0)) return G6R_BAD_RECIPE;
            result=g6g_plan_texture(&h->plan,va,r->desc);
        } else if(r->kind==G6R_BUFFER) {
            if(r->args[3]) return G6R_BAD_RECIPE;
            result=g6g_plan_buffer(&h->plan,va,(uint32_t)r->args[0],(uint32_t)r->args[1],(uint32_t)r->args[2],
                (uint32_t)r->args[4],(uint32_t)r->args[5],(uint32_t)r->args[6],(uint32_t)r->args[7]);
        } else return G6R_BAD_RECIPE;
        if(result!=G6G_OK) return result;
    }
    for(unsigned g=0;g<G6G_GROUPS;++g) if(h->plan.group[g].seen!=3 && !(g==10&&!h->plan.group[g].seen)) return G6R_MISSING_RECIPE;
    return G6G_OK;
}
static void capture(struct g6r_hooks *h,unsigned kind,const struct g6r_registers *r,int after) {
    if(h->suppress||(h->kind!=G6R_SR_ALLOC&&h->kind!=G6R_GI_ALLOC)) return;
    if(after) {
        for(unsigned i=h->count;i>0;--i) {
            struct g6r_recipe *x=&h->captures[i-1];
            if(!x->complete&&x->kind==kind&&x->call_rsp==r->original_rsp) { x->owner=r->rax; x->complete=1; return; }
        }
        return;
    }
    if(h->count==G6R_CAPTURE_COUNT) { h->overflow=1; return; }
    struct g6r_recipe *x=&h->captures[h->count++]; zero(x,sizeof(*x));
    const uint64_t *stack=(const void*)(uintptr_t)r->original_rsp;
    x->call_rsp=r->original_rsp; x->caller=stack[0]; x->kind=kind;
    x->args[0]=r->rdi; x->args[1]=r->rsi; x->args[2]=r->rdx; x->args[3]=r->rcx; x->args[4]=r->r8; x->args[5]=r->r9;
    x->args[6]=stack[1]; x->args[7]=stack[2];
    if(kind==G6R_BUFFER) x->args[8]=stack[3];
    else {
        /* These pointers are immediate native constructor inputs; copy now,
         * before the caller reuses its stack descriptor after return. */
        if(r->rcx) copy(x->desc,(const void*)(uintptr_t)r->rcx,14);
        if(r->r8) copy(x->clear,(const void*)(uintptr_t)r->r8,16);
        if(stack[2]) copy(&x->extra,(const void*)(uintptr_t)stack[2],4);
    }
}
static int lifecycle_safe(struct g6r_hooks *h) {
    unsigned required=G6G_ALLOCATOR_THREAD|G6G_RESOURCES_IDLE;
    return (h->guards&required)==required;
}
int g6r_collect(struct g6r_hooks *h,unsigned guards) {
    unsigned required=G6G_ALLOCATOR_THREAD|G6G_RESOURCES_IDLE;
    if(!h||(guards&required)!=required) return G6R_UNSAFE_LIFECYCLE;
    while(h->retired) {
        struct g6r_retired *r=h->retired;
        if(r->kind==G6R_SR_ALLOC) g6sr_collect_retired(&r->sr_ops,&r->sr);
        else if(g6g_collect_retired(&r->gi,guards)!=G6G_OK) return G6R_UNSAFE_LIFECYCLE;
        h->retired=r->next; --h->retired_count;
        h->node_free(h->user,r);
    }
    return 0;
}
static int retire(struct g6r_hooks *h,unsigned kind) {
    struct g6r_retired emergency, *r=0;
    if(h->node_alloc&&h->node_free) r=h->node_alloc(h->user,sizeof(*r));
    /* If CPU allocation itself fails, unpublish and deliberately retain the
     * GPU allocations until process exit, rather than freeing in-flight work.
     * This exceptional leak is counted, never advertised as a clean detach. */
    if(!r) r=&emergency;
    zero(r,sizeof(*r)); r->kind=kind;
    int result;
    if(kind==G6R_SR_ALLOC) {
        result=g6sr_suspend(h->sr,h->sr->epoch+1);
        if(result==G6SR_OK) {
            copy(&r->sr_ops,&h->sr->ops,sizeof(r->sr_ops));
            result=g6sr_retire_inactive(h->sr,&r->sr);
        }
    } else result=g6g_retire(h->gi,&r->gi)==G6G_OK?0:G6R_UNSAFE_LIFECYCLE;
    if(result) { if(r!=&emergency) h->node_free(h->user,r); return result; }
    if(r==&emergency) ++h->untracked_retired;
    else { r->next=h->retired; h->retired=r; ++h->retired_count; }
    return 0;
}
static void enter(struct g6r_hooks *h,unsigned kind,const struct g6r_registers *r,uintptr_t thread) {
    uint32_t unlocked=0;
    if(!__atomic_compare_exchange_n(&h->lock,&unlocked,1,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) {
        __atomic_add_fetch(&h->dropped,1,__ATOMIC_RELAXED); return;
    }
    h->kind=kind; h->scope_rsp=r->original_rsp; h->scope_rbp=r->rbp; h->suppress=1;
    h->count=h->overflow=h->unsafe=0;
    __atomic_store_n(&h->scope_tls,thread,__ATOMIC_RELEASE);
    h->guards=h->lifecycle_guards?h->lifecycle_guards(h->user,kind):0;
    /* Host may quarantine a lifecycle whose CPU exclusion is unproven.
     * Do not touch even pointer-identical banks: native resize may reuse an
     * owner address while replacing its allocation. Leave still closes this
     * capture scope, but unsafe suppresses all bank creation there. */
    if(h->unsafe) { h->suppress=0; return; }
    if(lifecycle_safe(h)) (void)g6r_collect(h,h->guards);
    if((kind==G6R_GI_ALLOC||kind==G6R_GI_RELEASE)&&h->gi&&h->gi->ready) {
        if(lifecycle_safe(h)) {
            h->gi_result=g6g_detach(h->gi,h->guards);
            if(h->gi_result!=G6G_OK) h->unsafe=1;
        } else { h->gi_result=retire(h,G6R_GI_ALLOC); if(h->gi_result) h->unsafe=1; }
    }
    if((kind==G6R_SR_ALLOC||kind==G6R_SR_RELEASE)&&h->sr&&h->sr->attached) {
        if(lifecycle_safe(h)) {
            h->sr_result=g6sr_suspend(h->sr,h->sr->epoch+1);
            if(h->sr_result==G6SR_OK) h->sr_result=g6sr_release_inactive(h->sr);
        } else h->sr_result=retire(h,G6R_SR_ALLOC);
        if(h->sr_result!=G6SR_OK) h->unsafe=1;
    }
    h->suppress=0;
}
static void leave(struct g6r_hooks *h,unsigned kind) {
    h->suppress=1;
    if(kind==G6R_GI_ALLOC||kind==G6R_SR_ALLOC) {
        ++h->layout;
        if(kind==G6R_GI_ALLOC) h->gi_result=g6r_build_gi_plan(h);
        if(h->enable_create&&!h->unsafe&&h->node_alloc&&h->node_free) {
            /* New owned resources have NEVER been published or referenced by
             * GPU work. Creation is inside the real native allocator thread.
             * These create-only guards do not assert old-resource GPU idle. */
            unsigned create_guards=G6G_ALLOCATOR_THREAD|G6G_RESOURCES_IDLE;
            if(kind==G6R_SR_ALLOC&&h->sr&&h->count&&!h->overflow) {
                int defined=h->sr_original_defined?h->sr_original_defined(h->user):0;
                h->sr_result=g6sr_prepare(h->sr,defined);
                if(h->sr_result==G6SR_OK&&h->on_ready) h->on_ready(h->user,kind,h->sr,h->gi);
            } else if(kind==G6R_GI_ALLOC&&h->gi&&h->gi_api&&h->gi_result==G6G_OK) {
                h->gi_result=g6g_create(h->gi,h->gi_map,h->gi_api,&h->plan,create_guards);
                if(h->gi_result==G6G_OK&&h->on_ready) h->on_ready(h->user,kind,h->sr,h->gi);
            }
        }
    }
    ++h->completed; __atomic_store_n(&h->scope_tls,0,__ATOMIC_RELEASE); h->scope_rsp=0; h->scope_rbp=0; h->kind=0;
    __atomic_store_n(&h->lock,0,__ATOMIC_RELEASE);
}
void g6r_event(unsigned event,const struct g6r_registers *r) {
    struct g6r_hooks *h=__atomic_load_n(&active,__ATOMIC_ACQUIRE);
    if(!h||!r) return;
    uintptr_t thread=tls(h); unsigned kind=event&0xff; int after=(event&G6R_AFTER)!=0;
    if(kind==G6R_TEXTURE||kind==G6R_BUFFER) {
        if(__atomic_load_n(&h->scope_tls,__ATOMIC_ACQUIRE)==thread&&thread) capture(h,kind,r,after);
        return;
    }
    if(kind!=G6R_SR_ALLOC&&kind!=G6R_GI_ALLOC&&kind!=G6R_SR_RELEASE&&kind!=G6R_GI_RELEASE) return;
    if(!after) enter(h,kind,r,thread);
    else if(__atomic_load_n(&h->scope_tls,__ATOMIC_ACQUIRE)==thread&&thread&&h->scope_rsp==r->original_rsp&&h->kind==kind) leave(h,kind);
}
