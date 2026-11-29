// H3: ¿qué LOD elige la GPU con unas derivadas, y qué mira el filtro anisótropo? Se incluye desde
// main.cpp (--lod). Usa ReadOnGpu de bc.h y la firma raíz de streaming.h.
#pragma once

constexpr UINT kLodSide = 512;   // muestras: 512 x 512; igual en lod.hlsl
constexpr UINT kLodSize = 1024;  // textura de 1024 x 1024 con 11 niveles; igual en lod.hlsl
constexpr UINT kLodMips = 11;
constexpr double kLodMargin = 1;  // niveles que se admiten frente a la especificación

struct Derivatives {
    double dx[2], dy[2];  // en texeles
};

// Las mismas cuentas que lod.hlsl, sin redondeos.
Derivatives MakeDerivatives(UINT n) {
    Derivatives d{};
    const UINT quad = (n / kLodSide >> 1) * kLodSide + (n % kLodSide >> 1);
    for (UINT k = 0; k < 2; ++k) {
        const uint32_t h = Hash(quad * 2 + k);
        const double scale = (1u << ((h >> 22) % 13)) / 2048.0;
        double(&v)[2] = k ? d.dy : d.dx;
        v[0] = (static_cast<int>(h & 2047) - 1024) * scale;
        v[1] = (static_cast<int>((h >> 11) & 2047) - 1024) * scale;
    }
    return d;
}

double ClampLod(double footprint) { return footprint > 0 ? std::clamp(std::log2(footprint), 0.0, kLodMips - 1.0) : 0; }
double Determinant(const Derivatives& d) { return std::abs(d.dx[0] * d.dy[1] - d.dx[1] * d.dy[0]); }

// El eje menor de la huella, como en la especificación de D3D11 (con anisotropy 1, el mayor).
double MinorAxis(double major, double determinant, UINT anisotropy) {
    if (anisotropy == 1) return major;
    return major * major > anisotropy * determinant ? major / anisotropy : determinant / major;
}

double SpecLod(const Derivatives& d, UINT anisotropy) {
    const double major = std::max(std::hypot(d.dx[0], d.dx[1]), std::hypot(d.dy[0], d.dy[1]));
    return major == 0 ? 0 : ClampLod(MinorAxis(major, Determinant(d), anisotropy));
}

// Lo que hace una RTX 4070 SUPER, ajustado a lo que devuelve: longitudes aproximadas, también de las
// diagonales, y logaritmo con 8 bits de mantisa. Con anisótropo, además, la mezcla entre niveles se
// estrecha: es la «optimización trilineal» del driver.
double NvidiaLod(const Derivatives& d, UINT anisotropy) {
    auto norm = [](double x, double y) {
        const double a = std::abs(x), b = std::abs(y);
        return std::max(a, b) + std::min(a, b) * 11 / 32;
    };
    const double sides     = std::max(norm(d.dx[0], d.dx[1]), norm(d.dy[0], d.dy[1]));
    const double diagonals = std::max(norm(d.dx[0] + d.dy[0], d.dx[1] + d.dy[1]), norm(d.dx[0] - d.dy[0], d.dx[1] - d.dy[1]));
    const double major     = std::max(sides, diagonals * 11 / 16);
    const double axis      = major == 0 ? 0 : MinorAxis(major, Determinant(d), anisotropy);
    if (axis <= 0) return 0;
    const int exponent = std::ilogb(axis), index = static_cast<int>(std::floor((std::ldexp(axis, -exponent) - 1) * 256));
    const double fraction = index == 0 ? 0 : std::min(255.0, std::floor(256 * std::log2(1 + (index + 0.5) / 256) + 0.465)) / 256;
    double lod = exponent + fraction;
    if (anisotropy > 1) {
        const double slope = anisotropy == 2 ? 1.5 : anisotropy == 4 ? 1.75 : 2;
        lod = exponent + std::clamp((fraction - 0.5) * slope + 0.5, 0.0, 1.0);
    }
    return std::clamp(lod, 0.0, kLodMips - 1.0);
}

// Peso que recibe un texel a esa distancia del centro si la huella es una caja de ese ancho: tomas a un
// texel de distancia, las dos de los extremos con el peso que les falte.
double BoxProfile(double offset, UINT width) {
    const int taps = static_cast<int>((width + 1) / 2 * 2);
    if (width == 1) return std::max(0.0, 1 - std::abs(offset));
    double sum = 0;
    for (int i = 0; i < taps; ++i) {
        const double weight = i == 0 || i == taps - 1 ? (width - (taps - 2)) / 2.0 : 1.0;
        sum += weight / width * std::max(0.0, 1 - std::abs(offset + i - (taps - 1) / 2.0));
    }
    return sum;
}

std::vector<std::vector<uint8_t>> MakeLodTexture(bool line) {
    std::vector<std::vector<uint8_t>> mips;
    for (UINT m = 0; m < kLodMips; ++m) {
        const UINT w = kLodSize >> m;
        std::vector<uint8_t> bytes(static_cast<size_t>(w) * w * 4);
        for (UINT i = 0; i < w * w; ++i) {
            const float v = line ? (m == 0 && i % w == kLodSize / 2 ? 1.0f : 0.0f) : static_cast<float>(m);
            std::memcpy(&bytes[static_cast<size_t>(i) * 4], &v, 4);
        }
        mips.push_back(std::move(bytes));
    }
    return mips;
}

