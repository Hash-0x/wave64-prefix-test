// Conformidad de imagen: ¿rasteriza la GPU como una referencia de CPU? Se incluye desde main.cpp
// (--raster). Sin render target: el pixel shader apunta en un búfer qué le ha llegado.
#pragma once

constexpr UINT kRasterSide  = 1024;  // estos cuatro, iguales en raster.hlsl
constexpr UINT kRasterCells = 32;
constexpr UINT kRasterMesh  = 64;
constexpr int  kSubpixels   = 1024;
constexpr UINT kRasterSeeds = 8;
constexpr UINT kRasterBig   = 64;  // triángulos que se salen de la pantalla, por imagen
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
        const UINT cell = id / (flags & 0x1000 ? 2 : 3);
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
    if (flags & 0x800) {
        x = static_cast<int>(h & 0x7FFFFC) - 4096 * kSubpixels;
        y = static_cast<int>(Hash(h) & 0x7FFFFC) - 4096 * kSubpixels;
    }
    const uint32_t g = Hash(h ^ 0x9E3779B9u), k = Hash(g);
    double z = ((g >> 2) & 0xFFFF) / 65536.0, w = (1u << (g & 3)) / 2.0;
    if (flags & 0x400) {
        x = static_cast<int>(h & 0x1FFFFC) - 512 * kSubpixels;
        y = static_cast<int>(Hash(h) & 0x1FFFFC) - 512 * kSubpixels;
        z = z * 2 - 0.5;
        if ((g >> 18) % 4 == 0) w = -w;
    }
    return {x, y, z, w, (k & 0xFFFF) / 65536.0, (k >> 16) / 65536.0};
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
        for (int py = std::max(y0, 0); py <= std::min(y1, static_cast<int>(kRasterSide) - 1); ++py)
            for (int px = std::max(x0, 0); px <= std::min(x1, static_cast<int>(kRasterSide) - 1); ++px) {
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

// Recorte: cuántos píxeles no se dibujan las veces que tocan, y cuántos de ellos están a más de 1/32 de
// píxel de todos los bordes. La referencia no recorta: mira en coordenadas homogéneas si el centro del
// píxel está dentro del triángulo y entre z = 0 y z = w.
struct ClipStats {
    size_t drawn = 0, wrong = 0, distant = 0;
};

void CompareClip(const std::vector<RasterPixel>& got, UINT flags, UINT triangles, ClipStats& s) {
    constexpr double kNear = 1.0 / 32;
    std::vector<uint8_t> times(got.size(), 0), close(got.size(), 0);
    for (UINT prim = 0; prim < triangles; ++prim) {
        double v[3][3], z[3], cross[3][3];
        for (UINT k = 0; k < 3; ++k) {
            const RasterVertex p = MakeRasterVertex(prim * 3 + k, flags);
            v[k][0] = p.x / static_cast<double>(kSubpixels) * p.w;
            v[k][1] = p.y / static_cast<double>(kSubpixels) * p.w;
            v[k][2] = p.w;
            z[k]    = p.z * p.w;
        }
        for (int k = 0; k < 3; ++k) {
            const double(&a)[3] = v[(k + 1) % 3];
            const double(&b)[3] = v[(k + 2) % 3];
            cross[k][0] = a[1] * b[2] - a[2] * b[1];
            cross[k][1] = a[2] * b[0] - a[0] * b[2];
            cross[k][2] = a[0] * b[1] - a[1] * b[0];
        }
        const double det = v[0][0] * cross[0][0] + v[0][1] * cross[0][1] + v[0][2] * cross[0][2];
        if (det == 0) continue;
        double plane[5][3];  // funciones lineales en el píxel: tres bordes, z y 1 - z
        for (int j = 0; j < 3; ++j) {
            for (int k = 0; k < 3; ++k) plane[k][j] = cross[k][j] / det;
            plane[3][j] = (cross[0][j] * z[0] + cross[1][j] * z[1] + cross[2][j] * z[2]) / det;
            plane[4][j] = (j == 2 ? 1 : 0) - plane[3][j];
        }
        for (auto& p : plane) {  // en píxeles de distancia
            const double length = std::hypot(p[0], p[1]);
            if (length > 0)
                for (double& x : p) x /= length;
        }
        for (UINT py = 0; py < kRasterSide; ++py)
            for (UINT px = 0; px < kRasterSide; ++px) {
                double least = 1e9, closest = 1e9;
                for (const auto& p : plane) {
                    const double d = p[0] * (px + 0.5) + p[1] * (py + 0.5) + p[2];
                    least   = std::min(least, d);
                    closest = std::min(closest, std::abs(d));
                }
                const size_t at = static_cast<size_t>(py) * kRasterSide + px;
                times[at] = static_cast<uint8_t>(times[at] + (least >= 0));
                close[at] |= closest < kNear;
            }
    }
    for (size_t at = 0; at < got.size(); ++at) {
        s.drawn += times[at] > 0;
        s.wrong += got[at].count != times[at];
        s.distant += got[at].count != times[at] && !close[at];
    }
}

// Líneas: en las columnas (o filas) que no tocan los extremos, un píxel por columna, el que contiene el
// punto de la línea en el centro de la columna.
struct LineStats {
    size_t columns = 0, wrong = 0, ties = 0;
};

void CompareLines(const std::vector<RasterPixel>& got, UINT flags, UINT lines, LineStats& s) {
    for (UINT prim = 0; prim < lines; ++prim) {
        const RasterVertex a = MakeRasterVertex(prim * 2, flags), b = MakeRasterVertex(prim * 2 + 1, flags);
        int64_t p[2][2] = {{a.x >> 2, a.y >> 2}, {b.x >> 2, b.y >> 2}};  // en 1/256
        const bool wide = std::abs(p[1][0] - p[0][0]) >= std::abs(p[1][1] - p[0][1]);
        if (!wide)
            for (auto& q : p) std::swap(q[0], q[1]);
        if (p[0][0] > p[1][0]) std::swap(p[0], p[1]);
        const int64_t dx = p[1][0] - p[0][0], dy = p[1][1] - p[0][1];
        if (dx == 0) continue;
        for (int64_t column = (p[0][0] >> 8) + 2; column < (p[1][0] >> 8) - 1; ++column) {
            const int64_t numerator = p[0][1] * dx + (column * 256 + 128 - p[0][0]) * dy;  // y * dx
            if (numerator % (dx * 256) == 0) {
                ++s.ties;
                continue;
            }
            const int64_t row = numerator / (dx * 256);
            ++s.columns;
            for (int64_t other = row - 1; other <= row + 1; ++other) {
                if (other < 0 || other >= kRasterSide) continue;
                const size_t at = static_cast<size_t>(wide ? other * kRasterSide + column : column * kRasterSide + other);
                const bool drawn = got[at].count > 0 && got[at].prim == prim;
                if (drawn != (other == row)) {
                    ++s.wrong;
                    break;
                }
            }
        }
    }
}

std::vector<RasterPixel> DrawRaster(Gpu& g, ID3D12RootSignature* root, ID3D12PipelineState* pso, UINT flags, UINT primitives, bool lines = false) {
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
    list->IASetPrimitiveTopology(lines ? D3D_PRIMITIVE_TOPOLOGY_LINELIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(primitives * (lines ? 2 : 3), 1, 0, 0);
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
    auto createPso = [&](UINT samples, bool lines = false) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature                     = root.Get();
        pd.VS                                 = {vs.data(), vs.size()};
        pd.PS                                 = {ps.data(), ps.size()};
        pd.SampleMask                         = UINT_MAX;
        pd.RasterizerState.FillMode           = D3D12_FILL_MODE_SOLID;
        pd.RasterizerState.CullMode           = D3D12_CULL_MODE_NONE;
        pd.RasterizerState.DepthClipEnable    = TRUE;
        pd.RasterizerState.ForcedSampleCount  = samples;
        pd.PrimitiveTopologyType              = lines ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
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
                          {"muy grandes", 0x800, kRasterBig, kPatterns1},
                          {"4 muestras", 0, kRasterCells * kRasterCells, kPatterns4},
                          {"8 muestras", 0, kRasterCells * kRasterCells, kPatterns8}};
    std::printf("\n=== Rasterizado: %u imágenes de %u x %u por fila ===\n", kRasterSeeds, kRasterSide, kRasterSide);
    std::printf("  caso               | píxeles | mal      | error máx.: a con perspectiva | b sin ella | z       | w (rel.) | derivada | veredicto\n");
    size_t failed = 0;
    for (const auto& c : cases) {
        const auto pso = createPso(c.pattern.count);
        const bool mesh = (c.flags & 0x100) != 0, fine = (c.flags & 0x200) != 0, big = (c.flags & 0x800) != 0;
        const bool center = c.pattern.count == 1 && !big;  // los muy grandes se pisan: solo se cuentan
        RasterStats stats[3];
        ClipStats edges;  // los muy grandes pueden recortarse, que mueve un poco los bordes
        for (UINT seed = 0; seed < kRasterSeeds; ++seed) {
            const auto got = DrawRaster(g, root.Get(), pso.Get(), c.flags | seed, c.triangles);
            if (big) CompareClip(got, c.flags | seed, c.triangles, edges);
            for (const Snap snap : {Snap::Even, Snap::Up, Snap::Down})
                if (fine || snap == Snap::Even) CompareRaster(got, c.flags | seed, c.triangles, c.pattern, snap, center, stats[static_cast<int>(snap)]);
        }
        const RasterStats& s = stats[static_cast<int>(Snap::Even)];
        const double worst = std::max({s.a, s.b, s.z, s.w, s.derivative});
        const bool pass = (big ? edges.distant == 0 : s.Wrong() == 0) && worst <= kRasterMargin && (!mesh || s.notOnce == 0);
        failed += !pass;
        std::printf("  %s%*s | %7zu | %8zu |", c.name, std::max(0, 19 - static_cast<int>(std::string(c.name).size())), "", s.pixels, s.Wrong());
        if (center) std::printf(" %29.1e | %10.1e | %7.1e | %8.1e | %8.1e | %s\n", s.a, s.b, s.z, s.w, s.derivative, pass ? "PASS" : "FAIL");
        else        std::printf("                             - |          - |       - |        - |        - | %s\n", pass ? "PASS" : "FAIL");
        if (big) std::printf("                       a más de 1/32 de píxel de un borde: %zu\n", edges.distant);
        if (mesh) std::printf("                       píxeles que no se dibujan exactamente una vez: %zu\n", s.notOnce);
        if (fine)
            std::printf("                       al redondear los vértices a 1/256: al par en los empates, %zu mal; hacia arriba, %zu; truncando, %zu\n", s.Wrong(),
                        stats[static_cast<int>(Snap::Up)].Wrong(), stats[static_cast<int>(Snap::Down)].Wrong());
    }
    ClipStats clip;
    LineStats line;
    const auto triangles = createPso(1), lines = createPso(1, true);
    for (UINT seed = 0; seed < 2; ++seed) CompareClip(DrawRaster(g, root.Get(), triangles.Get(), 0x400 | seed, kRasterBig), 0x400 | seed, kRasterBig, clip);
    for (UINT seed = 0; seed < kRasterSeeds; ++seed)
        CompareLines(DrawRaster(g, root.Get(), lines.Get(), 0x1000 | seed, kRasterCells * kRasterCells, true), 0x1000 | seed, kRasterCells * kRasterCells, line);
    const bool clipPass = clip.distant == 0, linePass = line.wrong == 0;
    failed += !clipPass + !linePass;
    std::printf("  recorte por z y por detrás de la cámara: %zu píxeles, %zu mal, %zu de ellos a más de 1/32 de un borde | %s\n", clip.drawn, clip.wrong, clip.distant, clipPass ? "PASS" : "FAIL");
    std::printf("  líneas, sin los extremos: %zu columnas, %zu mal (%zu empates sin mirar) | %s\n", line.columns, line.wrong, line.ties, linePass ? "PASS" : "FAIL");
    std::printf("Rasterizado: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
