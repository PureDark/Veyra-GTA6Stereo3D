#include "data_mode.h"
#define CODE __attribute__((section(".g6_vrik_code")))
#define DATA __attribute__((section(".g6_data_mode")))
DATA struct g6d_mailbox g6d_incoming={0};
DATA struct g6d_publication g6d_outgoing={0};
/* Called only by the existing pacing owner while holding the runtime lock. */
CODE void g6d_tick(struct g6t_runtime* r,uint64_t session,uint64_t encoded,unsigned ready,unsigned error){
    struct g6d_status* s=&g6d_outgoing.status;
    uint64_t guard=__atomic_load_n(&g6d_incoming.guard,__ATOMIC_ACQUIRE);
    if(guard&&!(guard&1)){
        struct g6d_request q=g6d_incoming.request;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if(guard==__atomic_load_n(&g6d_incoming.guard,__ATOMIC_RELAXED)&&q.session==session&&q.client&&q.command&&q.mode<=1&&!q.reserved&&
           (s->session!=session||s->client!=q.client||q.command>s->command)){
            /* Acknowledge only once. Retransmissions never undo physical input. */
            __atomic_add_fetch(&g6d_outgoing.guard,1,__ATOMIC_RELEASE);
            s->session=session;s->client=q.client;s->command=q.command;
            g6t_set_mode(r,q.mode);
        }else __atomic_add_fetch(&g6d_outgoing.guard,1,__ATOMIC_RELEASE);
    }else __atomic_add_fetch(&g6d_outgoing.guard,1,__ATOMIC_RELEASE);
    s->session=session;s->encoded=encoded;s->mode=r->input.mode?1u:r->camera_only?2u:0u;
    s->ready=ready;s->error=error;s->reserved=0;
    __atomic_add_fetch(&g6d_outgoing.guard,1,__ATOMIC_RELEASE);
}
