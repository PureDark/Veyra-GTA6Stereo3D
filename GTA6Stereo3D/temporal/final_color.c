#include "final_color.h"
struct g6f_shader {uint32_t offset,bytes,native_bytes,hash,tag,table_bytes,texture,root,width,height;};
#include "final_color_shaders.h"
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&3);}
static void copy(void* d,const void* s,unsigned n){volatile unsigned char* a=d;const volatile unsigned char* b=s;while(n--)*a++=*b++;}
static uint32_t hash(const void* p,unsigned n){const volatile unsigned char* b=p;uint32_t h=2166136261u;while(n--)h=(h^*b++)*16777619u;return h;}
static int kind(struct g6f_state* s,uint64_t table){
    const uint32_t* t=(const uint32_t*)table;
    if(t[0]!=8||t[2]!=9||t[3]||t[4]!=6||t[6]!=6||t[8]!=10||t[10]!=11)return -1;
    for(unsigned k=0;k<G6F_COUNT;++k)if(s->original[k]==table){if(t[7]==shaders[k].tag&&((uint64_t)t[1]<<8)==s->code[k])return (int)k;++s->rejected;return -1;}
    uint32_t bytes=t[5]&0xffffff;uint64_t code=(uint64_t)t[1]<<8;if(!ptr(code))return -1;
    for(unsigned k=0;k<G6F_COUNT;++k){const struct g6f_shader* sh=shaders+k;
        if(t[7]!=sh->tag)continue;
        if(bytes<sh->native_bytes||bytes>sh->native_bytes+0x200||(sh->table_bytes&&bytes!=sh->table_bytes))continue;
        if(hash((const void*)code,sh->native_bytes)!=sh->hash)continue;
        if(s->original[k]&&s->original[k]!=table){++s->rejected;return -1;}
        uint64_t target=s->scratch+k*0x1000,owned=target+0xf00;
        copy((void*)target,shader_code+sh->offset,sh->bytes);copy((void*)owned,t,48);
        uint32_t* q=(uint32_t*)owned;q[1]=(uint32_t)(target>>8);q[3]=(uint32_t)(target>>40);
        q[5]=0x21000000|sh->bytes;q[7]=hash(shader_code+sh->offset,sh->bytes);
        __asm__ volatile("sfence":::"memory");s->owned[k]=owned;s->original[k]=table;s->code[k]=code;s->ready|=1u<<k;return (int)k;
    }
    return -1;
}
void g6f_link(struct g6f_state* s,uint64_t scratch,uint64_t commands,uint32_t words,int native,uint32_t* ui){
    if(!scratch||!ptr(commands)||words>0x40000)return;
    s->scratch=scratch;uint32_t* p=(uint32_t*)commands,*binding=0;uint64_t root0=0,root2=0;
    int active=-1;unsigned tl=~0u,br=~0u;
    for(unsigned i=0;i<words;){
        uint32_t h=p[i],n=(h>>30)==2?1:((h>>16)&0x3fff)+2;if(n>words-i)break;
        if(h==0xc0036300&&p[i+4]==6){
            uint64_t a=(uint64_t)p[i+1]|((uint64_t)p[i+2]<<32);
            // Recorded fullscreen commands can be reused by a menu. Restore
            // only our own binding before deciding whether THIS submission
            // has a TAA capture; the immutable table itself is never edited.
            for(unsigned k=0;k<G6F_COUNT;++k)if(a&&a==s->owned[k]){
                a=s->original[k];p[i+1]=(uint32_t)a;p[i+2]=(uint32_t)(a>>32);break;
            }
            active=-1;binding=0;
            if(native&&ptr(a)&&*(uint32_t*)a==8){active=kind(s,a);binding=p+i+1;}
        }
        if(!native){i+=n;continue;}
        if(h==0xc0039f00&&p[i+4]<=64){
            uint64_t a=(uint64_t)p[i+1]|((uint64_t)p[i+2]<<32);
            if(ptr(a)){const uint32_t* t=(const uint32_t*)a;for(unsigned k=0;k<p[i+4];++k){if(t[2*k]==0xc)tl=t[2*k+1];if(t[2*k]==0xd)br=t[2*k+1];}}
        }
        if((h&0xc000ffff)==0xc0007600&&n>=4){
            for(unsigned k=0;k<2;++k){unsigned reg=0xc+k*2;if(p[i+1]<=reg&&reg-p[i+1]<=n-4){unsigned j=i+2+reg-p[i+1];uint64_t a=(uint64_t)p[j]|((uint64_t)p[j+1]<<32);if(k)root2=a;else root0=a;}}
        }
        if(active>=0&&binding&&h==0xc0012d00&&p[i+1]==3&&tl==0&&br==0x08700f00){
            const struct g6f_shader* sh=shaders+active;uint64_t root=sh->root==0xc?root0:root2;
            if(ptr(root)){const uint32_t* t=(const uint32_t*)(root+sh->texture);
                unsigned width=(((t[2]&4095)<<2)|((t[1]>>30)&3))+1,height=((t[2]>>14)&16383)+1;
                if(t[0]&&width==sh->width&&height==sh->height){
                    // This is the verified fullscreen HDR UI surface, consumed
                    // immediately before final output. Freeze its descriptor
                    // into the same reserved slot as this frame's TAA snapshot.
                    // SDR's vertex-alpha path needs separate live validation.
                    if(active==2&&ui)copy(ui,t,32);
                    uint64_t owned=s->owned[active];binding[0]=(uint32_t)owned;binding[1]=(uint32_t)(owned>>32);
                    __asm__ volatile("sfence":::"memory");++s->draws[active];
                }
            }
        }
        i+=n;
    }
    __asm__ volatile("sfence":::"memory");
}
