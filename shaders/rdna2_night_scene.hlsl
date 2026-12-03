// Original pixel-art scene for the WARP-only post-process demo.
// The scene pass is native HLSL; only the separate colour pass is translated.
#if RDNA2_TEXTURE_TARGET
RWTexture2D<uint> scene_pixels : register(u0);
cbuffer SceneParams : register(b0) { uint width; uint height; };
#else
RWByteAddressBuffer scene_pixels : register(u0);
cbuffer SceneParams : register(b0) { uint pixel_count; uint width; };
#endif

uint3 rgb(uint hex_rgb) {
    return uint3((hex_rgb >> 16) & 255u, (hex_rgb >> 8) & 255u, hex_rgb & 255u);
}

bool box(int2 p, int4 r) {
    return all(p >= r.xy) && all(p < r.zw);
}

uint hash_xy(uint x, uint y) {
    uint n = x * 1597334677u ^ y * 3812015801u;
    return (n ^ (n >> 15)) * 2246822519u;
}

int saw_ridge(int x, int period) {
    return abs((x % period) - period / 2);
}

uint3 draw_scene(int2 p) {
    int x = p.x, y = p.y;
    uint band = uint(min(y, 108) / 4) * 4u;
    uint3 col = (rgb(0xE56C76) * (108u - band) + rgb(0xFEC57A) * band) / 108u;
    int2 sun = p - int2(221, 59);
    int radius = dot(sun, sun);
    if (radius < 36 * 36) col = rgb(0xF9AC76);
    if (radius < 29 * 29) col = (y > 61 && (y % 7) < 2) ? rgb(0xF9A163) : rgb(0xFFE2A0);

    // High haze and two layers of jagged mesas.
    if (y == 32 && ((x > 12 && x < 97) || (x > 247 && x < 304))) col = rgb(0xF59187);
    if (y == 44 && x > 38 && x < 147) col = rgb(0xF59886);
    int mesa = 91 - saw_ridge(x + 18, 83) / 2 - saw_ridge(x + 3, 29) / 3;
    if (y > mesa) col = y < mesa + 3 ? rgb(0xB66670) : rgb(0x955572);
    int ridge = 106 - saw_ridge(x + 32, 113) / 3 - saw_ridge(x + 71, 37) / 3;
    if (y > ridge) col = y < ridge + 2 ? rgb(0x9E6173) : rgb(0x744E66);

    // A compact settlement: steel shells, roofs, and lit window strips.
    const int4 buildings[7] = {
        int4(22, 107, 47, 127), int4(39, 93, 73, 127), int4(65, 103, 93, 127),
        int4(96, 97, 121, 127), int4(124, 107, 139, 127),
        int4(174, 102, 193, 128), int4(191, 110, 211, 128)
    };
    [unroll] for (int j = 0; j < 7; ++j) {
        int4 r = buildings[j];
        if (box(p, r)) {
            int dx = x - r.x, dy = y - r.y;
            col = rgb(dx < 3 ? 0xAD6C75 : 0x523C5B);
            if (dy < 3) col = rgb(0xC08272);
            if (dy >= 7 && dy < 16 && (dy % 5) < 2 && dx > 4 && (dx % 6) < 3)
                col = rgb(((j + dx) % 4) == 0 ? 0x70D5CC : 0xFFD08B);
        }
    }
    if (box(p, int4(54, 80, 57, 94)) || box(p, int4(49, 85, 63, 87)) ||
        box(p, int4(105, 86, 107, 101))) col = rgb(0x58425D);
    if (box(p, int4(53, 79, 58, 81)) || box(p, int4(104, 85, 108, 87)))
        col = rgb(0xFFE2A1);
    if (box(p, int4(71, 105, 89, 107))) col = rgb(0x75F3DB);

    if (y >= 127) {
        int depth = y - 127;
        uint grain = (hash_xy(uint(x / 2), uint(y)) >> 28) & 7u;
        col = rgb(0xA9645B) + uint3(grain, grain, grain);
        if ((y & 7) == 1) col = rgb(0x9D5B59);
        int middle = 155 + depth * 2;
        int offset = abs(x - middle);
        int half_road = 6 + depth * 5 / 4;
        if (offset <= half_road + 3) {
            col = rgb(offset <= half_road ? 0x493951 : 0xCEA173);
            if (offset <= 1 + depth / 25 && (depth % 14) < 7)
                col = rgb(0xF7B57C);
            if (offset == half_road - 2 && depth > 4)
                col = rgb(0x846174);
        } else if (grain > 4u && x % 13 < 2) {
            col = rgb(0x744D54);
        }
    }

    // Right-hand lookout and the foreground courier buggy.
    if (box(p, int4(282, 91, 285, 157)) || box(p, int4(272, 95, 298, 98)))
        col = rgb(0x41354D);
    if (box(p, int4(271, 98, 297, 101))) col = rgb(0x9DF7DF);
    if (box(p, int4(273, 101, 295, 103))) col = rgb(0x78B7BA);
    if (box(p, int4(21, 163, 107, 169))) col = rgb(0x794950);
    if (box(p, int4(26, 148, 103, 160))) col = rgb(0x413449);
    if (box(p, int4(28, 146, 98, 153))) col = rgb(0xC96362);
    if (box(p, int4(44, 137, 77, 147))) col = rgb(0x794858);
    if (box(p, int4(48, 139, 73, 145))) col = rgb(0xA1E2D9);
    if (box(p, int4(63, 139, 66, 145))) col = rgb(0x4D4B63);
    if (box(p, int4(34, 154, 49, 167)) || box(p, int4(79, 154, 94, 167)))
        col = rgb(0x312A3C);
    if (box(p, int4(39, 158, 44, 163)) || box(p, int4(84, 158, 89, 163)))
        col = rgb(0x786175);
    if (box(p, int4(96, 149, 103, 152))) col = rgb(0xFFE8B0);
    if (box(p, int4(25, 149, 32, 152))) col = rgb(0xFF766E);
    return col;
}

uint pack_rgb(uint3 c) {
    return c.r | (c.g << 8u) | (c.b << 16u) | 0xFF000000u;
}

#if RDNA2_TEXTURE_TARGET
[numthreads(16, 8, 1)]
void main(uint3 dispatch_id : SV_DispatchThreadID) {
    uint2 pixel = dispatch_id.xy;
    if (pixel.x >= width || pixel.y >= height) return;
    scene_pixels[pixel] = pack_rgb(draw_scene(int2(pixel)));
}
#else
[numthreads(128, 1, 1)]
void main(uint3 dispatch_id : SV_DispatchThreadID) {
    uint i = dispatch_id.x;
    if (i >= pixel_count) return;
    scene_pixels.Store(i * 4u, pack_rgb(draw_scene(int2(i % width, i / width))));
}
#endif
