// Validation adapter. The original vkQuake fragment source is kept separately.
// Pass the colour and clip w that basic.vert would provide to the fog shader.
cbuffer Camera : register(b1) { float4 rows[4]; };
cbuffer QuakeFog : register(b2) { float3 fog_color; float fog_density; };

struct Vertex { float3 p : POSITION; float3 color : COLOR0; };
struct Pixel { float4 position : SV_Position; float4 color : COLOR0; float fog : TEXCOORD0; };

Pixel quake_probe_vs(Vertex input) {
    Pixel p;
    const float4 world = float4(input.p, 1.0f);
    p.position = float4(dot(rows[0], world), dot(rows[1], world),
                        dot(rows[2], world), dot(rows[3], world));
    p.color = float4(input.color, 0.88f);
    p.fog = p.position.w;
    return p;
}

float4 quake_fog_reference(Pixel input) : SV_Target0 {
    const float distance = input.fog * fog_density;
    const float amount = saturate(exp(-(distance * distance)));
    return float4(lerp(fog_color, input.color.rgb, amount), input.color.a);
}
