// Only the colour-domain bridge belongs to Veyra. The effects themselves are
// unmodified ReShade FX programs executed by the native runtime.
cbuffer Params : register(b0) { uint width,height,hdr,gammaEncoded; };
float3 ToGamma(float3 c) { return select(c<=0.0031308,12.92*c,1.055*pow(max(c,0),1.0/2.4)-0.055); }
float3 ToLinear(float3 c) { return select(c<=0.04045,c/12.92,pow(max((c+0.055)/1.055,0),2.4)); }
float3 Encode(float3 c) {
    c=max(c,0);
    if(hdr) { c*=80.0/203.0;c=c/(1+c); }
    else c=saturate(c);
    return gammaEncoded?ToGamma(c):c;
}
float3 Decode(float3 c) {
    if(gammaEncoded)c=ToLinear(c);
    if(hdr) { c=clamp(c,0,0.9999);c=(c/(1-c))*(203.0/80.0); }
    return c;
}
