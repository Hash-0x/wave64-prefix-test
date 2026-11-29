// H3: ¿filtra la GPU las texturas como una referencia de CPU? Se incluye desde main.cpp
// (--filter). Usa ReadOnGpu de bc.h y la firma raíz de streaming.h.
#pragma once

constexpr UINT kFilterSide    = 512;  // muestras: 512 x 512 por combinación; igual en filter.hlsl
constexpr UINT kFilterSize    = 64;   // textura de 64 x 64 con 7 niveles
constexpr UINT kFilterMips    = 7;
constexpr double kFilterMargin = 4;   // error admitido, en 1/256 del mayor texel que interviene

struct FilterFormat {
    const char* name;
    DXGI_FORMAT format;
    UINT        texelBytes;
    int         keptBits;    // bits bajo el mayor exponente que conserva la RTX al sumar (0: entero de 16)
    int         resultBits;  // mantisa del resultado
    int         minExponent;
};
constexpr FilterFormat kFilterFormats[] = {{"R8 UNORM", DXGI_FORMAT_R8_UNORM, 1, 0, 0, 0},
                                           {"R16 UNORM", DXGI_FORMAT_R16_UNORM, 2, 0, 0, 0},
                                           {"R16 FLOAT", DXGI_FORMAT_R16_FLOAT, 2, 14, 10, -14},
                                           {"R32 FLOAT", DXGI_FORMAT_R32_FLOAT, 4, 27, 23, -126},
                                           {"RGBA8 SRGB", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 4, 7, 10, -14}};

struct FilterTexel {
    double ideal    = 1;  // valor según la especificación; 1 es también el borde (blanco)
    double measured = 1;  // valor que da este adaptador sin filtrar (solo cambia en sRGB)
    int    exponent = 0;
    UINT   code     = 255;
};

struct FilterTexture {
    const FilterFormat*                   format;
    std::vector<std::vector<uint8_t>>     bytes;
    std::vector<std::vector<FilterTexel>> texels;
    FilterTexel                           border;
};

double SrgbToLinear(double s) { return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4); }
int Exponent(double v) { return v > 0 ? std::ilogb(v) : -1000; }

// Texeles positivos al azar; los flotantes recorren muchos exponentes.
FilterTexture MakeFilterTexture(const FilterFormat& f) {
    FilterTexture tex{&f, {}, {}, {}};
    for (UINT m = 0; m < kFilterMips; ++m) {
        const UINT count = (kFilterSize >> m) * (kFilterSize >> m);
        std::vector<uint8_t> bytes(static_cast<size_t>(count) * f.texelBytes);
        std::vector<FilterTexel> texels(count);
        for (UINT i = 0; i < count; ++i) {
            uint32_t h = Hash((m << 16) + i);
            FilterTexel& t = texels[i];
            switch (f.format) {
                case DXGI_FORMAT_R8_UNORM:  t.ideal = (h & 0xFF) / 255.0; break;
                case DXGI_FORMAT_R16_UNORM: t.ideal = (h & 0xFFFF) / 65535.0; break;
                case DXGI_FORMAT_R16_FLOAT:
                    h = 0x0400 + h % 0x7800;
                    t.ideal = HalfToFloat(h);
                    break;
                case DXGI_FORMAT_R32_FLOAT: {
                    h = 0x30000000u + (h & 0x1FFFFFFFu);
                    float v;
                    std::memcpy(&v, &h, 4);
                    t.ideal = v;
                    break;
                }
                default:
                    t.code  = h & 0xFF;
                    t.ideal = SrgbToLinear(t.code / 255.0);
            }
            t.measured = t.ideal;
            t.exponent = Exponent(t.ideal);
            std::memcpy(bytes.data() + static_cast<size_t>(i) * f.texelBytes, &h, f.texelBytes);
        }
        tex.bytes.push_back(std::move(bytes));
        tex.texels.push_back(std::move(texels));
    }
    return tex;
}

