// A flat nonzero border catches unclamped reads returning zero. The
// high-contrast interior ensures the stencil must also detect real edges.
RWTexture2D<uint> scene_pixels : register(u0);
cbuffer SceneParams : register(b0) { uint width; uint height; };
[numthreads(16, 8, 1)]
void main(uint3 dispatch_id : SV_DispatchThreadID) {
    uint2 p = dispatch_id.xy;
    if (p.x >= width || p.y >= height) return;
    uint g = p.x == 2 && p.y >= 1 && p.y <= 2 ? 30u : 160u;
    scene_pixels[p] = 0xff000000u | g | (g << 8u) | (g << 16u);
}
