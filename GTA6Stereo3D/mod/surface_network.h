#pragma once
/* Included after camera network helpers. Persistent loader work only: bounded
   copies of completed private query results; no live BLAS reads and no debugger. */
#include "../geometry/query_native.h"
#include "../geometry/surface_decode.h"
struct g6s_sent {uint64_t key[2],at;};
static struct {
    struct g6s_control control;
    struct g6s_hints hints;
    uint64_t hints_received,hints_at;
    struct g6bq_control query;
    struct g6bq_hit hits[G6BQ_MAX_RAYS];
    struct g6s_sent sent[G6S_MAX_FACES];
    uint64_t session,received,lease,request,handled,due,batch,report;
    uint32_t history,hints_used;
} surface_net;
static int g6s_receive_hints(const void* data,unsigned bytes,uint64_t sequence,uint64_t now){
    if(bytes!=sizeof(struct g6s_hints))return 0;
    struct g6s_hints h;memcpy(&h,data,sizeof(h));
    if(h.session!=net.session||h.client_nonce!=net.client||h.history!=net.history||!h.render||
       h.sequence!=sequence||sequence<=surface_net.hints_received||h.count>G6S_MAX_HINTS)return 0;
    for(unsigned i=0;i<h.count;i++)if(h.items[i].pixel>=1920*1080||h.items[i].eye>1||
       !g6s_finite(h.items[i].tmin)||h.items[i].tmin<0||h.items[i].tmin>=200||h.items[i].reserved)return 0;
    surface_net.hints=h;surface_net.hints_received=sequence;surface_net.hints_at=now;return 1;
}
static int g6s_receive(const void* data,unsigned bytes,uint64_t sequence,uint64_t now){
    if(bytes!=sizeof(struct g6s_control))return 0;
    struct g6s_control c;memcpy(&c,data,sizeof(c));
    if(c.session!=net.session||c.client_nonce!=net.client||c.sequence!=sequence||sequence<=surface_net.received||
       c.enabled>1||c.rays<16||c.rays>G6BQ_MAX_RAYS||
       !(c.convergence>=.1f&&c.convergence<=100)||!(c.tmax>=1&&c.tmax<=200)||
       !(c.eye_offsets[0]>=-.5f&&c.eye_offsets[0]<=.5f)||!(c.eye_offsets[1]>=-.5f&&c.eye_offsets[1]<=.5f))return 0;
    surface_net.control=c;surface_net.received=sequence;surface_net.lease=now;return 1;
}
static void g6s_network_tick(uint64_t now,int available){
    if(surface_net.session!=net.session||surface_net.history!=net.history){
        memset(surface_net.sent,0,sizeof(surface_net.sent));surface_net.session=net.session;surface_net.history=net.history;
        surface_net.handled=0;surface_net.due=now;
    }
    if(!available||!net.session||!net.peer_valid||now-net.lease>500000||
       !surface_net.control.enabled||surface_net.control.session!=net.session||now-surface_net.lease>500000)return;
    uint64_t at=module_base+SYMBOL_g6n_bvh_query;
    uint32_t head[4];if(!rd(at,head,sizeof(head))||head[1]!=2)return;
    if(now>=surface_net.report){
        uint32_t status[8];if(rd(at,status,sizeof(status))){
            fprintf(logf,"PID %d: surface query phase=%u error=%u request=%llu batches=%llu holeHints=%u\n",game,status[0],status[5],(unsigned long long)surface_net.request,(unsigned long long)surface_net.batch,surface_net.hints_used);fflush(logf);
        }
        surface_net.report=now+2000000;
    }
    if(head[0]==G6BQ_CAPTURE_READY&&surface_net.request&&surface_net.handled!=surface_net.request){
        struct g6bq_control* q=&surface_net.query;uint32_t after;
        if(!rd(at,q,sizeof(*q))||q->phase!=G6BQ_CAPTURE_READY||q->request!=surface_net.request||
           q->captured_request!=q->request||q->request==surface_net.handled||q->count>G6BQ_MAX_RAYS||!q->render)return;
        // Native phase READY is published only after the matched completion
        // ticket; read only that private allocation, never arbitrary GPU memory.
        uint64_t gpu[2];if(!rd(STATE+offsetof(struct g6n_state,gpu),gpu,sizeof(gpu)))return;
        uint64_t first=gpu[0]+G6N_BVH_GPU_OFFSET+G6BQ_BANK_BASE;
        if(q->hits_gpu!=first+G6BQ_HITS_OFFSET&&q->hits_gpu!=first+G6BQ_BANK_STRIDE+G6BQ_HITS_OFFSET)return;
        if(!rd(q->hits_gpu,surface_net.hits,q->count*sizeof(struct g6bq_hit))||!rd(at,&after,4)||after!=G6BQ_CAPTURE_READY)return;
        if(g6a_u64(q->matched_camera+G6A_SESSION)!=net.session||q->matched_camera[G6A_HISTORY]!=net.history){surface_net.handled=q->request;surface_net.due=now;goto rearm;}
        struct g6s_packet packet={.session=net.session,.render=q->render,.batch=++surface_net.batch,.history=net.history};
        const float* camera=(const float*)q->query_camera;
        float origin[3]={camera[60],camera[61],camera[62]};
        for(unsigned i=0;i<q->count;++i){
            const struct g6bq_hit* hit=&surface_net.hits[i];struct g6s_face face;
            if(hit->frame!=q->graph||hit->tag!=q->rays[i].tag||!g6s_decode(hit,origin,&face))continue;
            if(i<q->count/2)face.flags|=G6S_EDGE;
            /* This is a geometric candidate, not a certified static object.
               PC static-mask/depth evidence decides persistent texture validity. */
            struct g6s_sent* prior=&surface_net.sent[face.key[0]%G6S_MAX_FACES];
            if(prior->key[0]==face.key[0]&&prior->key[1]==face.key[1]&&now-prior->at<1000000)continue;
            prior->key[0]=face.key[0];prior->key[1]=face.key[1];prior->at=now;
            packet.faces[packet.count++]=face;
            if(packet.count==G6S_PACKET_FACES){g6a_send(G6S_FACES_TYPE,&packet,32+packet.count*sizeof(face),++net.sequence);packet.count=0;}
        }
        if(packet.count)g6a_send(G6S_FACES_TYPE,&packet,32+packet.count*sizeof(struct g6s_face),++net.sequence);
        surface_net.handled=q->request;surface_net.due=now+125000;
    }
rearm:
    if(now<surface_net.due)return;
    if(head[0]!=G6BQ_IDLE&&head[0]!=G6BQ_REJECTED&&
       !(head[0]==G6BQ_CAPTURE_READY&&surface_net.handled==surface_net.request))return;
    struct g6bq_control* q=&surface_net.query;memset(q,0,sizeof(*q));
    q->version=2;q->mode=G6BQ_QUERY_ON;q->count=surface_net.control.rays;q->scene_slot=685;
    q->request=++surface_net.request;q->convergence=surface_net.control.convergence;q->tmax=surface_net.control.tmax;
    memcpy(q->eye_offsets,surface_net.control.eye_offsets,sizeof(q->eye_offsets));
    // Interleaved full-screen coverage with denser central character contour
    // sampling. Bounded acquisition, not a claim of a PC hole-guided request.
    for(unsigned i=0;i<q->count;i++){
        unsigned phase=(unsigned)(q->request%16),x,y;
        if(i<q->count/2){x=560+(i%16)*50+(phase%4)*11;y=120+((i/16)%8)*110+(phase/4)*23;}
        else {unsigned n=i-q->count/2;x=(n%16)*120+(phase%4)*29+14;y=((n/16)%8)*135+(phase/4)*32+16;}
        if(x>=1920)x=1919;if(y>=1080)y=1079;
        q->rays[i].pixel=y*1920+x;q->rays[i].eye=i&1;q->rays[i].tmin=.05f;q->rays[i].tag=(q->request<<8)|i;
    }
    /* The first rays target actual disocclusions. Hints are bounded acquisition
       requests, never proof of static color; PC visibility checks still apply. */
    surface_net.hints_used=0;
    const struct g6s_hints* h=&surface_net.hints;
    if(h->session==net.session&&h->client_nonce==net.client&&h->history==net.history&&
       now>=surface_net.hints_at&&now-surface_net.hints_at<=500000){
        unsigned count=h->count<q->count?h->count:q->count;
        for(unsigned i=0;i<count;i++)if(h->items[i].tmin<q->tmax){
            ++surface_net.hints_used;q->rays[i].pixel=h->items[i].pixel;q->rays[i].eye=h->items[i].eye;q->rays[i].tmin=h->items[i].tmin;
        }
    }
    uint32_t idle=G6BQ_IDLE,armed=G6BQ_ARMED;
    if(!wr(at,&idle,4)||!wr(at+4,(const unsigned char*)q+4,sizeof(*q)-4)||!wr(at,&armed,4))return;
    surface_net.due=now+125000;
}
