// Independent reference for the two AMD PAL graphics probes.
cbuffer Camera : register(b1) { float4 rows[4]; };
struct Vertex { float3 position : POSITION; float3 color : COLOR0; };
struct Pixel { float4 position : SV_Position; float4 color : COLOR0; };

float Project(float3 p, float4 m) {
    precise float x = p.x * m.x;
    precise float y = p.y * m.y;
    precise float z = p.z * m.z;
    precise float total = ((x + y) + z) + m.w;
    return total;
}

Pixel reference_vs(Vertex input) {
    Pixel output;
    output.position = float4(Project(input.position, rows[0]), Project(input.position, rows[1]),
                             Project(input.position, rows[2]), Project(input.position, rows[3]));
    output.color = float4(input.color, 1.0);
    return output;
}

uint reference_ps(Pixel input) : SV_Target0 {
    precise float3 scaled = input.color.rgb * 255.0f;
    precise float3 rounded = scaled + 0.5f;
    uint3 c = uint3(rounded);
    return c.r | (c.g << 8u) | ((c.b & 65535u) << 16u) | 0xff000000u;
}
