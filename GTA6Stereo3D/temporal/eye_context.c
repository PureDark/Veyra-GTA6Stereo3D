#include "eye_context.h"
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static void zero(void* p,unsigned n){unsigned char* a=p;while(n--)*a++=0;}
static uint32_t word(const void* p){uint32_t v;copy(&v,p,4);return v;}
static int finite(float f){uint32_t v;copy(&v,&f,4);return (v&0x7f800000u)!=0x7f800000u;}
static int near(float a,float b){float d=a-b;return finite(a)&&finite(b)&&d>=-0.00001f&&d<=0.00001f;}
static int enter(struct g6e_context* s){return !__atomic_exchange_n(&s->lock,1,__ATOMIC_ACQUIRE);}
static void leave(struct g6e_context* s){__atomic_store_n(&s->lock,0,__ATOMIC_RELEASE);}
int g6e_period_update(struct g6e_period* s,void* context,int enabled){
    if(!s||!context||__atomic_exchange_n(&s->lock,1,__ATOMIC_ACQUIRE))return 0;
    int ok=0;unsigned char* c=context;
    if(s->active&&s->context!=(uint64_t)(uintptr_t)context)goto done;
    if(!s->active&&!enabled)goto done;
    uint32_t mode=word(c+0x1b0),period=word(c+0x1c0);
    int arithmetic=mode==2||mode==3;
    if(s->active){
        if(!enabled||!arithmetic){
            uint32_t expected=G6E_PHASES,restore=s->original;
            /* Mode 1 indexes an eight-entry stack table. A native mode change
               must not inherit either a 32-period divisor or a cached index
               outside that table while the two CPU slots drain. */
            if(mode==1&&restore>8)restore=8;
            __atomic_compare_exchange_n((uint32_t*)(c+0x1c0),&expected,restore,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED);
            if(mode==1)for(unsigned i=0;i<2;++i){
                uint32_t index=word(c+0x1b4+i*4);
                if(index>=8)__atomic_compare_exchange_n((uint32_t*)(c+0x1b4+i*4),&index,index%8,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED);
            }
            s->active=0;s->context=0;
        }else if(period==G6E_PHASES)ok=1;
        else {s->active=0;s->context=0;} // A native change wins ownership.
    }else if(enabled&&arithmetic&&period&&period<=4096){
        s->original=period;s->context=(uint64_t)(uintptr_t)context;s->active=1;
        __atomic_store_n((uint32_t*)(c+0x1c0),G6E_PHASES,__ATOMIC_RELAXED);ok=1;
    }
done:
    __atomic_store_n(&s->lock,0,__ATOMIC_RELEASE);return ok;
}
static void reset(struct g6e_context* s){
    s->enabled=0;s->borrowed=0;s->context=0;
    zero(s->eyes,sizeof(s->eyes));zero(s->pending,sizeof(s->pending));++s->resets;
}
unsigned g6e_predict_eye(uint64_t previous_frame,unsigned previous_eye,uint64_t frame){
    if(previous_eye>1)return 2;
    return previous_frame==frame?previous_eye:(previous_frame?1-previous_eye:0);
}
int g6e_begin(struct g6e_context* s,void* context,unsigned slot,uint64_t frame,unsigned eye,uint32_t history,uint32_t settings,uint64_t now){
    if(!s||!context||slot>1||eye>1||!frame||!now)return 0;
    if(!enter(s)){
        /* The caller still executes native generation. Its output can replace
           a pending generation, so never allow that pending sample to commit. */
        __atomic_store_n(&s->disable_requested,1,__ATOMIC_RELEASE);return 0;
    }
    if(__atomic_exchange_n(&s->disable_requested,0,__ATOMIC_ACQ_REL))reset(s);
    unsigned char* c=context;
    uint32_t mode=word(c+0x1b0),period=word(c+0x1c0);
    if(mode<1||mode>3||!period||period>4096||(mode==1&&period!=8))goto reject;
    if(!s->enabled||s->context!=(uint64_t)(uintptr_t)context||s->history!=history||s->settings!=settings||s->mode!=mode||s->period!=period){
        reset(s);s->context=(uint64_t)(uintptr_t)context;s->history=history;s->settings=settings;s->mode=mode;s->period=period;s->enabled=1;
    }
    for(unsigned i=0;i<2;++i){
        struct g6e_pending* p=&s->pending[i];
        if(p->phase&&(now<p->stamp||now-p->stamp>250000)){zero(p,sizeof(*p));++s->expired;}
    }
    if(frame<=s->eyes[eye].completed)goto reject;
    struct g6e_pending* p=&s->pending[slot];
    if(p->phase&&(p->frame!=frame||p->eye!=eye))goto reject;
    struct g6e_pending* other=&s->pending[1-slot];
    if(other->phase&&(other->frame==frame||other->eye==eye))goto reject;
    s->repeat=p->phase;
    if(!p->phase){p->frame=frame;p->stamp=now;p->eye=eye;p->sequence=s->eyes[eye].next;}
    s->slot=slot;s->saved_index=word(c+0x1b4+slot*4);
    // Modes 2/3 are arithmetic sequences. Mode 1 alone has a fixed 8-entry
    // lookup table and must remain native-sized if selected by the game.
    s->written_index=(uint32_t)(p->sequence%(mode==1?8:G6E_PHASES));s->borrowed=1;
    copy(c+0x1b4+slot*4,&s->written_index,4);
    return 1;
reject:
    /* A rejected call still generates native jitter. Discard any sample whose
       slot or frame it can replace, retaining the other in-flight eye. */
    for(unsigned i=0;i<2;++i)if(i==slot||s->pending[i].frame==frame)zero(&s->pending[i],sizeof(s->pending[i]));
    ++s->rejected;leave(s);return 0;
}
void g6e_end(struct g6e_context* s,void* context){
    if(!s||!s->borrowed)return;
    /* begin retained the lock; no pending slot may change until this release. */
    unsigned char* c=(unsigned char*)(uintptr_t)s->context;
    struct g6e_pending* p=&s->pending[s->slot];
    int owned=word(c+0x1b4+s->slot*4)==s->written_index;
    if(owned)copy(c+0x1b4+s->slot*4,&s->saved_index,4);
    if(!owned||s->context!=(uint64_t)(uintptr_t)context){zero(p,sizeof(*p));++s->rejected;}
    else {
        copy(p->sample,c+0x190+s->slot*16,8);
        copy(p->raster,c+0xc+s->slot*8,8);
        if(finite(p->sample[0])&&finite(p->sample[1])&&finite(p->raster[0])&&finite(p->raster[1])){
            p->phase=s->repeat==G6E_CONFIRMED?G6E_CONFIRMED:G6E_GENERATED;++s->generated;
        }else {zero(p,sizeof(*p));++s->rejected;}
    }
    s->borrowed=0;
    if(__atomic_exchange_n(&s->disable_requested,0,__ATOMIC_ACQ_REL))reset(s);
    leave(s);
}
static int find(struct g6e_context* s,uint64_t frame,unsigned eye,uint32_t history,uint32_t settings){
    if(!s->enabled||eye>1||s->history!=history||s->settings!=settings)return -1;
    for(unsigned i=0;i<2;++i)if(s->pending[i].phase&&s->pending[i].frame==frame&&s->pending[i].eye==eye)return (int)i;
    return -1;
}
int g6e_confirm(struct g6e_context* s,uint64_t frame,unsigned eye,uint32_t history,uint32_t settings){
    if(!s||!enter(s))return 0;
    int slot=find(s,frame,eye,history,settings),ok=0;
    if(!__atomic_load_n(&s->disable_requested,__ATOMIC_ACQUIRE)&&slot>=0){s->pending[slot].phase=G6E_CONFIRMED;ok=1;}
    else ++s->rejected;
    leave(s);return ok;
}
static int complete_locked(struct g6e_context* s,uint64_t frame,unsigned eye,uint32_t history,uint32_t settings,const float raster[2]){
    int slot=find(s,frame,eye,history,settings),ok=0;
    if(!__atomic_load_n(&s->disable_requested,__ATOMIC_ACQUIRE)&&slot>=0){
        struct g6e_pending* p=&s->pending[slot];struct g6e_eye* e=&s->eyes[eye];
        if(p->phase==G6E_CONFIRMED&&p->sequence==e->next&&frame>e->completed&&e->next!=UINT64_MAX&&
           raster&&near(raster[0],p->raster[0])&&near(raster[1],p->raster[1])){
            ++e->next;e->completed=frame;copy(e->sample,p->sample,8);copy(e->raster,p->raster,8);
            zero(p,sizeof(*p));++s->committed;ok=1;
        }
    }
    if(!ok)++s->rejected;
    return ok;
}
int g6e_complete(struct g6e_context* s,uint64_t frame,unsigned eye,uint32_t history,uint32_t settings,const float raster[2]){
    if(!s||!enter(s))return 0;
    int ok=complete_locked(s,frame,eye,history,settings,raster);leave(s);return ok;
}
unsigned g6e_drain(struct g6e_context* s,struct g6e_completions* queue){
    if(!s||!queue||!enter(s))return 0;
    unsigned committed=0;
    for(unsigned i=0;i<G6E_COMPLETION_SLOTS;++i){
        struct g6e_completion* p=&queue->slots[i];uint32_t ready=2;
        if(!__atomic_compare_exchange_n(&p->state,&ready,3,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))continue;
        committed+=(unsigned)complete_locked(s,p->frame,p->eye,p->history,p->settings,p->raster);
        __atomic_store_n(&p->state,0,__ATOMIC_RELEASE);
    }
    leave(s);return committed;
}
int g6e_submit(struct g6e_context* s,struct g6e_completions* queue,uint64_t frame,unsigned eye,uint32_t history,uint32_t settings,const float raster[2]){
    if(!s||!queue||!frame||eye>1||!raster||!finite(raster[0])||!finite(raster[1]))return 0;
    for(unsigned i=0;i<G6E_COMPLETION_SLOTS;++i){
        struct g6e_completion* p=&queue->slots[i];uint32_t empty=0;
        if(!__atomic_compare_exchange_n(&p->state,&empty,1,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))continue;
        p->frame=frame;p->eye=eye;p->history=history;p->settings=settings;copy(p->raster,raster,8);
        __atomic_add_fetch(&queue->submitted,1,__ATOMIC_RELAXED);
        __atomic_store_n(&p->state,2,__ATOMIC_RELEASE);
        g6e_drain(s,queue);return 1;
    }
    __atomic_add_fetch(&queue->dropped,1,__ATOMIC_RELAXED);return 0;
}
void g6e_disable(struct g6e_context* s){
    if(!s)return;
    __atomic_store_n(&s->disable_requested,1,__ATOMIC_RELEASE);
    if(enter(s)){__atomic_store_n(&s->disable_requested,0,__ATOMIC_RELEASE);reset(s);leave(s);}
}
