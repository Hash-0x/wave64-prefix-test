// H3: ¿cuánto cuesta decodificar BC1 y filtrar en el shader, para imitar a otra GPU? Se incluye
// desde main.cpp (--emulate). Usa los decodificadores de bc.h y los pesos de filter.h.
#pragma once

constexpr UINT kEmulateSide  = 1024;  // hilos: 1024 x 1024; igual en emulate.hlsl
constexpr UINT kEmulateSize  = 2048;  // imagen de 2048 x 2048, que se repite en las texturas mayores
constexpr UINT kEmulateFixed = 1024;  // subdivisiones de un texel; igual en emulate.hlsl
constexpr UINT kEmulateTaps  = 16;    // muestras por hilo al medir

// Los texeles de BC1 decodificados en la CPU, en RGBA8.
std::vector<uint8_t> DecodeBc1Image(const std::vector<uint8_t>& blocks, Lerp model) {
    std::vector<uint8_t> image(static_cast<size_t>(kEmulateSize) * kEmulateSize * 4);
    const UINT perRow = kEmulateSize / 4;
    for (UINT i = 0; i < perRow * perRow; ++i) {
        Texels texels;
        DecodeColor(blocks.data() + static_cast<size_t>(i) * 8, model, true, texels);
        for (UINT t = 0; t < 16; ++t)
            for (UINT c = 0; c < 4; ++c)
                image[(static_cast<size_t>(i / perRow * 4 + t / 4) * kEmulateSize + i % perRow * 4 + t % 4) * 4 + c] =
                    static_cast<uint8_t>(std::lround(texels[t][c] * 255.0f));
    }
    return image;
}

// Lo que tiene que dar cada hilo con una muestra: el filtro bilineal de la RTX sobre esa imagen.
std::vector<uint32_t> FilterImage(const std::vector<uint8_t>& image, UINT size, bool random) {
    std::vector<uint32_t> out(static_cast<size_t>(kEmulateSide) * kEmulateSide * 4);
    for (UINT n = 0; n < kEmulateSide * kEmulateSide; ++n) {
        // En texturas de más de 4096, la RTX trunca la coordenada a 1/256 de texel en vez de redondearla.
        const UINT mask = (size * kEmulateFixed - 1) & ~(size > 4096 ? 3u : 0u);
        const UINT px = (random ? Hash(n * 32) : n % kEmulateSide * 1403) & mask, py = (random ? Hash(n * 32 + 1) : n / kEmulateSide * 1403) & mask;
        const int qx = (static_cast<int>(px) - 510) >> 2, qy = (static_cast<int>(py) - 510) >> 2;
        const UINT fx = static_cast<UINT>(qx & 255), fy = static_cast<UINT>(qy & 255), w = (fx * fy + 128) >> 8;
        const UINT weights[4] = {256 - fx - fy + w, fx - w, fy - w, w};
        for (UINT c = 0; c < 4; ++c) {
            uint32_t sum = 128;
            for (int j = 0; j < 4; ++j) {
                const UINT x = static_cast<UINT>((qx >> 8) + (j & 1)) & (kEmulateSize - 1), y = static_cast<UINT>((qy >> 8) + (j >> 1)) & (kEmulateSize - 1);
                sum += image[(static_cast<size_t>(y) * kEmulateSize + x) * 4 + c] * 257u * weights[j];
            }
            out[static_cast<size_t>(n) * 4 + c] = sum >> 8;
        }
    }
    return out;
}

// Los bloques BC1 con los extremos ya en 8 bits: R y B de cada uno, los dos G con el modo, y los índices.
std::vector<uint8_t> PrepareBlocks(const std::vector<uint8_t>& blocks) {
    std::vector<uint8_t> out(blocks.size() * 2);
    for (size_t i = 0; i < blocks.size() / 8; ++i) {
        uint32_t in[2], block[4] = {};
        std::memcpy(in, &blocks[i * 8], 8);
        const uint32_t c[2] = {in[0] & 0xFFFF, in[0] >> 16};
        for (int k = 0; k < 2; ++k) {
            block[k] = ((c[k] >> 11) * 33 >> 2) | ((c[k] & 31) * 33 >> 2) << 16;
            block[2] |= (((c[k] >> 5) & 63) * 65 >> 4) << (8 * k);
        }
        block[2] |= c[0] > c[1] ? 0x80000000u : 0;
        block[3] = in[1];
        std::memcpy(&out[i * 16], block, 16);
    }
    return out;
}

// La misma imagen repetida times x times; rowBytes es el tamaño de una fila de texeles o bloques.
std::vector<uint8_t> RepeatImage(const std::vector<uint8_t>& image, size_t rowBytes, UINT times) {
    std::vector<uint8_t> out;
    out.reserve(image.size() * times * times);
    for (UINT ty = 0; ty < times; ++ty)
        for (size_t row = 0; row < image.size(); row += rowBytes)
            for (UINT tx = 0; tx < times; ++tx) out.insert(out.end(), image.begin() + static_cast<ptrdiff_t>(row), image.begin() + static_cast<ptrdiff_t>(row + rowBytes));
    return out;
}

