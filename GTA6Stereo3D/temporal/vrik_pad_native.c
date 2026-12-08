#include "native.h"
#include "vrik_pad_protocol.h"
#pragma clang section text=".g6_vrik_code" rodata=".g6_vrik_rodata" bss=".g6_vrik_state" data=".g6_vrik_data"
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
struct g6p_mailbox g6p_incoming;
struct {uint64_t calls,applied,stale,sequence,sensor;} g6p_status;
static struct g6p_input last;
static uint64_t observed,seen,sensor_seen,camera_guard,camera_seen;
static int have,have_camera;
static struct g6a_control camera;
void g6p_apply(void* data){
    ++g6p_status.calls;
    const uint64_t now=((uint64_t(*)(void))g6n_configuration.time)();
    const uint64_t guard=__atomic_load_n(&g6p_incoming.guard,__ATOMIC_ACQUIRE);
    if(guard&&!(guard&1)&&guard!=observed){
        struct g6p_mailbox m;const volatile unsigned char* src=(const void*)&g6p_incoming;unsigned char* dst=(void*)&m;
        for(unsigned i=0;i<sizeof(m);++i)dst[i]=src[i];
        if(guard==m.guard&&guard==__atomic_load_n(&g6p_incoming.guard,__ATOMIC_ACQUIRE)){
            observed=guard;
            if(m.input.session==g6n_configuration.session&&m.input.client_nonce&&m.input.sequence&&g6p_valid(&m.input)){
                if(!have||last.session!=m.input.session||last.client_nonce!=m.input.client_nonce||last.sensor_frame!=m.input.sensor_frame)sensor_seen=now;
                last=m.input;seen=now;have=1;
            }
        }
    }
    const struct g6a_control_mailbox* source=&g6n_storage.exchange.incoming;
    const uint64_t cg=__atomic_load_n(&source->guard,__ATOMIC_ACQUIRE);
    if(cg&&!(cg&1)&&cg!=camera_guard){
        struct g6a_control c;const volatile unsigned char* src=(const void*)&source->control;unsigned char* dst=(void*)&c;
        for(unsigned i=0;i<sizeof(c);++i)dst[i]=src[i];
        if(cg==__atomic_load_n(&source->guard,__ATOMIC_ACQUIRE)){camera=c;camera_guard=cg;camera_seen=now;have_camera=1;}
    }
    if(!have||!have_camera||!last.enabled||last.session!=g6n_configuration.session||camera.session!=last.session||
       !camera.enabled||!g6a_xr_fov(camera.projection)||camera.client_nonce!=last.client_nonce||camera.settings!=last.settings||
       now<camera_seen||now-camera_seen>G6P_TIMEOUT_US||
       now<seen||now-seen>G6P_TIMEOUT_US||now<sensor_seen||now-sensor_seen>G6P_TIMEOUT_US){++g6p_status.stale;return;}
    g6p_merge(data,&last);++g6p_status.applied;g6p_status.sequence=last.sequence;g6p_status.sensor=last.sensor_frame;
}
