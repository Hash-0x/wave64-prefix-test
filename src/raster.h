// Conformidad de imagen: ¿rasteriza la GPU como una referencia de CPU? Se incluye desde main.cpp
// (--raster). Sin render target: el pixel shader apunta en un búfer qué le ha llegado.
#pragma once

constexpr UINT kRasterSide  = 1024;  // estos cuatro, iguales en raster.hlsl
constexpr UINT kRasterCells = 32;
constexpr UINT kRasterMesh  = 64;
constexpr int  kSubpixels   = 1024;
constexpr UINT kRasterSeeds = 8;
constexpr double kRasterMargin = 1.0 / 256;  // error admitido al interpolar

struct RasterPixel {
    uint32_t count, prim, coverage;
    float    a, b, z, w, dbdx, dbdy;
};

struct RasterVertex {
    int    x, y;  // en 1/1024 de píxel
    double z, w, a, b;
};

// Las mismas cuentas que el vertex shader.
RasterVertex MakeRasterVertex(UINT id, UINT flags) {
    const uint32_t seed = (flags & 0xFF) << 20;
    uint32_t h;
    int x, y;
    if (flags & 0x100) {
        const UINT quad = id / 6, corner = id % 6;
        const UINT ax = quad % kRasterMesh + (corner == 1 || corner == 2 || corner == 4), ay = quad / kRasterMesh + (corner >= 2 && corner != 3);
        h = Hash(seed + ay * (kRasterMesh + 1) + ax);
        int mx = static_cast<int>(h & 8191) - 4096, my = static_cast<int>((h >> 13) & 8191) - 4096;
        if ((ax + ay) % 4 == 0) {
            mx &= ~(kSubpixels / 2 - 1);
            my &= ~(kSubpixels / 2 - 1);
        }
        x = static_cast<int>(ax) * 16 * kSubpixels + (ax == 0 || ax == kRasterMesh ? 0 : mx);
        y = static_cast<int>(ay) * 16 * kSubpixels + (ay == 0 || ay == kRasterMesh ? 0 : my);
    } else {
        const UINT cell = id / 3;
        h = Hash(seed + id);
        x = static_cast<int>(cell % kRasterCells) * 32 * kSubpixels + static_cast<int>(h & 32767);
        y = static_cast<int>(cell / kRasterCells) * 32 * kSubpixels + static_cast<int>((h >> 15) & 32767);
        if (cell % 4 == 0) {
            x &= ~(kSubpixels / 2 - 1);
            y &= ~(kSubpixels / 2 - 1);
        }
    }
    if (!(flags & 0x200)) {
        x &= ~3;
        y &= ~3;
    }
    const uint32_t g = Hash(h ^ 0x9E3779B9u), k = Hash(g);
    return {x, y, ((g >> 2) & 0xFFFF) / 65536.0, (1u << (g & 3)) / 2.0, (k & 0xFFFF) / 65536.0, (k >> 16) / 65536.0};
}

enum class Snap { Up, Even, Down };

// A 1/256 de píxel. La referencia de la especificación redondea al par, pero admite 0.6 pasos de error.
int SnapVertex(int v, Snap snap) {
    const int q = v >> 2, rest = v & 3;
    if (snap == Snap::Down) return q;
    if (rest == 2) return snap == Snap::Up ? q + 1 : q + (q & 1);
    return rest == 3 ? q + 1 : q;
}

struct RasterTriangle {
    int64_t x[3], y[3];  // en 1/256 de píxel, en sentido horario
    int64_t area;        // el doble; 0 si no se dibuja
    RasterVertex v[3];

