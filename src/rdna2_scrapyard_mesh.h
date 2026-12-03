#pragma once

// Original procedural low-poly mesh; no external assets.
struct Vec3 {
    float x, y, z;
    Vec3 operator+(Vec3 b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec3 operator-(Vec3 b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};

Vec3 Cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Vec3 Unit(Vec3 a) {
    const float length = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
    return length > 0.00001f ? a * (1.0f / length) : Vec3{0, 1, 0};
}

Vec3 Color(uint32_t rgb) {
    return {float((rgb >> 16) & 255u) / 255.0f, float((rgb >> 8) & 255u) / 255.0f,
            float(rgb & 255u) / 255.0f};
}

struct MeshVertex { Vec3 position, normal, color; };

struct Mesh {
    std::vector<MeshVertex> vertices;

    void Tri(Vec3 a, Vec3 b, Vec3 c, uint32_t rgb) {
        const auto n = Unit(Cross(b - a, c - a));
        const auto col = Color(rgb);
        vertices.push_back({a, n, col});
        vertices.push_back({b, n, col});
        vertices.push_back({c, n, col});
    }

    void Quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, uint32_t rgb) {
        Tri(a, b, c, rgb);
        Tri(a, c, d, rgb);
    }

    void Solid(const Vec3 (&p)[8], uint32_t rgb) {
        Quad(p[0], p[3], p[2], p[1], rgb);
        Quad(p[4], p[5], p[6], p[7], rgb);
        Quad(p[0], p[4], p[7], p[3], rgb);
        Quad(p[1], p[2], p[6], p[5], rgb);
        Quad(p[3], p[7], p[6], p[2], rgb);
        Quad(p[0], p[1], p[5], p[4], rgb);
    }

    void Wedge(Vec3 a, Vec3 b, float rearTop, uint32_t rgb) {
        const Vec3 points[] = {
            {a.x,a.y,a.z}, {b.x,a.y,a.z}, {b.x,b.y,a.z}, {a.x,b.y,a.z},
            {a.x,a.y,b.z}, {b.x,a.y,b.z}, {b.x,rearTop,b.z}, {a.x,rearTop,b.z}
        };
        Solid(points, rgb);
    }

    void Box(Vec3 a, Vec3 b, uint32_t rgb) { Wedge(a, b, b.y, rgb); }

    void Beam(Vec3 a, Vec3 b, float radius, uint32_t rgb) {
        const Vec3 direction = Unit(b - a);
        const Vec3 guide = std::abs(direction.y) > 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        const Vec3 u = Unit(Cross(guide, direction)) * radius;
        const Vec3 v = Cross(direction, u);
        const Vec3 p[] = {a-u-v, a+u-v, a+u+v, a-u+v, b-u-v, b+u-v, b+u+v, b-u+v};
        Solid(p, rgb);
    }

    void CylinderX(Vec3 c, float radius, float halfWidth, uint32_t side, uint32_t cap, float spin = 0.0f) {
        constexpr int edges = 14;
        for (int i = 0; i < edges; ++i) {
            const float a = spin + float(i) * (6.2831853f / edges);
            const float b = spin + float(i + 1) * (6.2831853f / edges);
            const Vec3 u{0, std::cos(a) * radius, std::sin(a) * radius};
            const Vec3 v{0, std::cos(b) * radius, std::sin(b) * radius};
            const Vec3 l = c + Vec3{-halfWidth, 0, 0}, r = c + Vec3{halfWidth, 0, 0};
            Quad(l+u, l+v, r+v, r+u, (i & 1) ? side : side + 0x080808u);
            Tri(l, l+v, l+u, cap);
            Tri(r, r+u, r+v, cap);
        }
    }

    void Rock(Vec3 c, float sx, float height, float sz, uint32_t rgb) {
        const Vec3 a{c.x-sx,0.01f,c.z-sz}, b{c.x+sx,0.01f,c.z-sz};
        const Vec3 d{c.x-sx,0.01f,c.z+sz}, e{c.x+sx,0.01f,c.z+sz};
        const Vec3 peak{c.x-sx*0.28f,height,c.z+sz*0.18f};
        Tri(a, peak, b, rgb);
        Tri(b, peak, e, rgb);
        Tri(e, peak, d, rgb);
        Tri(d, peak, a, rgb);
    }
};

Mesh MakeScrapyard(float travel = 0.0f) {
    Mesh m;
    const auto plane = [&](float x0, float z0, float x1, float z1, float y, uint32_t color) {
        m.Quad({x0,y,z0},{x0,y,z1},{x1,y,z1},{x1,y,z0},color);
    };
    plane(-60, -35, 60, 110, 0, 0xbd7664);
    plane(-0.15f,-25,2.52f,30,0.008f,0x76565d);
    plane(-0.22f,-25,-0.15f,30,0.011f,0xd19b79);
    plane(2.52f,-25,2.59f,30,0.011f,0xd19b79);
    for (int z = -16; z < 22; z += 3)
        plane(1.13f,float(z),1.25f,float(z)+1.4f,0.012f,0xe9b884);

    for (int i = 0; i < 15; ++i) {
        const float x = float(i * 7 - 49);
        m.Rock({x,0,31.0f+float(i%3)*3.0f}, 6.0f+float(i%2), 3.0f+float((i*7)%7+i%4), 5, 0x98647a);
        m.Rock({x-2.0f,0,43.0f+float(i%4)}, 7, 5.0f+float((i*5)%9), 6, 0xa17388);
    }
    for (int i = 0; i < 21; ++i) {
        const float x = (i & 1 ? -1.0f : 1.0f) * (4.0f + float((i*13)%21)*0.39f);
        const float z = float((i*7)%29) * 0.67f - 6.0f;
        m.Rock({x,0,z}, 0.2f+float(i%3)*0.14f, 0.17f+float(i%5)*0.12f, 0.22f+float(i%4)*0.1f, 0x9b665e);
    }

    // Buggy: a sloped bonnet, tubular cage, side panels, wheels and exposed frame.
    const Vec3 buggy{-2.15f, 0, -2.35f + travel};
    const auto b = [&](Vec3 a, Vec3 d, uint32_t c) { m.Box(a+buggy,d+buggy,c); };
    const auto strut = [&](Vec3 a, Vec3 d, uint32_t c) { m.Beam(a+buggy,d+buggy,0.055f,c); };
    plane(-3.56f,-4.23f+travel,-0.72f,-0.42f+travel,0.013f,0x70464c);
    b({-.96f,.37f,-1.50f},{.96f,.66f,1.56f},0x493a48);
    m.Wedge(Vec3{-.88f,.58f,-1.64f}+buggy, Vec3{.88f,.83f,-.41f}+buggy,1.10f,0xdc6156);
    b({-.93f,.59f,-.49f},{.93f,.98f,.90f},0xcd6157);
    b({-.96f,.63f,.78f},{.96f,1.11f,1.52f},0x914657);
    b({-.91f,.56f,-1.75f},{.91f,.69f,-1.58f},0x343243);
    b({-.50f,.71f,-1.665f},{.50f,.825f,-1.636f},0x543d48);
    b({-.83f,.72f,-1.70f},{-.54f,.85f,-1.634f},0xc5fff2);
    b({.54f,.72f,-1.70f},{.83f,.85f,-1.634f},0xc5fff2);
    b({-.64f,.88f,-1.26f},{-.42f,.96f,-1.06f},0xf0b27a);
    b({.42f,.88f,-1.26f},{.64f,.96f,-1.06f},0xf0b27a);
    for (const float x : {-.74f,.74f}) {
        strut({x,.92f,-.55f},{x,1.74f,-.08f},0x453747);
        strut({x,1.74f,-.08f},{x,1.74f,.80f},0x453747);
        strut({x,1.74f,.80f},{x,1.00f,1.25f},0x453747);
        strut({x,1.36f,.55f},{x,1.03f,-.42f},0x625063);
    }
    strut({-.77f,1.73f,-.07f},{.77f,1.73f,-.07f},0x574759);
    m.Quad(buggy+Vec3{-.67f,1.08f,-.48f},buggy+Vec3{-.67f,1.68f,-.10f},
           buggy+Vec3{.67f,1.68f,-.10f},buggy+Vec3{.67f,1.08f,-.48f},0x80b9b8);
    strut({0,1.05f,-.50f},{0,1.72f,-.09f},0x5c5363);
    b({-.79f,1.72f,-.14f},{.79f,1.79f,.84f},0xed9270);
    b({-.70f,.97f,.61f},{.70f,1.13f,1.26f},0xe17962);
    b({.57f,1.12f,.86f},{.73f,1.54f,.98f},0x775761);
    for (const float x : {-1.01f,1.01f}) for (const float z : {-1.12f,1.08f}) {
        const Vec3 center = buggy + Vec3{x,.43f,z};
        m.CylinderX(center,.42f,.20f,0x363244,0x41384c,travel / .42f);
        const Vec3 hub = center + Vec3{x > 0 ? .204f : -.204f,0,0};
        m.CylinderX(hub,.218f,.019f,0x9c6e6c,0xb58a7f);
        m.CylinderX(hub+Vec3{x > 0 ? .021f : -.021f,0,0},.081f,.012f,0x514254,0x765e6b);
    }

    // Small corrugated trade post, open awning, lit sign and scrap piles.
    plane(2.88f,1.04f,7.99f,5.63f,0.013f,0xa36560);
    m.Box({3.48f,0,2.55f},{6.80f,2.22f,4.81f},0x99717a);
    m.Box({3.37f,2.22f,2.33f},{6.91f,2.39f,5.00f},0xc08070);
    m.Box({3.47f,.23f,2.49f},{3.99f,1.77f,2.57f},0x66505e);
    m.Box({4.16f,.50f,2.48f},{6.40f,1.61f,2.55f},0x533d52);
    m.Box({4.32f,.92f,2.47f},{6.24f,1.20f,2.54f},0xa8d7bd);
    m.Box({4.15f,.67f,2.28f},{6.48f,.80f,2.66f},0xa7756d);
    for (int i = 0; i < 15; ++i) {
        const float x = 3.48f + float(i) * .22f;
        m.Wedge({x,1.79f,1.34f},{x+.216f,1.88f,2.57f},2.16f,
                i % 3 == 0 ? 0xf0b582 : 0xb86262);
    }
    for (const float x : {3.55f,6.65f}) {
        m.Beam({x,0,1.48f},{x,1.91f,1.48f},.05f,0x574a5c);
    }
    m.Box({4.05f,2.44f,2.49f},{6.36f,3.00f,2.65f},0x31535d);
    m.Box({4.08f,2.46f,2.474f},{6.33f,2.51f,2.50f},0x81f1dc);
    m.Box({4.08f,2.93f,2.474f},{6.33f,2.98f,2.50f},0x81f1dc);
    constexpr uint16_t glyphs[] = {
        0b111100111001111, 0b111100100100111, 0b110101110101101,
        0b010101111101101, 0b110101110100100
    };
    for (int letter = 0; letter < 5; ++letter) for (int bit = 0; bit < 15; ++bit) {
        if ((glyphs[letter] & (1u << (14 - bit))) == 0) continue;
        const float x = 4.33f + (float(letter) * 4.0f + float(bit % 3)) * .095f;
        const float y = 2.85f - float(bit / 3) * .069f;
        m.Box({x,y,2.466f},{x+.086f,y+.060f,2.49f},0xe2ffe4);
    }
    for (int i = 0; i < 4; ++i) {
        const float x = 6.87f + float(i%2)*.62f, z = 1.80f + float(i/2)*.55f;
        m.Box({x,0.01f,z},{x+.54f,.38f+float(i%3)*.10f,z+.50f},i%2 ? 0x6a6774 : 0xb78167);
    }
    m.Beam({7.28f,0,4.1f},{7.28f,3.54f,4.1f},.07f,0x6b5665);
    m.Beam({7.28f,3.5f,4.1f},{6.90f,3.5f,4.1f},.04f,0x6b5665);
    m.Box({6.78f,3.35f,4.00f},{7.05f,3.46f,4.21f},0xb1e5d0);
    return m;
}
