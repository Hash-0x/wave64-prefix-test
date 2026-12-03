// Independent equivalent of upstream compatibility/ripples_blobber.frag.
// Same restricted fixture: one impact, 128x128, time=0, offset=0.
Texture2D<float4> ImageIn : register(t0);
SamplerState SourceSampler : register(s0);
float4 impact_reference(float4 p : SV_Position) : SV_Target {
    float4 color = ImageIn.Sample(SourceSampler,p.xy/128.0);
    float d = saturate(.2 * abs(length(float2(54,72) - p.xy)/4.0 - 1) + .8);
    color.rg = lerp(float2(-1,-1), color.rg, d);
    return color;
}