    // Función de borde opuesta al vértice k; positiva dentro.
    int64_t Edge(int k, int64_t px, int64_t py) const {
        const int i = (k + 1) % 3, j = (k + 2) % 3;
        return (x[j] - x[i]) * (py - y[i]) - (y[j] - y[i]) * (px - x[i]);
    }
    // Regla de arriba-izquierda: un punto justo en un borde solo es del triángulo si el borde es de
    // arriba (horizontal, con el interior debajo) o de la izquierda.
    bool Covers(int64_t px, int64_t py) const {
        if (area == 0) return false;
        for (int k = 0; k < 3; ++k) {
            const int64_t e = Edge(k, px, py);
            const int i = (k + 1) % 3, j = (k + 2) % 3;
            const int64_t dx = x[j] - x[i], dy = y[j] - y[i];
            const bool topLeft = (dy == 0 && dx > 0) || dy < 0;
            if (e < 0 || (e == 0 && !topLeft)) return false;
        }
        return true;
    }
};

RasterTriangle MakeTriangle(UINT prim, UINT flags, Snap snap) {
    RasterTriangle t{};
    for (UINT k = 0; k < 3; ++k) t.v[k] = MakeRasterVertex(prim * 3 + k, flags);
    for (UINT k = 0; k < 3; ++k) {
        t.x[k] = SnapVertex(t.v[k].x, snap);
        t.y[k] = SnapVertex(t.v[k].y, snap);
    }
    t.area = t.Edge(0, t.x[0], t.y[0]);
    if (t.area < 0) {  // sin descarte de caras: da igual el sentido
        std::swap(t.x[1], t.x[2]);
        std::swap(t.y[1], t.y[2]);
        std::swap(t.v[1], t.v[2]);
        t.area = -t.area;
    }
    return t;
}

// Posiciones estándar de las muestras, en 1/16 de píxel desde el centro.
struct SamplePattern {
    UINT count;
    int  at[16][2];
};
constexpr SamplePattern kPatterns1 = {1, {{0, 0}}};
constexpr SamplePattern kPatterns4 = {4, {{-2, -6}, {6, -2}, {-6, 2}, {2, 6}}};
constexpr SamplePattern kPatterns8 = {8, {{1, -3}, {-1, 3}, {5, 1}, {-3, -5}, {-5, 5}, {-7, -1}, {3, 7}, {7, -7}}};

struct RasterStats {
    size_t pixels = 0, missing = 0, extra = 0, repeated = 0, wrongPrim = 0, wrongCoverage = 0;
    size_t notOnce = 0;                                 // píxeles que no se dibujan exactamente una vez
    double a = 0, b = 0, z = 0, w = 0, derivative = 0;  // errores máximos; el de w es relativo

    size_t Wrong() const { return missing + extra + repeated + wrongPrim + wrongCoverage; }
};

