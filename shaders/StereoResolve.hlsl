Texture2D<float4> mono : register(t0);
Texture2D<uint> lowerTap : register(t1);
Texture2D<uint> upperTap : register(t2);
RWTexture2D<float4> pair : register(u0);
cbuffer Params : register(b0) { uint width,height,radius,packed; };

uint layer(uint key) { return key>>22; }
float coverage(uint key) { return ((key>>14)&255)/255.0; }
float4 color(uint key,uint y) { return mono[uint2(key&16383,y)]; }

uint farSample(uint2 p) {
    uint a=lowerTap[p], b=upperTap[p];
    return a && b ? min(a,b) : max(a,b);
}
float4 background(uint2 p,uint fallback,uint frontLayer) {
    uint x=p.x%width, left=0, right=0, dl=0, dr=0;
    for (uint d=1;d<=radius && !(left && right);++d) {
        if (d<=x && !left) {
            uint key=farSample(p-uint2(d,0));
            if (key && layer(key)<frontLayer) { left=key; dl=d; }
        }
        if (x+d<width && !right) {
            uint key=farSample(p+uint2(d,0));
            if (key && layer(key)<frontLayer) { right=key; dr=d; }
        }
    }
    if (left && right) {
        float4 a=color(left,p.y), b=color(right,p.y);
        float depthDelta=(int(layer(left))-int(layer(right)))/1022.0;
        float spatial=float(dl)/(dl+dr);
        float separate=smoothstep(0.015,0.06,abs(depthDelta));
        return lerp(a,b,lerp(spatial,float(depthDelta>0),separate));
    }
    return color(left ? left : (right ? right : fallback),p.y);
}
float4 resolveAt(uint2 p) {
    uint a=lowerTap[p], b=upperTap[p];
    if (a && b) {
        uint front=max(a,b), back=min(a,b);
        float wf=coverage(front), wb=coverage(back);
        float separate=smoothstep(15,60,float(layer(front)-layer(back)));
        return lerp(color(back,p.y),color(front,p.y),lerp(wf/(wf+wb),wf,separate));
    } else if (a || b) {
        uint key=max(a,b);
        float4 c=color(key,p.y);
        // In a stretched surface, a lone tap still reconstructs that surface.
        // Blend its partial footprint only against clearly farther evidence.
        if (coverage(key)<0.995 && layer(key)>32 &&
            ((p.x%width>0 && !farSample(p-uint2(1,0))) ||
             (p.x%width+1<width && !farSample(p+uint2(1,0)))))
            c=lerp(background(p,key,layer(key)-32),c,coverage(key));
        return c;
    } else {
        return background(p,p.x%width,1024);
    }
}

[numthreads(8,8,1)]
void main(uint2 p : SV_DispatchThreadID) {
    if (p.y>=height || p.x>=(packed ? width : 2*width)) return;
    if (!packed) { pair[p]=resolveAt(p); return; }
    // Downsample each eye directly into the FG input. Never read across the seam.
    uint boundary=width/2;
    bool right=p.x>=boundary;
    uint start=right?boundary:0, extent=right?width-boundary:boundary;
    float src=clamp((p.x-start+0.5)*width/extent-0.5,0.0,float(width-1));
    uint lo=(uint)floor(src), hi=min(lo+1,width-1), offset=right?width:0;
    pair[p]=lerp(resolveAt(uint2(offset+lo,p.y)),resolveAt(uint2(offset+hi,p.y)),frac(src));
}