int AddressTexel(int i, int w, D3D12_TEXTURE_ADDRESS_MODE mode) {  // -1: borde
    switch (mode) {
        case D3D12_TEXTURE_ADDRESS_MODE_WRAP: return ((i % w) + w) % w;
        case D3D12_TEXTURE_ADDRESS_MODE_MIRROR: {
            const int j = ((i % (2 * w)) + 2 * w) % (2 * w);
            return j < w ? j : 2 * w - 1 - j;
        }
        case D3D12_TEXTURE_ADDRESS_MODE_CLAMP: return std::clamp(i, 0, w - 1);
        case D3D12_TEXTURE_ADDRESS_MODE_BORDER: return i < 0 || i >= w ? -1 : i;
        default: return std::min(i < 0 ? -1 - i : i, w - 1);  // MIRROR_ONCE
    }
}

struct FilterSample {
    double u, v, lod;
};

struct FilterSum {
    double ideal = 0, largest = 0;
    float  nvidia = 0;
};

enum class FilterKind { Point, Bilinear, Trilinear };

// El valor ideal y el del modelo de la RTX 4070 SUPER, que es empírico: pesos de 8 bits que siempre
// suman 256, repartidos primero entre niveles, luego entre columnas y al final entre filas.
FilterSum FilterOnCpu(const FilterTexture& tex, FilterKind kind, D3D12_TEXTURE_ADDRESS_MODE mode, const FilterSample& s) {
    auto texel = [&](int level, int x, int y) -> const FilterTexel& {
        const int w = static_cast<int>(kFilterSize) >> level;
        const int ax = AddressTexel(x, w, mode), ay = AddressTexel(y, w, mode);
        return ax < 0 || ay < 0 ? tex.border : tex.texels[static_cast<size_t>(level)][static_cast<size_t>(ay) * static_cast<size_t>(w) + static_cast<size_t>(ax)];
    };
    const double lod = std::clamp(s.lod, 0.0, kFilterMips - 1.0);
    const int nearest = static_cast<int>(std::floor(lod + 0.5));
    FilterSum r;
    if (kind == FilterKind::Point) {
        const int w = static_cast<int>(kFilterSize) >> nearest;
        const FilterTexel& t = texel(nearest, static_cast<int>(std::floor(s.u * w)), static_cast<int>(std::floor(s.v * w)));
        r.ideal = r.largest = t.ideal;
        r.nvidia = static_cast<float>(t.measured);
        return r;
    }

    // Ideal, en doble precisión.
    const int base = kind == FilterKind::Trilinear ? static_cast<int>(std::floor(lod)) : nearest;
    const double between = kind == FilterKind::Trilinear ? lod - base : 0;
    for (int k = 0; k < 2; ++k) {
        const double weight = k == 0 ? 1 - between : between;
        if (weight == 0) continue;
        const int level = base + k, w = static_cast<int>(kFilterSize) >> level;
        const double x = s.u * w - 0.5, y = s.v * w - 0.5;
        const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
        for (int j = 0; j < 4; ++j) {
            const double v = texel(level, x0 + (j & 1), y0 + (j >> 1)).ideal;
            r.ideal += v * weight * ((j & 1) ? x - x0 : 1 - (x - x0)) * ((j >> 1) ? y - y0 : 1 - (y - y0));
            r.largest = std::max(r.largest, v);
        }
    }

    // RTX: LOD truncado a 8 bits; coordenadas redondeadas a 8 bits y recortadas al primer y último texel.
    auto fixed = [&](double c, int w) {
        const int x = static_cast<int>(std::floor((c * w - 0.5) * 256 + 0.5));
        if (mode == D3D12_TEXTURE_ADDRESS_MODE_CLAMP) return std::clamp(x, 0, (w - 1) * 256);
        if (mode == D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE) return std::clamp(x, -w * 256, (w - 1) * 256);
        return x;
    };
    const int lod8 = static_cast<int>(std::floor(lod * 256));
    const int rtxBase = kind == FilterKind::Trilinear ? lod8 >> 8 : nearest;
    const int rtxBetween = kind == FilterKind::Trilinear ? lod8 & 255 : 0;
    const FilterFormat& f = *tex.format;
    int64_t integers = 128;  // UNORM: enteros de 16 bits, con el redondeo
    double sum = 0;          // flotantes
    int highest = -1000;     // el mayor exponente de los dos niveles
    for (int k = 0; k < 2; ++k) {
        const int total = k == 0 ? 256 - rtxBetween : rtxBetween;
        if (total == 0) continue;
        const int level = rtxBase + k, w = static_cast<int>(kFilterSize) >> level;
        const int x = fixed(s.u, w), y = fixed(s.v, w);
        const int fx = x & 255, fy = y & 255;
        const int right = (fx * total + 128) >> 8, left = total - right;
        const int rightDown = (right * fy + 128) >> 8, leftDown = (left * fy + 127) >> 8;
        const int split[4] = {left - leftDown, right - rightDown, leftDown, rightDown};
        const FilterTexel* used[4];
        int largest = -1000;
        for (int j = 0; j < 4; ++j) {
            used[j] = &texel(level, (x >> 8) + (j & 1), (y >> 8) + (j >> 1));
            if (split[j] > 0) largest = std::max(largest, used[j]->exponent);
        }
        highest = std::max(highest, largest);
        // Los flotantes de un nivel se alinean a su mayor exponente, truncando.
        const double quantum = largest == -1000 ? 1 : std::ldexp(1.0, largest - f.keptBits);
        for (int j = 0; j < 4; ++j) {
            if (split[j] == 0) continue;
            if (f.keptBits == 0) integers += static_cast<int64_t>(std::llround(used[j]->ideal * 65535.0)) * split[j];
            else                 sum += std::floor(used[j]->measured / quantum) * quantum * split[j] / 256;
        }
    }
    if (f.keptBits == 0) {
        r.nvidia = static_cast<float>(static_cast<double>(integers >> 8) / 65535.0);
        return r;
    }
    // En sRGB, con algún texel de 0,125 o más la suma no conserva nada por debajo de 2^-18.
    if (f.format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB && highest >= -3) sum = std::ldexp(std::floor(std::ldexp(sum, 18)), -18);
    if (sum == 0) return r;
    const double ulp = std::ldexp(1.0, std::max(Exponent(sum), f.minExponent) - f.resultBits);
    r.nvidia = static_cast<float>(std::floor(sum / ulp + 0.5) * ulp);  // los empates, hacia arriba
    return r;
}