void CompareRaster(const std::vector<RasterPixel>& got, UINT flags, UINT triangles, const SamplePattern& pattern, Snap snap, bool center, RasterStats& s) {
    std::vector<uint32_t> mask(static_cast<size_t>(kRasterSide) * kRasterSide, 0), owner(mask.size(), 0), times(mask.size(), 0);
    for (UINT prim = 0; prim < triangles; ++prim) {
        const RasterTriangle t = MakeTriangle(prim, flags, snap);
        if (t.area == 0) continue;
        const int x0 = static_cast<int>(*std::min_element(t.x, t.x + 3) >> 8), x1 = static_cast<int>(*std::max_element(t.x, t.x + 3) >> 8);
        const int y0 = static_cast<int>(*std::min_element(t.y, t.y + 3) >> 8), y1 = static_cast<int>(*std::max_element(t.y, t.y + 3) >> 8);
        for (int py = y0; py <= std::min(y1, static_cast<int>(kRasterSide) - 1); ++py)
            for (int px = x0; px <= std::min(x1, static_cast<int>(kRasterSide) - 1); ++px) {
                uint32_t covered = 0;
                for (UINT k = 0; k < pattern.count; ++k)
                    covered |= static_cast<uint32_t>(t.Covers(px * 256 + 128 + pattern.at[k][0] * 16, py * 256 + 128 + pattern.at[k][1] * 16)) << k;
                if (!covered) continue;
                const size_t at = static_cast<size_t>(py) * kRasterSide + static_cast<size_t>(px);
                mask[at] = covered;
                owner[at] = prim;
                ++times[at];
                const RasterPixel& p = got[at];
                if (!center || p.count == 0 || p.prim != prim) continue;
                // Interpolación en el centro del píxel.
                double l[3], invW = 0, aw = 0, b = 0, z = 0, dbdx = 0, dbdy = 0;
                for (int k = 0; k < 3; ++k) {
                    l[k] = static_cast<double>(t.Edge(k, px * 256 + 128, py * 256 + 128)) / static_cast<double>(t.area);
                    invW += l[k] / t.v[k].w;
                    aw += l[k] * t.v[k].a / t.v[k].w;
                    b += l[k] * t.v[k].b;
                    z += l[k] * t.v[k].z;
                    dbdx += static_cast<double>(t.Edge(k, 256, 0) - t.Edge(k, 0, 0)) / static_cast<double>(t.area) * t.v[k].b;
                    dbdy += static_cast<double>(t.Edge(k, 0, 256) - t.Edge(k, 0, 0)) / static_cast<double>(t.area) * t.v[k].b;
                }
                auto keep = [](double& worst, double error) { if (!(error <= worst)) worst = error; };
                keep(s.a, std::abs(p.a - aw / invW));
                keep(s.b, std::abs(p.b - b));
                keep(s.z, std::abs(p.z - z));
                keep(s.w, std::abs(p.w * invW - 1));
                keep(s.derivative, std::max(std::abs(p.dbdx - dbdx), std::abs(p.dbdy - dbdy)));
            }
    }
    for (size_t at = 0; at < got.size(); ++at) {
        const RasterPixel& p = got[at];
        s.pixels += times[at] > 0 || p.count > 0;
        s.notOnce += p.count != 1;
        s.missing += times[at] > 0 && p.count == 0;
        s.extra += times[at] == 0 && p.count > 0;
        s.repeated += p.count > 0 && times[at] > 0 && p.count != times[at];
        if (times[at] == 1 && p.count == 1) {
            s.wrongPrim += p.prim != owner[at];
            s.wrongCoverage += p.coverage != mask[at];
        }
    }
}

