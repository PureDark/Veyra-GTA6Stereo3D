// Recover a pinhole camera from MoGe's scaled affine points. A group fits one frame.
Buffer<float> geometry : register(t0);
Buffer<float> sceneCut : register(t1);
RWBuffer<float> calibration : register(u0); // Z translation in meters, tan(horizontal FOV / 2)
cbuffer Params : register(b0) { float manualTanHalfFov,aspect; uint estimateFov,resetHistory; };
groupshared float4 scratch[256];
groupshared float shift;
groupshared float tanHalf;
groupshared float previousTan;

float4 groupSum(uint lane,float4 value) {
    scratch[lane]=value;
    GroupMemoryBarrierWithGroupSync();
    for(uint step=128;step;step>>=1) {
        if(lane<step) scratch[lane]+=scratch[lane+step];
        GroupMemoryBarrierWithGroupSync();
    }
    float4 result=scratch[0];
    GroupMemoryBarrierWithGroupSync();
    return result;
}

bool samplePoint(uint j,out float2 uv,out float3 xyz) {
    uint2 p=uint2((float2(j%64,j/64)+0.5)*float2(392,224)/float2(64,32));
    uint k=7*(p.y*392+p.x);
    uv=((p+0.5)/float2(392,224)*2-1)*float2(1,1/aspect);
    xyz=float3(geometry[k],geometry[k+1],geometry[k+2]);
    return geometry[k+6]>0.5 && all(isfinite(xyz));
}

[numthreads(256,1,1)]
void main(uint lane : SV_GroupIndex) {
    if(lane==0) {
        bool history=!resetHistory && sceneCut[0]==0;
        previousTan=history ? calibration[1] : 1.0;
        tanHalf=estimateFov ? previousTan : manualTanHalfFov;
        shift=0;
    }
    GroupMemoryBarrierWithGroupSync();
    if(estimateFov) {
        // xy = uv * (t * z + intercept), t = tan(horizontal FOV / 2).
        // Multiple depths distinguish the focal length from a translation along Z.
        // Refine the algebraic fit with weights based on image-plane residuals.
        for(uint iteration=0;iteration<2;++iteration) {
            float4 moments=0;
            float2 crossMoment=0;
            for(uint j=lane;j<2048;j+=256) {
                float2 uv; float3 xyz;
                if(!samplePoint(j,uv,xyz)) continue;
                float z=xyz.z, corrected=z+shift;
                float weight=rcp(1+abs(z));
                if(iteration) {
                    if(corrected<=0.01) continue;
                    weight=rcp(max(0.1,corrected));
                }
                weight*=weight;
                if(iteration)
                    weight/=1+20*length(xyz.xy/(corrected*tanHalf)-uv);
                float a=weight*dot(uv,uv), b=weight*dot(uv,xyz.xy);
                moments+=float4(a,a*z,a*z*z,b);
                crossMoment+=float2(b*z,1);
            }
            float4 sums=groupSum(lane,moments);
            float2 crossSum=groupSum(lane,float4(crossMoment,0,0)).xy;
            if(lane==0) {
                tanHalf=previousTan;
                if(crossSum.y>=32 && sums.x>1e-8) {
                    float meanZ=sums.y/sums.x;
                    float variance=(sums.z-sums.y*meanZ)/sums.x;
                    if(variance>max(1e-4,1e-4*sums.z/sums.x)) {
                        float t=(crossSum.x-sums.w*meanZ)/(variance*sums.x);
                        // A nearly planar cloud trades focal length against Z shift.
                        // Compare the depth spread to the recovered camera-space
                        // distance, which is independent of MoGe's raw Z origin.
                        if(isfinite(t) && t>0) {
                            float distance=sums.w/(sums.x*t);
                            if(distance>0 && variance>0.0025*distance*distance)
                                tanHalf=clamp(t,0.26794919,3.73205081); // 30 to 150 degrees
                        }
                    }
                    shift=sums.w/(sums.x*tanHalf)-meanZ;
                }
            }
            GroupMemoryBarrierWithGroupSync();
        }
        if(lane==0 && !resetHistory && sceneCut[0]==0)
            tanHalf=lerp(previousTan,tanHalf,0.25);
        GroupMemoryBarrierWithGroupSync();
    }

    // Refit the translation at the actual (smoothed or manually fixed) FOV.
    for(uint iteration=0;iteration<2;++iteration) {
        float2 sum=0;
        for(uint j=lane;j<2048;j+=256) {
            float2 uv; float3 xyz;
            if(!samplePoint(j,uv,xyz)) continue;
            float2 ray=uv*tanHalf;
            float2 residual=xyz.xy-ray*xyz.z;
            float weight=1;
            if(iteration) weight=rcp(1+length(residual-ray*shift)/max(0.03,0.05*abs(xyz.z+shift)));
            sum+=weight*float2(dot(ray,residual),dot(ray,ray));
        }
        float2 total=groupSum(lane,float4(sum,0,0)).xy;
        if(lane==0) shift=total.x/max(total.y,1e-6);
        GroupMemoryBarrierWithGroupSync();
    }
    if(lane==0) {
        calibration[0]=shift;
        calibration[1]=tanHalf;
    }
}
