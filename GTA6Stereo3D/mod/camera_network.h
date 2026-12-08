#pragma once
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <errno.h>
#include <time.h>
#include "../temporal/camera_protocol.h"
#ifdef G6_PRO_RT_EXPERIMENT
#include "pro_rt_pref.h"
#endif
#ifdef G6_ENABLE_DATA_MODE
#include "../temporal/data_mode.h"
static uint64_t data_mode_guard,data_mode_due;
#endif
#ifdef G6_ENABLE_VRIK
#include "../temporal/vrik_pad_protocol.h"
#endif
/* Runs in the persistent payload, not in a game render callback. Only the
 * typed private exchange is copied; no debugger protocol is used per frame. */
struct g6a_retry { uint64_t due,sequence;unsigned repeats;struct g6a_frame frame; };
struct g6a_network {
    int socket,peer_valid;struct sockaddr_in peer;
    uint64_t client,lease,session,published,received,sequence,mailbox,render;
    uint32_t capabilities,history;
    struct g6a_retry retry[G6A_FRAME_SLOTS];
#ifdef G6_ENABLE_VRIK
    uint64_t body_received,body_guard,pad_received,pad_guard;
    struct g6a_control last_control;
#endif
};
static struct g6a_network net={.socket=-1};
static uint64_t g6a_now(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;return (uint64_t)t.tv_sec*1000000+(uint64_t)t.tv_nsec/1000;}
static uint64_t g6a_new_session(void){uint64_t n=0;arc4random_buf(&n,sizeof(n));return n?n:1;}
static int g6a_peer(const struct sockaddr_in* p){return net.peer_valid&&p->sin_addr.s_addr==net.peer.sin_addr.s_addr&&p->sin_port==net.peer.sin_port;}
static void g6a_send(unsigned type,const void* body,unsigned size,uint64_t sequence){
    unsigned char packet[G6A_MAX_PACKET];if(!net.peer_valid||size+24>sizeof(packet))return;
    memcpy(packet+24,body,size);g6a_packet_seal(packet,size+24,type,sequence);
    sendto(net.socket,packet,size+24,MSG_DONTWAIT,(const struct sockaddr*)&net.peer,sizeof(net.peer));
}
static void g6a_network_open(void){
    int s=socket(AF_INET,SOCK_DGRAM,0);if(s<0){logline("camera UDP socket unavailable; video transport remains available");return;}
    struct sockaddr_in address={0};address.sin_len=sizeof(address);address.sin_family=AF_INET;address.sin_port=htons(G6A_PORT);address.sin_addr.s_addr=INADDR_ANY;
    if(fcntl(s,F_SETFL,O_NONBLOCK)<0||bind(s,(const struct sockaddr*)&address,sizeof(address))<0){close(s);logline("camera UDP port unavailable; video transport remains available");return;}
    net.socket=s;logline("camera UDP ready on port 51826");
}
static void g6a_welcome(uint64_t client,uint64_t sequence){
    struct g6a_welcome reply={client,net.session,net.render,net.capabilities,net.history};
    g6a_send(G6A_WELCOME,&reply,sizeof(reply),sequence);
}
#ifdef G6_PRO_RT_EXPERIMENT
static uint32_t pro_rt_reported_active=2;
static void pro_rt_send_status(void){
    struct g6a_pro_rt_status status={net.client,pro_rt_last.command,pro_rt_desired,pro_rt_active,pro_rt_last.status,0};
    g6a_send(G6A_PRO_RT_STATUS,&status,sizeof(status),status.command);
    pro_rt_reported_active=pro_rt_active;
}
#endif
static int g6a_finite(float v){uint32_t bits;memcpy(&bits,&v,4);return (bits&0x7f800000u)!=0x7f800000u;}
static int g6a_control_valid(const struct g6a_control* c){
    if(c->enabled>1||c->head_valid>1||(!g6a_xr_fov(c->projection)&&c->keep_fov_constraint>1)||(c->warp_mode&~(G6A_WARP_MASK|G6A_MOTION_MODE_MASK))||c->reserved>1)return 0;
    if(!c->enabled)return 1; // Release never depends on obsolete calibration fields.
    if(g6a_xr_mode(c->projection)){
        struct g6a_vr_pose vr;memcpy(&vr,(const unsigned char*)c+offsetof(struct g6a_control,eyes),sizeof(vr));
        if(!c->head_valid||!c->sensor_frame||vr.reserved!=0)return 0;
        for(unsigned e=0;e<2;++e){
            for(unsigned j=0;j<3;++j)if(!(vr.position[e][j]>=-32 && vr.position[e][j]<=32))return 0;
            float norm=0;for(unsigned j=0;j<4;++j)norm+=vr.rotation[e][j]*vr.rotation[e][j];
            if(!(norm>.999f&&norm<1.001f&&vr.focal_y[e]>.03f&&vr.focal_y[e]<20.f))return 0;
            for(unsigned j=0;j<2;++j)if(!(vr.principal[e][j]>=-2 && vr.principal[e][j]<=2))return 0;
        }
        if(g6a_xr_fov(c->projection)){
            struct g6a_vr_fov lens;memcpy(&lens,(const unsigned char*)c+offsetof(struct g6a_control,eyes),sizeof(lens));
            for(unsigned e=0;e<2;++e)if(!(lens.focal_x[e]>.03f&&lens.focal_x[e]<20.f))return 0;
            if(c->projection==G6A_OPENXR_MONO &&
               (memcmp(vr.position[0],vr.position[1],12)||memcmp(vr.rotation[0],vr.rotation[1],16)||
                memcmp(vr.principal[0],vr.principal[1],8)||vr.focal_y[0]!=vr.focal_y[1]||lens.focal_x[0]!=lens.focal_x[1]))return 0;
        }
        return 1;
    }
    if(c->projection!=G6A_MANUAL&&c->projection!=G6A_WINDOW&&c->projection!=G6A_SANDBOX&&c->projection!=G6A_KEEP_FOV)return 0;
    const unsigned char* p=(const unsigned char*)c+offsetof(struct g6a_control,eyes);
    for(unsigned i=0;i<21;++i){float f;memcpy(&f,p+4*i,4);if(!g6a_finite(f))return 0;}
    if(c->eye_separation<0||c->eye_separation>.8f||c->convergence<.1f||c->convergence>100||c->reference_depth<.1f||c->reference_depth>20||
       c->reference_scale<.1f||c->reference_scale>1||c->screen_width<.01f||c->screen_width>3||c->screen_height<.01f||c->screen_height>3||
       c->viewing_distance<.1f||c->viewing_distance>2.5f||c->physical_ipd<0||c->physical_ipd>.100001f||
       c->world_scale<.1f||c->world_scale>1||c->camera_scale<.1f||c->camera_scale>10||c->camera_distance<-10||c->camera_distance>10||
       c->horizontal_fov_offset<-45||c->horizontal_fov_offset>45||c->head_gain<0||c->head_gain>2||c->head_limit<0||c->head_limit>.2f||c->head_smoothing<0||c->head_smoothing>1)return 0;
    if(c->head_valid)for(unsigned i=0;i<2;++i)if(c->eyes[i*3]<-2||c->eyes[i*3]>2||c->eyes[i*3+1]<-2||c->eyes[i*3+1]>2||c->eyes[i*3+2]<.1f||c->eyes[i*3+2]>2.5f)return 0;
    return 1;
}
#ifdef G6_ENABLE_VRIK
static int g6a_pad_valid(const struct g6p_input* p,const struct g6a_control* c){
    return p->session==c->session&&p->client_nonce==c->client_nonce&&p->sequence==c->sequence&&
        p->settings==c->settings&&g6p_valid(p)&&(!p->enabled||
        (c->enabled&&g6a_xr_fov(c->projection)&&p->sensor_frame==c->sensor_frame));
}
static int g6a_body_valid(const struct g6v_tracking* t,const struct g6a_control* c){
    if(t->sequence!=c->sequence||t->settings!=c->settings||!g6v_tracking_valid(t))return 0;
    if(!t->enabled)return 1;
    if(!c->enabled||!c->head_valid||!g6a_xr_fov(c->projection)||t->sensor_frame!=c->sensor_frame)return 0;
    struct g6a_vr_pose vr;memcpy(&vr,c->eyes,sizeof(vr));
    for(unsigned j=0;j<3;++j){float d=t->pose[0].position[j]-(vr.position[0][j]+vr.position[1][j])*.5f;if(!(d>-.001f&&d<.001f))return 0;}
    float dot=0;for(unsigned j=0;j<4;++j)dot+=t->pose[0].rotation[j]*vr.rotation[0][j];
    return dot>.9999f||dot<-.9999f;
}
#endif
static int g6a_video_frame_valid(const struct g6a_frame* f,uint64_t session){
    const uint32_t* t=f->tag;const uint32_t* c=f->camera;
    return ((t[0]==0x37443647&&t[1]==0x107)||(t[0]==0x38443647&&t[1]==0x308))&&
        g6a_u64(t+16)==session&&t[23]==c[G6A_CRC]&&t[31]==g6a_crc(t,124)&&c[G6A_CRC]==g6a_crc(c,1020);
}
#ifdef G6_PRO_RT_EXPERIMENT
#include "pro_rt_timing.h"
#endif
#ifdef G6_ENABLE_BVH_QUERY
#include "surface_network.h"
#endif
static void g6a_network_tick(int available){
    if(net.socket<0)return;uint64_t now=g6a_now(),exchange=STATE+offsetof(struct g6n_state,exchange);
    uint64_t head[4]={0};
    if(!available||!rd(exchange,head,sizeof(head)))head[0]=0;
    if(head[0]!=net.session){net.session=head[0];net.published=net.received=net.mailbox=net.render=0;memset(net.retry,0,sizeof(net.retry));
#ifdef G6_ENABLE_VRIK
        net.body_received=net.body_guard=net.pad_received=net.pad_guard=0;memset(&net.last_control,0,sizeof(net.last_control));
#endif
    }
    net.capabilities=(uint32_t)head[3];net.history=(uint32_t)(head[3]>>32);
#ifdef G6_PRO_RT_EXPERIMENT
    net.capabilities|=G6_PRO_RT_CAPABILITY;
#endif
#ifdef G6_ENABLE_VRIK
    if(available)net.capabilities|=G6P_CAPABILITY;
#endif
#ifdef G6_ENABLE_BVH_QUERY
    if(available)net.capabilities|=G6S_CAPABILITY|G6S_HINT_CAPABILITY;
#endif
#ifdef G6_ENABLE_DATA_MODE
    if(available)net.capabilities|=G6D_CAPABILITY;
#endif
    for(unsigned i=0;i<16;++i){
        unsigned char packet[G6A_MAX_PACKET+1];struct sockaddr_in peer;socklen_t bytes=sizeof(peer);
        ssize_t size=recvfrom(net.socket,packet,sizeof(packet),MSG_DONTWAIT,(struct sockaddr*)&peer,&bytes);
        if(size<0)break;if(bytes!=sizeof(peer)||!g6a_packet_valid(packet,(unsigned)size))continue;
        struct g6a_header h;memcpy(&h,packet,sizeof(h));
        if(h.type==G6A_HELLO&&size==24+sizeof(struct g6a_hello)){
            struct g6a_hello hello;memcpy(&hello,packet+24,sizeof(hello));
            if(!hello.client_nonce||(!g6a_peer(&peer)&&net.peer_valid&&now-net.lease<=500000))continue;
            if(!g6a_peer(&peer)||net.client!=hello.client_nonce){net.received=0;net.client=hello.client_nonce;
#ifdef G6_PRO_RT_EXPERIMENT
                memset(&pro_rt_last,0,sizeof(pro_rt_last));
#endif
#ifdef G6_ENABLE_BVH_QUERY
                surface_net.received=surface_net.lease=surface_net.hints_received=surface_net.hints_at=0;surface_net.control.enabled=0;memset(surface_net.sent,0,sizeof(surface_net.sent));
#endif
#ifdef G6_ENABLE_VRIK
                net.body_received=net.pad_received=0;memset(&net.last_control,0,sizeof(net.last_control));
#endif
            }
            net.peer=peer;net.peer_valid=1;net.lease=now;g6a_welcome(hello.client_nonce,h.sequence);
#ifdef G6_PRO_RT_EXPERIMENT
            pro_rt_send_status();
#endif
            continue;
        }
        if(!g6a_peer(&peer))continue;
#ifdef G6_PRO_RT_EXPERIMENT
        if(h.type==G6A_PRO_RT_SET){
            if(size==24+sizeof(struct g6a_pro_rt_request)&&h.flags==0&&now-net.lease<=500000){
                struct g6a_pro_rt_request q;memcpy(&q,packet+24,sizeof(q));
                if(pro_rt_pref_receive(&q,net.client,h.sequence))pro_rt_send_status();
            }
            continue;
        }
#endif
#ifdef G6_ENABLE_DATA_MODE
        if(h.type==G6A_DATA_MODE&&size==24+sizeof(struct g6d_request)&&available&&net.session&&now-net.lease<=500000){
            struct g6d_request q;memcpy(&q,packet+24,sizeof(q));
            if(q.session!=net.session||q.client!=net.client||!q.command||q.command!=h.sequence||q.mode>1||q.reserved)continue;
            struct g6d_mailbox m={++data_mode_guard*2-1,q};const uint64_t at=module_base+SYMBOL_g6d_incoming;
            if(wr(at,&m.guard,8)&&wr(at+8,&m.request,sizeof(m.request))){++m.guard;wr(at,&m.guard,8);}
            continue;
        }
#endif
#ifdef G6_ENABLE_BVH_QUERY
        if(h.type==G6A_SURFACE_HINTS&&available&&net.session){g6s_receive_hints(packet+24,(unsigned)size-24,h.sequence,now);continue;}
        if(h.type==G6A_SURFACE_CONTROL&&available&&net.session){g6s_receive(packet+24,(unsigned)size-24,h.sequence,now);continue;}
#endif
        if(h.type==G6A_PING&&size==24+sizeof(struct g6a_ping)){
            struct g6a_ping ping;memcpy(&ping,packet+24,sizeof(ping));ping.server_receive=now;ping.server_send=g6a_now();
            g6a_send(G6A_PONG,&ping,sizeof(ping),h.sequence);continue;
        }
#ifdef G6_ENABLE_VRIK
        if(h.type==G6P_PACKET&&size==24+sizeof(struct g6p_input)&&available&&net.session){
            struct g6p_input p;memcpy(&p,packet+24,sizeof(p));const struct g6a_control* c=&net.last_control;
            if(p.session!=net.session||p.client_nonce!=net.client||p.sequence!=h.sequence||p.sequence<=net.pad_received||
               !g6a_pad_valid(&p,c))continue;
            struct g6p_mailbox m={++net.pad_guard*2-1,now,p};uint64_t at=module_base+SYMBOL_g6p_incoming;
            if(!wr(at,&m.guard,8)||!wr(at+8,(const unsigned char*)&m+8,sizeof(m)-8))continue;
            ++m.guard;if(!wr(at,&m.guard,8))continue;net.pad_received=p.sequence;continue;
        }
        if(h.type==G6A_BODY&&size==24+sizeof(struct g6v_tracking)&&available&&net.session){
            struct g6v_tracking t;memcpy(&t,packet+24,sizeof(t));const struct g6a_control* c=&net.last_control;
            if(t.session!=net.session||t.client_nonce!=net.client||t.sequence!=h.sequence||t.sequence<=net.body_received||
               !g6a_body_valid(&t,c))continue;
            struct g6v_mailbox m={++net.body_guard*2-1,now,t};uint64_t at=module_base+SYMBOL_g6v_incoming;
            if(!wr(at,&m.guard,8)||!wr(at+8,(const unsigned char*)&m+8,sizeof(m)-8))continue;
            ++m.guard;if(!wr(at,&m.guard,8))continue;net.body_received=t.sequence;continue;
        }
#endif
        if(h.type!=G6A_CONTROL||size!=24+sizeof(struct g6a_control)||!available||!net.session)continue;
        struct g6a_control c;memcpy(&c,packet+24,sizeof(c));
        if(c.session!=net.session||c.client_nonce!=net.client||c.sequence!=h.sequence||c.sequence<=net.received||!g6a_control_valid(&c))continue;
        struct g6a_control_mailbox m={++net.mailbox*2-1,now,c};
        const uint64_t at=exchange+offsetof(struct g6a_exchange,incoming);
        if(!wr(at,&m.guard,8)||!wr(at+8,(const unsigned char*)&m+8,sizeof(m)-8))continue;
        ++m.guard;if(!wr(at,&m.guard,8))continue;
        net.received=c.sequence;net.lease=now;wr(exchange+offsetof(struct g6a_exchange,received_sequence),&net.received,8);
#ifdef G6_ENABLE_VRIK
        net.last_control=c;
#endif
    }
#ifdef G6_PRO_RT_EXPERIMENT
    if(pro_rt_active!=pro_rt_reported_active&&net.peer_valid&&now-net.lease<=500000)pro_rt_send_status();
#endif
    if(!net.session||!net.peer_valid||now-net.lease>500000)return;
#ifdef G6_ENABLE_DATA_MODE
    if(available&&now>=data_mode_due){
        struct g6d_publication p;uint64_t after;const uint64_t at=module_base+SYMBOL_g6d_outgoing;
        for(unsigned attempt=0;attempt<3;++attempt){
            if(rd(at,&p,sizeof(p))&&rd(at,&after,8)&&p.guard&&!(p.guard&1)&&after==p.guard&&p.status.session==net.session){
                /* State query is available before any data frame or tracking. */
                g6a_send(G6A_DATA_STATUS,&p.status,sizeof(p.status),++net.sequence);break;
            }
        }
        data_mode_due=now+100000;
    }
#endif
    if(head[1]!=net.published){
        uint64_t first=net.published+1;if(head[1]>=G6A_FRAME_SLOTS&&first<=head[1]-G6A_FRAME_SLOTS)first=head[1]-G6A_FRAME_SLOTS+1;
        for(uint64_t n=first;n<=head[1];++n){
            const uint64_t at=exchange+offsetof(struct g6a_exchange,frames)+(n-1)%G6A_FRAME_SLOTS*sizeof(struct g6a_frame_slot);
            struct g6a_frame_slot slot;uint64_t after;
            if(!rd(at,&slot,sizeof(slot))||!rd(at,&after,8)||slot.guard!=n*2||after!=slot.guard)continue;
            if(!g6a_video_frame_valid(&slot.frame,net.session))continue;
#ifdef G6_PRO_RT_EXPERIMENT
            pro_rt_timing(net.session,slot.frame.tag);
#endif
            struct g6a_retry* retry=&net.retry[(n-1)%G6A_FRAME_SLOTS];retry->frame=slot.frame;retry->sequence=++net.sequence;retry->due=now+4000;retry->repeats=2;
            net.render=g6a_u64(slot.frame.camera+G6A_RENDER);
            g6a_send(G6A_FRAME,&slot.frame,sizeof(slot.frame),retry->sequence);
        }
        net.published=head[1];
    }
    for(unsigned i=0;i<G6A_FRAME_SLOTS;++i)if(net.retry[i].repeats&&now>=net.retry[i].due){
        g6a_send(G6A_FRAME,&net.retry[i].frame,sizeof(net.retry[i].frame),net.retry[i].sequence);--net.retry[i].repeats;net.retry[i].due=now+4000;
    }
#ifdef G6_ENABLE_BVH_QUERY
    g6s_network_tick(now,available);
#endif
}