std::vector<RasterPixel> DrawRaster(Gpu& g, ID3D12RootSignature* root, ID3D12PipelineState* pso, UINT flags, UINT triangles) {
    constexpr UINT64 kBytes = static_cast<UINT64>(kRasterSide) * kRasterSide * sizeof(RasterPixel);
    auto output = CreateBuffer(g.device.Get(), kBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
    ID3D12GraphicsCommandList* list = g.list.Get();
    Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    Check(list->Reset(g.allocator.Get(), pso), "ID3D12GraphicsCommandList::Reset");
    list->SetGraphicsRootSignature(root);
    list->SetGraphicsRootUnorderedAccessView(0, output->GetGPUVirtualAddress());
    list->SetGraphicsRoot32BitConstant(1, flags, 0);
    const D3D12_VIEWPORT viewport{0, 0, kRasterSide, kRasterSide, 0, 1};
    const D3D12_RECT scissor{0, 0, kRasterSide, kRasterSide};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(triangles * 3, 1, 0, 0);
    Check(list->Close(), "ID3D12GraphicsCommandList::Close");
    ID3D12CommandList* lists[] = {list};
    g.queue->ExecuteCommandLists(1, lists);
    WaitForGpu(g);
    const auto bytes = ReadBuffer(g, output.Get(), kBytes);
    std::vector<RasterPixel> pixels(static_cast<size_t>(kRasterSide) * kRasterSide);
    std::memcpy(pixels.data(), bytes.data(), bytes.size());
    return pixels;
}

// Devuelve cuántas filas fallan.
size_t RunRaster(Gpu& g, const fs::path& shaderDir) {
    auto root = CreateStreamRootSignature(g.device.Get());
    const std::vector<uint8_t> vs = ReadBinary(shaderDir / "raster_vs.cso"), ps = ReadBinary(shaderDir / "raster_ps.cso");
    auto createPso = [&](UINT samples) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature                     = root.Get();
        pd.VS                                 = {vs.data(), vs.size()};
        pd.PS                                 = {ps.data(), ps.size()};
        pd.SampleMask                         = UINT_MAX;
        pd.RasterizerState.FillMode           = D3D12_FILL_MODE_SOLID;
        pd.RasterizerState.CullMode           = D3D12_CULL_MODE_NONE;
        pd.RasterizerState.DepthClipEnable    = TRUE;
        pd.RasterizerState.ForcedSampleCount  = samples;
        pd.PrimitiveTopologyType              = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pd.SampleDesc.Count                   = 1;
        ComPtr<ID3D12PipelineState> pso;
        Check(g.device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&pso)), "CreateGraphicsPipelineState");
        return pso;
    };
    struct Case {
        const char*   name;
        UINT          flags, triangles;
        SamplePattern pattern;
    };
    const Case cases[] = {{"triángulos", 0, kRasterCells * kRasterCells, kPatterns1},
                          {"malla", 0x100, kRasterMesh * kRasterMesh * 2, kPatterns1},
                          {"vértices en 1/1024", 0x200, kRasterCells * kRasterCells, kPatterns1},
                          {"4 muestras", 0, kRasterCells * kRasterCells, kPatterns4},
                          {"8 muestras", 0, kRasterCells * kRasterCells, kPatterns8}};
    std::printf("\n=== Rasterizado: %u imágenes de %u x %u por fila ===\n", kRasterSeeds, kRasterSide, kRasterSide);
    std::printf("  caso               | píxeles | mal      | error máx.: a con perspectiva | b sin ella | z       | w (rel.) | derivada | veredicto\n");
    size_t failed = 0;
    for (const auto& c : cases) {
        const auto pso = createPso(c.pattern.count);
        const bool center = c.pattern.count == 1, mesh = (c.flags & 0x100) != 0, fine = (c.flags & 0x200) != 0;
        RasterStats stats[3];
        for (UINT seed = 0; seed < kRasterSeeds; ++seed) {
            const auto got = DrawRaster(g, root.Get(), pso.Get(), c.flags | seed, c.triangles);
            for (const Snap snap : {Snap::Even, Snap::Up, Snap::Down})
                if (fine || snap == Snap::Even) CompareRaster(got, c.flags | seed, c.triangles, c.pattern, snap, center, stats[static_cast<int>(snap)]);
        }
        const RasterStats& s = stats[static_cast<int>(Snap::Even)];
        const double worst = std::max({s.a, s.b, s.z, s.w, s.derivative});
        const bool pass = s.Wrong() == 0 && worst <= kRasterMargin && (!mesh || s.notOnce == 0);
        failed += !pass;
        std::printf("  %s%*s | %7zu | %8zu |", c.name, std::max(0, 19 - static_cast<int>(std::string(c.name).size())), "", s.pixels, s.Wrong());
        if (center) std::printf(" %29.1e | %10.1e | %7.1e | %8.1e | %8.1e | %s\n", s.a, s.b, s.z, s.w, s.derivative, pass ? "PASS" : "FAIL");
        else        std::printf("                             - |          - |       - |        - |        - | %s\n", pass ? "PASS" : "FAIL");
        if (mesh) std::printf("                       píxeles que no se dibujan exactamente una vez: %zu\n", s.notOnce);
        if (fine)
            std::printf("                       al redondear los vértices a 1/256: al par en los empates, %zu mal; hacia arriba, %zu; truncando, %zu\n", s.Wrong(),
                        stats[static_cast<int>(Snap::Up)].Wrong(), stats[static_cast<int>(Snap::Down)].Wrong());
    }
    std::printf("Rasterizado: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
