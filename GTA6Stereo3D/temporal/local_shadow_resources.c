#include "local_shadow_resources.h"
static void zero(void* p,size_t n){uint8_t* a=p;while(n--)*a++=0;}
static void copy(void* d,const void* p,size_t n){uint8_t* a=d;const uint8_t* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,size_t n){const uint8_t* x=a;const uint8_t* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static uint64_t read64(uint64_t p){return *(const uint64_t*)(uintptr_t)p;}
static uint64_t resource(uint64_t owner,unsigned group){return group<3?(ptr(owner)?read64(owner+8):0):owner;}
int g6ls_describe(struct g6ls_layout* l,const struct g6ls_image* original,uint64_t epoch){
    static const uint8_t formats[3]={0x3e,0x2a,0x3e};
    if(!l||!original||!epoch)return 0;zero(l,sizeof(*l));l->epoch=epoch;
    for(unsigned g=0;g<G6LS_GROUPS;++g){
        unsigned b=g*4;
        if(g==2&&!original->handle[b]){for(unsigned j=0;j<4;++j)if(original->handle[b+j])return 0;continue;}
        l->enabled|=1u<<g;
        for(unsigned s=0;s<2;++s){
            uint64_t o=original->handle[b+s],v=original->handle[b+2+s],r=resource(o,g);
            if(!ptr(o)||!ptr(v)||!ptr(r)||read64(v+8)!=r||!read64(r+0x18))return 0;
            if(g<3){
                const uint8_t* d=(const void*)(uintptr_t)(r+0x38);
                if(!*(const uint16_t*)d||!*(const uint16_t*)(d+2)||*(const uint16_t*)(d+4)!=1||
                   d[6]!=1||d[7]!=formats[g]||d[8]!=0xff||d[9]||d[10]!=1||d[11]||d[12]||d[13])return 0;
                if(s&&!equal(l->texture[g],d,14))return 0;copy(l->texture[g],d,14);
            }else if(*(const uint32_t*)(uintptr_t)(o+8)!=0x180||
                     (*(const uint16_t*)(uintptr_t)(o+0xc)&0xfff)!=8)return 0;
        }
    }return 1;
}
void g6ls_resources_destroy(const struct g6ls_api* a,struct g6ls_image* p){
    for(unsigned g=0;g<G6LS_GROUPS;++g)for(unsigned s=0;s<2;++s){
        unsigned b=g*4+s;
        if(p->handle[b+2])a->gpu.release_view((void*)(uintptr_t)p->handle[b+2]);
        if(p->handle[b])(g<3?a->gpu.release_texture:a->gpu.release_buffer)((void*)(uintptr_t)p->handle[b]);
        p->handle[b]=p->handle[b+2]=0;
    }
}
static int unique(const struct g6ls_image* original,const struct g6ls_image owned[2],
                  uint64_t candidate,unsigned group,int owner){
    if(!ptr(candidate))return 0;
    uint64_t r=owner?resource(candidate,group):0;
    if(owner&&!ptr(r))return 0;
    uint64_t allocation=owner?read64(r+0x18):0;
    if(owner&&!allocation)return 0;
    for(unsigned k=0;k<3;++k){const struct g6ls_image* p=k?&owned[k-1]:original;
        for(unsigned i=0;i<G6LS_HANDLES;++i){
            if(candidate==p->handle[i])return 0;
            if(owner&&i%4<2&&p->handle[i]&&allocation==read64(resource(p->handle[i],i/4)+0x18))return 0;
        }
    }return 1;
}
int g6ls_resources_create(const struct g6ls_layout* l,const struct g6ls_api* a,
                         const struct g6ls_image* original,struct g6ls_image out[2]){
    if(!l||!a||!original||!out||(l->enabled&27u)!=27u||(l->enabled&~31u)||
       !a->render_texture||!a->gpu.buffer||!a->gpu.texture||!a->gpu.view||!a->gpu.buffer_view||
       !a->gpu.linear_bytes||!a->gpu.stage_alloc||!a->gpu.stage_free||
       !a->gpu.release_view||!a->gpu.release_buffer||!a->gpu.release_texture||!a->gpu.view_template[0])return 0;
    zero(out,2*sizeof(*out));size_t sizes[G6LS_GROUPS],maximum=0;void* stage=0;int ok=0;
    for(unsigned g=0;g<G6LS_GROUPS;++g){
        sizes[g]=0;if(!(l->enabled&(1u<<g)))continue;
        size_t bytes=g<3?a->gpu.linear_bytes(l->texture[g],0,1):0x180u*8;
        if(!bytes||bytes>a->gpu.max_stage_bytes)return 0;
        sizes[g]=bytes;if(bytes>maximum)maximum=bytes;
    }
    stage=a->gpu.stage_alloc(a->gpu.user,maximum);if(!stage)return 0;zero(stage,maximum);
    for(unsigned e=0;e<2;++e)for(unsigned g=0;g<G6LS_GROUPS;++g)if(sizes[g]){
        struct g6g_initial_data init={stage,sizes[g],0};const uint32_t clear[4]={0};
        for(unsigned s=0;s<2;++s){
            unsigned b=g*4+s;void* o;
            if(g<2)o=a->render_texture(0,0,l->texture[g],clear,1,&init,0xa8,0,0);
            else if(g==2)o=a->gpu.texture(0,0,0,l->texture[g],clear,&init,0x88,0);
            else o=a->gpu.buffer(0x180,8,1,&init,0x88,0,0x2d,0,0);
            if(!o)goto done;
            if(!unique(original,out,(uint64_t)(uintptr_t)o,g,1))goto done;
            out[e].handle[b]=(uint64_t)(uintptr_t)o;
            void* v;
            if(g>=3){const uint32_t range[3]={0,0xffffffffu,0};v=a->gpu.buffer_view(o,(uint32_t*)range,0);}
            else {
                uint8_t d[28]={0};copy(d,a->gpu.view_template[0],16);*(uint32_t*)(d+16)=4095;
                unsigned f=((const uint8_t*)o)[0x13];
                if((f<=0x37&&((UINT64_C(0x80010000100000)>>f)&1))||f==0x76)d[24]=1;
                v=a->gpu.view((void*)(uintptr_t)resource((uint64_t)(uintptr_t)o,g),d,0);
            }
            if(!v||!unique(original,out,(uint64_t)(uintptr_t)v,g,0))goto done;
            out[e].handle[b+2]=(uint64_t)(uintptr_t)v;
            if(read64((uint64_t)(uintptr_t)v+8)!=resource((uint64_t)(uintptr_t)o,g))goto done;
        }
    }
    ok=1;
done:
    a->gpu.stage_free(a->gpu.user,stage);
    if(!ok){g6ls_resources_destroy(a,&out[0]);g6ls_resources_destroy(a,&out[1]);}
    return ok;
}
