/* Geometry-only diagnostic kernel. One ray per active lane, Wave64.
 * Uses the game's BVH, not raster/lighting. Divergent BLAS descriptors use an
 * explicit readfirstlane waterfall; each hardware call has a uniform SRD.
 * Dispatch requires a same-frame, GPU-complete live BVH and filter buffer.
 */
typedef unsigned int u32;
typedef unsigned long u64;
typedef float f4 __attribute__((ext_vector_type(4)));
typedef u32 u4 __attribute__((ext_vector_type(4)));
#define G __attribute__((address_space(1)))
#define INLINE static __attribute__((always_inline)) inline
#define INVALID 0xffffffffu
#define STACK 64u
enum { MISS=0, HIT=1, UNSUPPORTED=2, OVERFLOW=3, BAD_INPUT=4, BOUNDS=5,
       FILTER_MISSING=6, STEP_LIMIT=7 };
struct Ray { float origin[3], tmin; float direction[3], tmax; u32 pixel, eye; u64 tag; };
struct Hit {
    u32 status, steps, instance_index, physical_node;
    u32 metadata, geometry, rejected, reserved;
    u64 instance, blas, tag, frame;
    float t, numerator, denominator, bary_i, bary_j;
    u32 leaf[16];
    float world_to_local[12], local_to_world[12];
    u32 padding[3];
};
INLINE u32 rd(u64 p) { return *(G const u32*)p; }
INLINE u64 rq(u64 p) { return *(G const u64*)p; }
INLINE float rf(u64 p) { return *(G const float*)p; }
INLINE float asf(u32 x) { union {u32 u;float f;} v={x}; return v.f; }
INLINE u32 asu(float x) { union {float f;u32 u;} v={x}; return v.u; }
INLINE int finite(float x) { return (asu(x)&0x7f800000u)!=0x7f800000u; }
INLINE int span(u64 off,u64 bytes,u64 limit) { return off<=limit && bytes<=limit-off; }
INLINE int box_valid(u32 node,u32 size) {
    u32 kind=node&7;
    if(node==0x1e)return 1; /* observed user-node sentinel: hardware miss */
    u64 at=(u64)(node>>3)*64;
    return (kind==4||kind==5)&&at>=256&&span(at,kind==4?64:128,size);
}
INLINE u4 desc(u64 base,int scene) {
    u64 n=scene?rq(base+0x58):(u64)(u32)(rd(base+0x58)+1)-1;
    return (u4){(u32)(base>>8),((u32)(base>>40)&0xffu)|0x80000000u,
                (u32)n,((u32)(n>>32)&0x3ffu)|0x81000000u};
}
INLINE u4 intersect(u32 node,float extent,f4 o,f4 d,u4 descriptor) {
    f4 inv={1.0f/d.x,1.0f/d.y,1.0f/d.z,0};
    u4 result={INVALID,INVALID,INVALID,INVALID};
    int pending=1;
    while(pending) {
        u4 selected={__builtin_amdgcn_readfirstlane(descriptor.x),
                     __builtin_amdgcn_readfirstlane(descriptor.y),
                     __builtin_amdgcn_readfirstlane(descriptor.z),
                     __builtin_amdgcn_readfirstlane(descriptor.w)};
        if(descriptor.x==selected.x&&descriptor.y==selected.y&&
           descriptor.z==selected.z&&descriptor.w==selected.w) {
            result=__builtin_amdgcn_image_bvh_intersect_ray(node,extent,o,d,inv,selected);
            pending=0;
        }
    }
    return result;
}
INLINE int push4(G u32* stack,u32 *top,u4 v) {
    for(int k=3;k>=0;--k) if(v[k]!=INVALID) {
        if(*top==STACK)return 0;
        stack[(*top)++]=v[k];
    }
    return 1;
}
INLINE f4 transform(u64 matrix,f4 p,float w) {
    f4 r={0,0,0,0};
    for(u32 j=0;j<3;++j) {
        u64 row=matrix+j*16;
        r[j]=rf(row)*p.x+rf(row+4)*p.y+rf(row+8)*p.z+rf(row+12)*w;
    }
    return r;
}
/* Kernargs are the 64-byte query_root ABI in QUERY-INTEGRATION.md. */
__attribute__((amdgpu_kernel))
void g6_bvh_query(u64 scene,G const struct Ray* rays,G struct Hit* hits,
                  G u32* stacks,u64 filter,u64 filter_bytes,
                  u32 ray_count,u32 max_steps,u64 frame) {
    u32 index=__builtin_amdgcn_workgroup_id_x()*64+__builtin_amdgcn_workitem_id_x();
    if(index>=ray_count)return;
    G struct Hit* out=hits+index;
    out->status=BAD_INPUT;out->steps=0;out->rejected=0;
    out->instance=0;out->blas=0;out->physical_node=INVALID;
    out->tag=rays[index].tag;out->frame=frame;
    f4 o={rays[index].origin[0],rays[index].origin[1],rays[index].origin[2],0};
    f4 d={rays[index].direction[0],rays[index].direction[1],rays[index].direction[2],0};
    float nearest=rays[index].tmax,tmin=rays[index].tmin;
    if(!scene||(scene&255)||!max_steps||max_steps>65536||
       !finite(nearest)||!finite(tmin)||tmin<0||nearest<=tmin||
       !finite(o.x)||!finite(o.y)||!finite(o.z)||
       !finite(d.x)||!finite(d.y)||!finite(d.z)||!(d.x||d.y||d.z))return;
    out->status=UNSUPPORTED;
    if(rq(scene)!=0x4c4856425f525350ul || (rd(scene+0x18)&0x40000))return;
    u32 scene_size=rd(scene+0x10),instances=rd(scene+0x70);
    u64 instance_offset=rq(scene+0x30);
    if(scene_size<256||instance_offset<256||!span(instance_offset,(u64)instances*128,scene_size)){
        out->status=BOUNDS;return;
    }
    G u32* ts=stacks+(u64)index*STACK*2;
    G u32* bs=ts+STACK;
    u32 tt=1,steps=0,rejected=0;
    ts[0]=37;
    u64 best_i=0,best_b=0;u32 best_node=INVALID,best_meta=0,best_index=0;
    u4 best_raw={0,0,0,0};
    u4 td=desc(scene,1);
    while(tt) {
        if(++steps>max_steps){out->status=STEP_LIMIT;goto finish;}
        u32 node=ts[--tt],kind=node&7;
        if(kind>=4&&kind<=6) {
            if(!box_valid(node,scene_size)){out->status=BOUNDS;goto finish;}
            u4 children=intersect(node,nearest,o,d,td);
            if(!push4(ts,&tt,children)){out->status=OVERFLOW;goto finish;}
            continue;
        }
        if(kind==7){out->status=UNSUPPORTED;goto finish;}
        u32 ii=node>>3;
        if(ii>=instances){out->status=BOUNDS;goto finish;}
        u64 ip=scene+instance_offset+(u64)ii*128;
        if(!(rd(ip+0x3c)&0xd8000000u))continue;
        u64 bp=(rq(ip+0x30)&0x3ffffffffffffful)<<3;
        if(!bp||(bp&255)||rq(bp)!=0x4c4856425f525350ul){out->status=UNSUPPORTED;goto finish;}
        u32 size=rd(bp+0x10),pair_count=rd(bp+0x60),flags=rd(ip+0x34);
        if(size<256){out->status=BOUNDS;goto finish;}
        u32 pair_begin=rd(bp+0x8c),leaf_begin=rd(bp+0x7c),leaf_count=rd(bp+0x68);
        f4 lo=transform(ip,o,1),ld=transform(ip,d,0);
        if(!finite(lo.x)||!finite(lo.y)||!finite(lo.z)||!finite(ld.x)||
           !finite(ld.y)||!finite(ld.z)||!(ld.x||ld.y||ld.z)){
            out->status=UNSUPPORTED;goto finish;
        }
        u4 bd=desc(bp,0);
        u32 bt=1;bs[0]=rd(ip+0x38);
        while(bt) {
            if(++steps>max_steps){out->status=STEP_LIMIT;goto finish;}
            u32 logical=bs[--bt];
            if((logical&7)>3) {
                if(!box_valid(logical,size)){out->status=BOUNDS;goto finish;}
                u4 children=intersect(logical,nearest,lo,ld,bd);
                if(!push4(bs,&bt,children)){out->status=OVERFLOW;goto finish;}
                continue;
            }
            u32 pair=logical>>3;
            for(;;++pair) {
                if(++steps>max_steps){out->status=STEP_LIMIT;goto finish;}
                if(pair<pair_begin||pair>=pair_count||!span((u64)pair*8,8,size)){out->status=BOUNDS;goto finish;}
                u32 physical=rd(bp+(u64)pair*8),meta=rd(bp+(u64)pair*8+4);
                u64 leaf=(u64)(physical&~7u)<<3;
                if((physical&7)>3||(physical>>3)<leaf_begin||
                   (u64)(physical>>3)-leaf_begin>=leaf_count||!span(leaf,64,size)){
                    out->status=BOUNDS;goto finish;
                }
                u4 raw=intersect(physical,nearest,lo,ld,bd);
                float num=asf(raw.x),den=asf(raw.y),t=num/den;
                int accept=finite(num)&&finite(den)&&finite(t)&&den!=0&&t>=tmin&&t<=nearest;
                if(!(flags&0x1000000u)&&((raw.x>>31)!=((flags>>25)&1)))accept=0;
                if(accept && !(!(flags&0x800000u)&&((flags&0x400000u)||(meta&0x40000000u)))) {
                    u32 mi=(physical>>3)-rd(bp+0x7c);
                    u32 mo=rd(bp+0x28)+mi*4;
                    if(!span(mo,4,size)){out->status=BOUNDS;goto finish;}
                    u32 offset=(rd(bp+mo)+rd(ip+0x78))*0x74;
                    if(!filter||!span(offset,4,filter_bytes)){out->status=FILTER_MISSING;goto finish;}
                    if(rd(filter+offset)&0x3da00u)accept=0;
                }
                if(accept){nearest=t;best_i=ip;best_b=bp;best_node=physical;
                    best_meta=meta;best_index=ii;best_raw=raw;}
                else ++rejected;
                if(meta&0x80000000u)break;
            }
        }
    }
    out->status=best_i?HIT:MISS;
    if(best_i) {
        u64 leaf=best_b+((u64)(best_node&~7u)<<3);
        u32 mi=(best_node>>3)-rd(best_b+0x7c);
        u64 mo=rq(best_b+0x28)+(u64)mi*4;
        if(!span(mo,4,rd(best_b+0x10))){out->status=BOUNDS;goto finish;}
        out->instance=best_i;out->blas=best_b;out->physical_node=best_node;
        out->metadata=best_meta;out->instance_index=best_index;out->geometry=rd(best_b+mo);
        out->t=nearest;out->numerator=asf(best_raw.x);out->denominator=asf(best_raw.y);
        out->bary_i=asf(best_raw.z);out->bary_j=asf(best_raw.w);
        for(u32 j=0;j<16;++j)out->leaf[j]=rd(leaf+j*4);
        for(u32 j=0;j<12;++j){out->world_to_local[j]=rf(best_i+j*4);out->local_to_world[j]=rf(best_i+0x40+j*4);}
    }
finish:
    out->steps=steps;out->rejected=rejected;
}
