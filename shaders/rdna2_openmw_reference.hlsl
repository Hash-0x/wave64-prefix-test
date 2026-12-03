// Independent equivalent of upstream OpenMW's dielectric Fresnel for the fixture.
float4 openmw_reference(float4 p : SV_Position) : SV_Target {
    const float c = abs(p.x / 256.0);
    const float eta = .65 + (p.y / 128.0) * .85;
    float g = eta * eta - 1 + c * c;
    float f = 1;
    if (g > 0) {
        g = sqrt(g);
        const float a = (g - c) / (g + c);
        const float b = (c * (g + c) - 1) / (c * (g - c) + 1);
        f = .5 * a * a * (1 + b * b);
    }
    f = saturate(f);
    return float4(lerp(float3(.12,.32,.26), float3(.78,.84,.95),f),f);
}