// Devuelve cuántas filas fallan.
size_t RunLod(Gpu& g, const fs::path& shaderDir, UINT highestShaderModel) {
    const auto levels = MakeLodTexture(false), line = MakeLodTexture(true);
    const std::vector<uint8_t> grad = ReadBinary(shaderDir / "lod_grad.cso"), autoCode = ReadBinary(shaderDir / "lod_auto.cso");
    auto sample = [&](const std::vector<uint8_t>& code, const std::vector<std::vector<uint8_t>>& texture, UINT anisotropy, UINT stretch) {
        D3D12_STATIC_SAMPLER_DESC sd{};
        sd.Filter        = anisotropy == 1 ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_ANISOTROPIC;
        sd.MaxAnisotropy = anisotropy;
        sd.AddressU      = sd.AddressV = sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sd.MaxLOD        = D3D12_FLOAT32_MAX;
        auto root = CreateStreamRootSignature(g.device.Get(), &sd);
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = root.Get();
        pd.CS             = {code.data(), code.size()};
        ComPtr<ID3D12PipelineState> pso;
        Check(g.device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&pso)), "CreateComputePipelineState (LOD)");
        return ReadOnGpu(g, root.Get(), pso.Get(), DXGI_FORMAT_R32_FLOAT, kLodSize, texture, kLodSide / 8, stretch);
    };

    constexpr UINT kSamples = kLodSide * kLodSide;
    std::printf("\n=== LOD: %u derivadas al azar por fila (error en niveles; se admite %g frente a la especificación) ===\n", kSamples, kLodMargin);
    std::printf("  anisotropía | frente a la especificación: máx. | medio   | <= 1/256 | frente al modelo RTX: máx. | medio   | <= 4/256 | automáticas iguales | veredicto\n");
    size_t failed = 0;
    for (const UINT anisotropy : {1u, 2u, 4u, 8u, 16u}) {
        const auto got = sample(grad, levels, anisotropy, 0);
        size_t same = kSamples, close[2] = {};
        if (highestShaderModel >= 0x66) {
            const auto automatic = sample(autoCode, levels, anisotropy, 0);
            same = 0;
            for (UINT n = 0; n < kSamples; ++n) same += std::memcmp(&automatic[static_cast<size_t>(n) * 4], &got[static_cast<size_t>(n) * 4], 4) == 0;
        }
        double worst[2] = {}, sum[2] = {};
        for (UINT n = 0; n < kSamples; ++n) {
            const Derivatives d = MakeDerivatives(n);
            const double want[2] = {SpecLod(d, anisotropy), NvidiaLod(d, anisotropy)};
            for (int k = 0; k < 2; ++k) {
                const double error = std::abs(got[static_cast<size_t>(n) * 4] - want[k]);
                if (!(error <= worst[k])) worst[k] = error;
                sum[k] += error;
                close[k] += error <= (k ? 4.0 : 1.0) / 256 + 1e-6;
            }
        }
        const bool pass = worst[0] <= kLodMargin && same == kSamples;
        failed += !pass;
        std::printf("  %11u | %32.4f | %7.4f | %7.2f%% | %26.4f | %7.4f | %7.2f%% | %18.2f%% | %s\n", anisotropy, worst[0], sum[0] / kSamples,
                    100.0 * static_cast<double>(close[0]) / kSamples, worst[1], sum[1] / kSamples, 100.0 * static_cast<double>(close[1]) / kSamples,
                    100.0 * static_cast<double>(same) / kSamples, pass ? "PASS" : "FAIL");
    }

    std::printf("\n=== Huella del filtro anisótropo (hasta 16): peso de un texel según su distancia ===\n");
    std::printf("  ancho en texeles | suma de pesos | pico   | alcance | error máx. frente a una caja | veredicto\n");
    for (const UINT width : {1u, 2u, 3u, 4u, 5u, 6u, 8u, 12u, 16u}) {
        const auto got = sample(grad, line, 16, width);
        double area = 0, peak = 0, reach = 0, worst = 0;
        for (UINT n = 0; n < 4096; ++n) {
            const double offset = (n - 2048.0) / 64, v = got[static_cast<size_t>(n) * 4 + 1];
            area += v / 64;
            peak = std::max(peak, v);
            if (v > 1e-6) reach = std::max(reach, std::abs(offset));
            const double error = std::abs(v - BoxProfile(offset, width));
            if (!(error <= worst)) worst = error;
        }
        const bool pass = std::abs(area - 1) < 0.01 && reach <= width / 2.0 + 1.5;
        failed += !pass;
        std::printf("  %16u | %13.4f | %6.4f | %7.2f | %28.4f | %s\n", width, area, peak, reach, worst, pass ? "PASS" : "FAIL");
    }
    std::printf("LOD: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
