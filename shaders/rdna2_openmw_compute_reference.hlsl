// Independent equivalent of upstream core/ripples_simulate.comp.
Texture2D<float4> ImageIn : register(t0);
RWTexture2D<float4> ImageOut : register(u0);
float4 readState(int2 p) {
    uint w,h;
    ImageIn.GetDimensions(w,h);
    if(any(p<0) || any(p>=int2(w,h))) return 0;
    return ImageIn.Load(int3(p,0));
}
[numthreads(16,16,1)]
void compute_reference(uint3 dispatch : SV_DispatchThreadID) {
    const int2 p=int2(dispatch.xy);
    const float4 n=float4(readState(p+int2(1,0)).r,readState(p-int2(1,0)).r,
                          readState(p+int2(0,1)).r,readState(p-int2(0,1)).r);
    const float4 n2=float4(readState(p+int2(2,0)).r,readState(p-int2(2,0)).r,
                           readState(p+int2(0,2)).r,readState(p-int2(0,2)).r);
    const float2 prev=readState(p).rg;
    const float next=.28*(n.x+n.y+n.z+n.w)+.8*prev.x-.96*prev.y;
    ImageOut[p]=float4(next,prev.x,2*(n.xz-n.yw)+.5*(n2.xz-n2.yw));
}
