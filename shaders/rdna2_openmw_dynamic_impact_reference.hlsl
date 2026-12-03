// Independent equivalent of upstream compatibility/ripples_blobber.frag.
Texture2D<float4> ImageIn : register(t0);
SamplerState SourceSampler : register(s0);
cbuffer Inputs : register(b0) { float4 positions[3]; int positionCount; float time; float2 offset; };
float4 impact_dynamic_reference(float4 p : SV_Position) : SV_Target {
    float4 color = ImageIn.Sample(SourceSampler,(p.xy+offset)/128.0);
    float wave = 1.0 + .055*sin(16.0*time) + .065*sin(12.87645*time);
    [loop] for (int i=0;i<clamp(positionCount,0,3);++i) {
        float3 pos=positions[i].xyz;
        float d=saturate(.2*abs(length(pos.xy+offset-p.xy)/(wave*pos.z)-1)+.8);
        color.rg=lerp(float2(-1,-1),color.rg,d);
    }
    return color;
}
