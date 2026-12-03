cbuffer SceneSize : register(b0) { uint width; uint height; };

struct MeshVertex { float3 world : POSITION; float3 normal : NORMAL; float3 color : COLOR0; };
struct MeshPixel {
    float4 position : SV_Position;
    float3 world : TEXCOORD0;
    float3 normal : NORMAL;
    float3 color : COLOR0;
};

static const float3 eye = float3(7.2, 4.2, -11.2);
static const float3 target = float3(0.1, 1.15, 2.4);

uint pack_color(float3 color) {
    uint3 c = uint3(round(saturate(color) * 255.0));
    return c.r | (c.g << 8u) | (c.b << 16u) | 0xff000000u;
}

MeshPixel mesh_vs(MeshVertex v) {
    float3 ahead = normalize(target - eye);
    float3 right = normalize(cross(float3(0, 1, 0), ahead));
    float3 up = cross(ahead, right);
    float3 d = v.world - eye;
    float z = dot(d, ahead);
    float focal = 2.22;
    MeshPixel o;
    o.position = float4(dot(d, right) * focal * (float(height) / width),
                        dot(d, up) * focal, (z - 0.15) * (140.0 / 139.85), z);
    o.world = v.world;
    o.normal = v.normal;
    o.color = v.color;
    return o;
}

uint mesh_ps(MeshPixel p) : SV_Target {
    const float3 light = normalize(float3(-0.5, 0.85, -0.65));
    float lambert = saturate(dot(normalize(p.normal), light));
    float3 color = p.color * (0.57 + 0.46 * lambert);
    if (p.world.y < 0.012 && p.normal.y > 0.8) {
        float grain = frac(sin(dot(floor(p.world.xz * 16.0), float2(37.13, 71.19))) * 981.17);
        color *= 0.94 + grain * 0.09;
    }
    float haze = saturate((length(p.world - eye) - 25.0) / 85.0);
    return pack_color(lerp(color, float3(0.66, 0.39, 0.49), haze * 0.7));
}

// A background triangle is drawn first; the geometry pass then uses D32 depth.
float4 sky_vs(uint vertex : SV_VertexID) : SV_Position {
    float2 xy = vertex == 0 ? float2(-1, -1) : (vertex == 1 ? float2(-1, 3) : float2(3, -1));
    return float4(xy, 0.99999, 1);
}

uint sky_ps(float4 pos : SV_Position) : SV_Target {
    float2 uv = pos.xy / float2(width, height);
    float3 top = float3(0.44, 0.37, 0.61);
    float3 middle = float3(0.93, 0.48, 0.57);
    float3 horizon = float3(0.99, 0.73, 0.49);
    float3 sky = lerp(top, middle, saturate(uv.y * 2.3));
    sky = lerp(sky, horizon, saturate((uv.y - 0.23) * 2.6));
    float2 s = (uv - float2(0.72, 0.235)) * float2(float(width) / height, 1.0);
    float d = length(s);
    sky = lerp(sky, float3(1.0, 0.68, 0.50), (1.0 - smoothstep(0.085, 0.18, d)) * 0.42);
    if (d < 0.074) sky = lerp(float3(1.0, 0.72, 0.46), float3(1.0, 0.91, 0.67), saturate((0.3 - uv.y) * 8));
    float cloud = abs(uv.y - (0.24 + 0.027 * sin(uv.x * 14.0)));
    if (cloud < 0.004 && uv.x < 0.55) sky = lerp(sky, horizon, 0.36);
    return pack_color(sky);
}
