// H1, H2 y H3 en un mismo fotograma: ¿cuál pesa más? Se incluye desde main.cpp (--frame).
//
// Sin imitar nada, las ondas y el muestreo de texturas tardan lo mismo. Se mide cada combinación
// de ondas físicas o emuladas (H1), streaming (H2) y muestreo por hardware o en el shader (H3), y se
// comprueba que el tiempo de todo junto es la suma de las partes.
#pragma once

constexpr UINT kFrameWaves   = 150;  // dispatches de divergence.hlsl
constexpr UINT kFrameSamples = 55;   // dispatches de emulate.hlsl, de 1024 x 1024 hilos con 16 muestras
constexpr UINT kFrameMb      = 48;

// Devuelve cuántas combinaciones dan un resultado distinto del esperado.
size_t RunFrame(Gpu& g, const fs::path& shaderDir) {
    const Patterns patterns = MakePatterns();
    const StreamPsos psos = CreateStreamPsos(g, shaderDir);
    D3D12_STATIC_SAMPLER_DESC sd{};
    sd.Filter   = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sd.MaxLOD   = D3D12_FLOAT32_MAX;
    auto root = CreateStreamRootSignature(g.device.Get(), &sd);

    // Por cada forma de muestrear: su textura, y lo que da fuera del fotograma.
    const std::vector<uint8_t> blocks = MakeBlocks({"BC1", DXGI_FORMAT_BC1_UNORM, 8});
    const UINT flags = (static_cast<UINT>(std::ilogb(static_cast<double>(kEmulateSize))) << 16) | kEmulateTaps;
    constexpr UINT64 kSampleBytes = static_cast<UINT64>(kEmulateSide) * kEmulateSide * 16;
    struct Sampling {
        ComPtr<ID3D12PipelineState> pso;
        GpuTexture                  texture;
        std::vector<float>          expected;
    } sampling[2];
    for (int k = 0; k < 2; ++k) {
        const std::vector<uint8_t> code = ReadBinary(shaderDir / (k ? "emulate_amd.cso" : "emulate_hw.cso"));
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = root.Get();
        pd.CS             = {code.data(), code.size()};
        Check(g.device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&sampling[k].pso)), "CreateComputePipelineState (fotograma)");
        const DXGI_FORMAT format = k ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_BC1_UNORM;
        const UINT side = k ? kEmulateSize / 4 : kEmulateSize;
        sampling[k].texture  = UploadTexture(g, format, side, {blocks});
        sampling[k].expected = ReadOnGpu(g, root.Get(), sampling[k].pso.Get(), format, side, {blocks}, kEmulateSide / 8, flags);
    }
    auto output = CreateBuffer(g.device.Get(), kSampleBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                               D3D12_RESOURCE_STATE_COMMON);
    const std::vector<Record> waves[2] = {RunPass(g, psos.physical.Get()), RunPass(g, psos.emulated.Get())};

    std::printf("\n=== Fotograma: %u dispatches de ondas, %u de muestreo y %u MB de texturas, 400 fotogramas (ms) ===\n", kFrameWaves, kFrameSamples, kFrameMb);
    std::printf("  ondas (H1) | muestreo (H3) | streaming (H2)    | GPU p50 |  p99   | fotograma p50 |  p99   | suma de partes | resultado\n");
    const char* streamNames[] = {"nada", "cola directa", "cola de copia"};
    double gpu[2][2][3] = {};
    size_t failed = 0;
    for (int h2 = 0; h2 < 3; ++h2)
        for (int h3 = 0; h3 < 2; ++h3)
            for (int h1 = 0; h1 < 2; ++h1) {
                FrameLoad load;
                std::vector<Record> waveResult;
                load.waveDispatches = kFrameWaves;
                load.waveResult     = &waveResult;
                load.record = [&](ID3D12GraphicsCommandList* list) {
                    ID3D12DescriptorHeap* heaps[] = {sampling[h3].texture.descriptors.Get()};
                    list->SetDescriptorHeaps(1, heaps);
                    list->SetPipelineState(sampling[h3].pso.Get());
                    list->SetComputeRootSignature(root.Get());
                    list->SetComputeRootUnorderedAccessView(0, output->GetGPUVirtualAddress());
                    list->SetComputeRoot32BitConstant(1, flags, 0);
                    list->SetComputeRootDescriptorTable(2, sampling[h3].texture.descriptors->GetGPUDescriptorHandleForHeapStart());
                    D3D12_RESOURCE_BARRIER uav{};
                    uav.Type          = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                    uav.UAV.pResource = output.Get();
                    for (UINT d = 0; d < kFrameSamples; ++d) {
                        list->Dispatch(kEmulateSide / 8, kEmulateSide / 8, 1);
                        list->ResourceBarrier(1, &uav);
                    }
                };
                const StreamStats s = RunStream(g, psos, h1 != 0, h2 == 0 ? 0 : kFrameMb / 4, h2 == 2 ? Policy::CopySameFrame : Policy::Direct,
                                                patterns, nullptr, 0, 0, load);
                const auto samples = ReadBuffer(g, output.Get(), kSampleBytes);
                const bool pass = s.badTiles == 0 && waveResult.size() == waves[h1].size() &&
                                  std::memcmp(waveResult.data(), waves[h1].data(), waveResult.size() * sizeof(Record)) == 0 &&
                                  std::memcmp(samples.data(), sampling[h3].expected.data(), samples.size()) == 0;
                failed += !pass;
                gpu[h1][h3][h2] = s.gpu50;
                const double base = gpu[0][0][0];
                const double sum = base + (gpu[1][0][0] - base) * h1 + (gpu[0][1][0] - base) * h3 + (gpu[0][0][h2] - base);
                std::printf("  %s%*s | %s%*s | %s%*s | %7.2f | %6.2f | %13.2f | %6.2f |", h1 ? "emuladas" : "físicas", h1 ? 2 : 3, "",
                            h3 ? "en el shader" : "hardware", h3 ? 1 : 5, "", streamNames[h2], 17 - static_cast<int>(std::string(streamNames[h2]).size()), "",
                            s.gpu50, s.gpu99, s.cpu50, s.cpu99);
                const bool single = (h1 != 0) + (h3 != 0) + (h2 != 0) < 2;
                if (single) std::printf("              - |");
                else        std::printf(" %7.2f (%+.1f%%) |", sum, (s.gpu50 / sum - 1) * 100);
                std::printf(" %s\n", pass ? "PASS" : "FAIL");
            }
    std::printf("Fotograma: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
