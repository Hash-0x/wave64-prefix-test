// Independent equivalent of upstream compatibility/ripples_simulate.frag.
Texture2D<float4> state : register(t0);
SamplerState linearClamp : register(s0);
float4 ripples_reference(float4 p : SV_Position) : SV_Target {
    const float2 uv = p.xy / 128.0;
    const float d = 1.0/128.0;
    float4 n, n2;
    n.x = state.Sample(linearClamp,uv+float2(d,0)).r;
    n.y = state.Sample(linearClamp,uv-float2(d,0)).r;
    n.z = state.Sample(linearClamp,uv+float2(0,d)).r;
    n.w = state.Sample(linearClamp,uv-float2(0,d)).r;
    n2.x = state.Sample(linearClamp,uv+float2(d*1.5,0)).r;
    n2.y = state.Sample(linearClamp,uv-float2(d*1.5,0)).r;
    n2.z = state.Sample(linearClamp,uv+float2(0,d*1.5)).r;
    n2.w = state.Sample(linearClamp,uv-float2(0,d*1.5)).r;
    const float2 prev = state.Sample(linearClamp,uv).rg;
    const float next = .28*(n.x+n.y+n.z+n.w) + .80*prev.x - .96*prev.y;
    return float4(next,prev.x,2*(n.xz-n.yw)+.5*(n2.xz-n2.yw));
}