// Devuelve cuántas de las variantes que decodifican en el shader no dan lo que la CPU.
size_t RunEmulate(Gpu& g, const fs::path& shaderDir) {
    const bool software = (g.desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
    const std::vector<uint8_t> blocks = MakeBlocks({"BC1", DXGI_FORMAT_BC1_UNORM, 8});
    const std::vector<uint8_t> nvidia = DecodeBc1Image(blocks, Lerp::Nvidia), amd = DecodeBc1Image(blocks, Lerp::Amd);

    const std::vector<uint8_t> prepared = PrepareBlocks(blocks);

    struct Variant {
        const char* name;
        const char* shader;
        DXGI_FORMAT format;
        UINT        texelsPerUnit;  // 4 si cada texel de la textura es un bloque
        const std::vector<uint8_t>* data;
        UINT        rowBytes;
        const std::vector<uint8_t>* expected;  // nullptr: no se compara
        bool        mustMatch;
    };
    const Variant variants[] = {
        {"solo coordenadas", "emulate_empty.cso", DXGI_FORMAT_BC1_UNORM, 1, &blocks, kEmulateSize * 2, nullptr, false},
        {"hardware, BC1", "emulate_hw.cso", DXGI_FORMAT_BC1_UNORM, 1, &blocks, kEmulateSize * 2, &nvidia, false},
        {"hardware, RGBA8 decodificada (AMD)", "emulate_hw.cso", DXGI_FORMAT_R8G8B8A8_UNORM, 1, &amd, kEmulateSize * 4, &amd, false},
        {"filtro en el shader", "emulate_filter.cso", DXGI_FORMAT_BC1_UNORM, 1, &blocks, kEmulateSize * 2, &nvidia, false},
        {"BC1 y filtro en el shader (NVIDIA)", "emulate_nvidia.cso", DXGI_FORMAT_R32G32_UINT, 4, &blocks, kEmulateSize * 2, &nvidia, true},
        {"BC1 y filtro en el shader (AMD)", "emulate_amd.cso", DXGI_FORMAT_R32G32_UINT, 4, &blocks, kEmulateSize * 2, &amd, true},
        {"igual, con bloques preparados", "emulate_prep.cso", DXGI_FORMAT_R32G32B32A32_UINT, 4, &prepared, kEmulateSize * 4, &amd, true},
    };
    D3D12_STATIC_SAMPLER_DESC sd{};
    sd.Filter   = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sd.MaxLOD   = D3D12_FLOAT32_MAX;
    auto root = CreateStreamRootSignature(g.device.Get(), &sd);

    std::printf("\n=== Coste de imitar a otra GPU: bilineal sobre BC1, %u x %u hilos con %u muestras ===\n", kEmulateSide, kEmulateSide, kEmulateTaps);
    size_t failed = 0;
    for (const UINT times : {1u, 4u}) {
        const UINT size = kEmulateSize * times, sizeBits = static_cast<UINT>(std::ilogb(static_cast<double>(size))) << 16;
        std::printf("  textura de %u x %u                | iguales a la CPU | seguidas: ms p50 |  p99   | al azar: ms p50 |  p99   | veredicto\n", size, size);
        for (const auto& v : variants) {
            const std::vector<uint8_t> code = ReadBinary(shaderDir / v.shader);
            D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
            pd.pRootSignature = root.Get();
            pd.CS             = {code.data(), code.size()};
            ComPtr<ID3D12PipelineState> pso;
            Check(g.device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&pso)), "CreateComputePipelineState (emulación)");
            const std::vector<std::vector<uint8_t>> data{RepeatImage(*v.data, v.rowBytes, times)};
            size_t equal = 0, total = 0;
            std::vector<double> ms[2];
            for (const UINT random : {0u, 1u}) {
                const UINT flags = sizeBits | (random << 8);
                if (v.expected) {
                    const auto got = ReadOnGpu(g, root.Get(), pso.Get(), v.format, size / v.texelsPerUnit, data, kEmulateSide / 8, flags | 1);
                    const auto want = FilterImage(*v.expected, size, random != 0);
                    for (size_t i = 0; i < want.size(); ++i) equal += std::memcmp(&got[i], &want[i], 4) == 0;
                    total += want.size();
                }
                if (!software) ReadOnGpu(g, root.Get(), pso.Get(), v.format, size / v.texelsPerUnit, data, kEmulateSide / 8, flags | kEmulateTaps, &ms[random]);
            }
            std::printf("  %s%*s |", v.name, std::max(0, 34 - static_cast<int>(std::string(v.name).size())), "");
            if (v.expected) std::printf(" %15.4f%% |", 100.0 * static_cast<double>(equal) / static_cast<double>(total));
            else            std::printf("                - |");
            for (const auto& t : ms) {
                if (t.empty()) std::printf("                - |      - |");
                else           std::printf(" %15.3f  | %6.3f |", Percentile(t, 0.5), Percentile(t, 0.99));
            }
            const bool pass = !v.mustMatch || equal == total;
            failed += !pass;
            std::printf(" %s\n", !v.mustMatch ? "-" : pass ? "PASS" : "FAIL");
        }
    }
    std::printf("Emulación: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