// Devuelve cuántas combinaciones de formato y filtro fallan.
size_t RunFilter(Gpu& g, const fs::path& shaderDir) {
    const std::vector<uint8_t> code = ReadBinary(shaderDir / "filter.cso");
    const std::pair<D3D12_FILTER, const char*> filters[] = {{D3D12_FILTER_MIN_MAG_MIP_POINT, "punto"},
                                                            {D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, "bilineal"},
                                                            {D3D12_FILTER_MIN_MAG_MIP_LINEAR, "trilineal"}};
    constexpr UINT kSamples = kFilterSide * kFilterSide;
    std::vector<FilterSample> samples(kSamples);  // las mismas cuentas que filter.hlsl, sin redondeos
    for (UINT n = 0; n < kSamples; ++n)
        samples[n] = {(Hash(n * 3) % (3u << 20)) / 1048576.0 - 1.0, (Hash(n * 3 + 1) % (3u << 20)) / 1048576.0 - 1.0,
                      (Hash(n * 3 + 2) % (7u << 16)) / 65536.0 - 0.5};

    auto sample = [&](const FilterTexture& tex, D3D12_FILTER filter, D3D12_TEXTURE_ADDRESS_MODE mode) {
        D3D12_STATIC_SAMPLER_DESC sd{};
        sd.Filter      = filter;
        sd.AddressU    = sd.AddressV = sd.AddressW = mode;
        sd.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
        sd.MaxLOD      = D3D12_FLOAT32_MAX;
        auto root = CreateStreamRootSignature(g.device.Get(), &sd);
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = root.Get();
        pd.CS             = {code.data(), code.size()};
        ComPtr<ID3D12PipelineState> pso;
        Check(g.device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&pso)), "CreateComputePipelineState (filtro)");
        return ReadOnGpu(g, root.Get(), pso.Get(), tex.format->format, kFilterSize, tex.bytes, kFilterSide / 8);
    };

    std::printf("\n=== Filtrado: %u muestras por combinación, con los 5 modos de direccionamiento ===\n", kSamples);
    std::printf("  Error frente al ideal, en 1/256 del mayor texel que interviene (se admiten %g).\n", kFilterMargin);
    std::printf("  formato    | filtro    | error máx. | error medio | iguales al ideal | iguales al modelo RTX | veredicto\n");
    size_t failed = 0;
    for (const auto& f : kFilterFormats) {
        FilterTexture tex = MakeFilterTexture(f);
        if (f.format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) {
            // La conversión de sRGB tiene tolerancia: el modelo usa la tabla de este adaptador, y el
            // exponente del último código de cada grupo de 8.
            const auto got = sample(tex, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
            double table[256];
            for (UINT c = 0; c < 256; ++c) table[c] = SrgbToLinear(c / 255.0);
            for (UINT n = 0; n < kSamples; ++n) {
                if (samples[n].lod > 0.25) continue;  // solo el nivel 0
                const int x = std::clamp(static_cast<int>(std::floor(samples[n].u * kFilterSize)), 0, static_cast<int>(kFilterSize) - 1);
                const int y = std::clamp(static_cast<int>(std::floor(samples[n].v * kFilterSize)), 0, static_cast<int>(kFilterSize) - 1);
                table[tex.texels[0][static_cast<size_t>(y) * kFilterSize + static_cast<size_t>(x)].code] = got[static_cast<size_t>(n) * 4];
            }
            double worst = 0;
            for (UINT c = 0; c < 256; ++c) {
                const double back = table[c] <= 0.0031308 ? table[c] * 12.92 : 1.055 * std::pow(table[c], 1 / 2.4) - 0.055;
                worst = std::max(worst, std::abs(back * 255 - c));
            }
            std::printf("  tabla sRGB: se aparta %.3f códigos como mucho\n", worst);
            for (auto& level : tex.texels)
                for (auto& t : level) {
                    t.measured = table[t.code];
                    t.exponent = Exponent(table[t.code | 7]);
                }
        }
        for (int k = 0; k < 3; ++k) {
            double maxError = 0, sumError = 0;
            size_t total = 0, ideal = 0, rtx = 0;
            for (int mode = D3D12_TEXTURE_ADDRESS_MODE_WRAP; mode <= D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE; ++mode) {
                const auto got = sample(tex, filters[k].first, static_cast<D3D12_TEXTURE_ADDRESS_MODE>(mode));
                for (UINT n = 0; n < kSamples; ++n) {
                    // Al elegir un solo nivel, muy cerca del empate cada adaptador puede tomar uno u otro.
                    const double half = samples[n].lod - std::floor(samples[n].lod) - 0.5;
                    if (k < 2 && std::abs(half) <= 1.0 / 256) continue;
                    const FilterSum r = FilterOnCpu(tex, static_cast<FilterKind>(k), static_cast<D3D12_TEXTURE_ADDRESS_MODE>(mode), samples[n]);
                    const float v = got[static_cast<size_t>(n) * 4];
                    const double error = r.largest > 0 ? std::abs(v - r.ideal) / r.largest * 256 : std::abs(v) * 1e30;
                    ++total;
                    if (!(error <= maxError)) maxError = error;  // así también cuenta un NaN
                    sumError += error;
                    ideal += v == static_cast<float>(r.ideal);
                    rtx += v == r.nvidia;
                }
            }
            const bool pass = maxError <= kFilterMargin;
            failed += !pass;
            std::printf("  %-10s | %-9s | %10.4f | %11.4f | %15.2f%% | %20.4f%% | %s\n", f.name, filters[k].second, maxError,
                        sumError / static_cast<double>(total), 100.0 * static_cast<double>(ideal) / static_cast<double>(total),
                        100.0 * static_cast<double>(rtx) / static_cast<double>(total), pass ? "PASS" : "FAIL");
        }
    }
    std::printf("Filtrado: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
