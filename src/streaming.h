// H2: ¿cuánto pesan la memoria y el streaming por PCIe? Se incluye desde main.cpp (--stream).
//
// 1. Datos dinámicos: el mismo shader lee su entrada de 4 MB desde distintos sitios.
// 2. Texturas: cada fotograma sube teselas de 64 KB a una textura de 64 MB, por la cola
//    directa o por la de copia, mientras la GPU ejecuta una carga fija. Al final se relee
//    la textura y se comprueba tesela a tesela.
#pragma once

constexpr UINT kTexSize    = 4096;   // RGBA8: 64 MB
constexpr UINT kTileSide   = 128;    // 128 x 128 x 4 = 64 KB
constexpr UINT kTileBytes  = kTileSide * kTileSide * 4;
constexpr UINT kTilesPerRow = kTexSize / kTileSide;
constexpr UINT kNumTiles   = kTilesPerRow * kTilesPerRow;
constexpr UINT kInFlight   = 3;

double Percentile(std::vector<double> v, double p) {
    std::sort(v.begin(), v.end());
    return v[static_cast<size_t>(p * static_cast<double>(v.size() - 1))];
}

// ------------------------------------------------------ 1. datos dinámicos

// Cada dispatch lee 4 MB de una zona distinta: si fueran siempre los mismos, la L2 de la
// GPU los guardaría y leer por PCIe parecería gratis.
void RunPlacement(Gpu& g, const fs::path& shaderDir, const std::vector<uint32_t>& data) {
    constexpr UINT kReps = 256, kZones = 64;
    const UINT64 bytes = data.size() * sizeof(uint32_t);
    auto pso = CreatePso(g, ReadBinary(shaderDir / "divergence_wave.cso"), "colocación");

    auto fill = [&](ID3D12Resource* r) {
        uint8_t* p = nullptr;
        const D3D12_RANGE noRead{0, 0};
        Check(r->Map(0, &noRead, reinterpret_cast<void**>(&p)), "Map (colocación)");
        for (UINT z = 0; z < kZones; ++z) std::memcpy(p + z * bytes, data.data(), static_cast<size_t>(bytes));
        r->Unmap(0, nullptr);
    };
    auto upload = CreateBuffer(g.device.Get(), bytes * kZones, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE,
                               D3D12_RESOURCE_STATE_GENERIC_READ);
    fill(upload.Get());
    auto vram = CreateBuffer(g.device.Get(), bytes * kZones, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_NONE,
                             D3D12_RESOURCE_STATE_COMMON);
    Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    Check(g.list->Reset(g.allocator.Get(), nullptr), "ID3D12GraphicsCommandList::Reset");
    g.list->CopyResource(vram.Get(), upload.Get());
    Check(g.list->Close(), "ID3D12GraphicsCommandList::Close");
    ID3D12CommandList* fillLists[] = {g.list.Get()};
    g.queue->ExecuteCommandLists(1, fillLists);
    WaitForGpu(g);

    struct Place {
        const char* name;
        ComPtr<ID3D12Resource> buffer;
        bool copy;
    };
    std::vector<Place> places{{"VRAM, ya residente", vram, false},
                              {"CPU (UPLOAD), leída por PCIe", upload, false},
                              {"CPU copiada a VRAM cada vez", vram, true}};
#if defined(NTDDI_WIN11_GE)  // SDK 26100 o posterior
    D3D12_FEATURE_DATA_D3D12_OPTIONS16 o16{};
    const bool gpuUpload = SUCCEEDED(g.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &o16, sizeof(o16))) &&
                           o16.GPUUploadHeapSupported;
    if (gpuUpload) {
        auto direct = CreateBuffer(g.device.Get(), bytes * kZones, D3D12_HEAP_TYPE_GPU_UPLOAD, D3D12_RESOURCE_FLAG_NONE,
                                   D3D12_RESOURCE_STATE_COMMON);
        fill(direct.Get());
        places.push_back({"VRAM escrita por la CPU (GPU_UPLOAD)", direct, false});
    }
#else
    const bool gpuUpload = false;
#endif

    D3D12_QUERY_HEAP_DESC qh{};
    qh.Type  = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qh.Count = 2 * kReps;
    ComPtr<ID3D12QueryHeap> heap;
    Check(g.device->CreateQueryHeap(&qh, IID_PPV_ARGS(&heap)), "CreateQueryHeap");
    UINT64 freq = 0;
    Check(g.queue->GetTimestampFrequency(&freq), "GetTimestampFrequency");

    std::printf("\n=== Datos dinámicos: 4 MB nuevos leídos por el shader (us por dispatch) ===\n");
    const auto original = g.input;
    std::vector<Record> reference;
    for (auto& place : places) {
        g.input = place.buffer;
        const std::vector<Record> result = RunPass(g, pso.Get());
        if (reference.empty()) reference = result;
        const bool same = std::memcmp(reference.data(), result.data(), result.size() * sizeof(Record)) == 0;

        auto output   = CreateBuffer(g.device.Get(), sizeof(Record) * kNumElems, D3D12_HEAP_TYPE_DEFAULT,
                                     D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
        auto readback = CreateBuffer(g.device.Get(), 2 * kReps * sizeof(UINT64), D3D12_HEAP_TYPE_READBACK,
                                     D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
        Check(g.list->Reset(g.allocator.Get(), pso.Get()), "ID3D12GraphicsCommandList::Reset");
        g.list->SetComputeRootSignature(g.rootSignature.Get());
        g.list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
        D3D12_RESOURCE_BARRIER uav{};
        uav.Type          = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        uav.UAV.pResource = output.Get();
        D3D12_RESOURCE_BARRIER b{};
        b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource   = place.buffer.Get();
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        for (UINT i = 0; i < kReps; ++i) {
            const UINT64 offset = (i % kZones) * bytes;
            g.list->SetComputeRootShaderResourceView(0, place.buffer->GetGPUVirtualAddress() + offset);
            g.list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * i);
            if (place.copy) {
                b.Transition.StateBefore = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
                b.Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_DEST;
                if (i > 0) g.list->ResourceBarrier(1, &b);  // la primera vez está en COMMON
                g.list->CopyBufferRegion(place.buffer.Get(), offset, upload.Get(), offset, bytes);
                std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
                g.list->ResourceBarrier(1, &b);
            }
            g.list->Dispatch(kNumGroups, 1, 1);
            g.list->ResourceBarrier(1, &uav);
            g.list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * i + 1);
        }
        g.list->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2 * kReps, readback.Get(), 0);
        Check(g.list->Close(), "ID3D12GraphicsCommandList::Close");
        ID3D12CommandList* lists[] = {g.list.Get()};
        g.queue->ExecuteCommandLists(1, lists);
        WaitForGpu(g);

        void* p = nullptr;
        Check(readback->Map(0, nullptr, &p), "Map (timestamps)");
        const UINT64* t = static_cast<const UINT64*>(p);
        std::vector<double> us;
        for (UINT i = kZones; i < kReps; ++i)
            us.push_back(static_cast<double>(t[2 * i + 1] - t[2 * i]) * 1e6 / static_cast<double>(freq));
        readback->Unmap(0, nullptr);
        std::printf("  %s: p50 %.2f, p99 %.2f (resultado %s)\n", place.name, Percentile(us, 0.5), Percentile(us, 0.99),
                    same ? "igual" : "DISTINTO");
    }
    if (!gpuUpload) std::printf("  VRAM escrita por la CPU (GPU_UPLOAD): OMITIDA (el runtime no la admite)\n");
    g.input = original;
}

// ------------------------------------------------------------ 2. texturas

struct StreamStats {
    double gpu50, gpu99, cpu50, cpu99;
    size_t badTiles;
};

StreamStats RunStream(Gpu& g, ID3D12PipelineState* pso, UINT dispatches, UINT tilesPerFrame, bool copyQueue,
                      const std::vector<uint8_t>& source) {
    constexpr UINT kWarmup = 60, kFrames = 400;
    ID3D12Device* dev = g.device.Get();

    ComPtr<ID3D12CommandQueue> copy;
    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    Check(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&copy)), "CreateCommandQueue (copia)");
    ComPtr<ID3D12Fence> directFence, copyFence;
    Check(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&directFence)), "CreateFence");
    Check(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&copyFence)), "CreateFence");

    D3D12_HEAP_PROPERTIES hp{};
    hp.Type             = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1;
    hp.VisibleNodeMask  = 1;
    D3D12_RESOURCE_DESC td{};
    td.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width            = kTexSize;
    td.Height           = kTexSize;
    td.DepthOrArraySize = 1;
    td.MipLevels        = 1;
    td.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    ComPtr<ID3D12Resource> texture;
    Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                       IID_PPV_ARGS(&texture)),
          "CreateCommittedResource (textura)");
    auto output = CreateBuffer(dev, sizeof(Record) * kNumElems, D3D12_HEAP_TYPE_DEFAULT,
                               D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);

    struct Frame {
        ComPtr<ID3D12CommandAllocator>    directAlloc, copyAlloc;
        ComPtr<ID3D12GraphicsCommandList> directList, copyList;
        ComPtr<ID3D12Resource>            upload;
        uint8_t*                          mapped     = nullptr;
        UINT64                            fenceValue = 0;
    } frames[kInFlight];
    for (auto& f : frames) {
        Check(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.directAlloc)), "CreateCommandAllocator");
        Check(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COPY, IID_PPV_ARGS(&f.copyAlloc)), "CreateCommandAllocator");
        Check(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, f.directAlloc.Get(), nullptr, IID_PPV_ARGS(&f.directList)), "CreateCommandList");
        Check(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COPY, f.copyAlloc.Get(), nullptr, IID_PPV_ARGS(&f.copyList)), "CreateCommandList");
        Check(f.directList->Close(), "Close");
        Check(f.copyList->Close(), "Close");
        f.upload = CreateBuffer(dev, std::max<UINT64>(1, tilesPerFrame) * kTileBytes, D3D12_HEAP_TYPE_UPLOAD,
                                D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
        const D3D12_RANGE noRead{0, 0};
        Check(f.upload->Map(0, &noRead, reinterpret_cast<void**>(&f.mapped)), "Map (subida)");
    }

    const UINT total = kWarmup + kFrames;
    D3D12_QUERY_HEAP_DESC qh{};
    qh.Type  = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qh.Count = 2 * total;
    ComPtr<ID3D12QueryHeap> heap;
    Check(dev->CreateQueryHeap(&qh, IID_PPV_ARGS(&heap)), "CreateQueryHeap");
    auto stamps = CreateBuffer(dev, 2 * total * sizeof(UINT64), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE,
                               D3D12_RESOURCE_STATE_COPY_DEST);
    UINT64 freq = 0;
    Check(g.queue->GetTimestampFrequency(&freq), "GetTimestampFrequency");

    auto waitFor = [&](ID3D12Fence* fence, UINT64 value) {
        if (fence->GetCompletedValue() >= value) return;
        Check(fence->SetEventOnCompletion(value, g.fenceEvent), "SetEventOnCompletion");
        WaitForSingleObject(g.fenceEvent, INFINITE);
    };
    // Contenido de una tesela: un trozo del bloque aleatorio que depende del fotograma.
    auto offsetOf = [&](UINT frame, UINT tile) {
        return (static_cast<size_t>(Hash(frame * 4099u + tile)) % (source.size() / 256)) * 256 % (source.size() - kTileBytes);
    };
    auto recordCopies = [&](ID3D12GraphicsCommandList* list, const Frame& f, UINT first) {
        for (UINT i = 0; i < tilesPerFrame; ++i) {
            const UINT tile = (first + i) % kNumTiles;
            D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
            dst.pResource = texture.Get();
            dst.Type      = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.pResource = f.upload.Get();
            src.Type      = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset    = static_cast<UINT64>(i) * kTileBytes;
            src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, kTileSide, kTileSide, 1, kTileSide * 4};
            list->CopyTextureRegion(&dst, (tile % kTilesPerRow) * kTileSide, (tile / kTilesPerRow) * kTileSide, 0, &src, nullptr);
        }
    };

    std::vector<int64_t> lastFrame(kNumTiles, -1);
    std::vector<double> cpuMs;
    LARGE_INTEGER qpf, previous{};
    QueryPerformanceFrequency(&qpf);
    for (UINT n = 0; n < total; ++n) {
        Frame& f = frames[n % kInFlight];
        waitFor(directFence.Get(), f.fenceValue);
        waitFor(copyFence.Get(), f.fenceValue);
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        if (n > kWarmup)
            cpuMs.push_back(static_cast<double>(now.QuadPart - previous.QuadPart) * 1e3 / static_cast<double>(qpf.QuadPart));
        previous = now;

        const UINT first = static_cast<UINT>(static_cast<UINT64>(n) * tilesPerFrame % kNumTiles);
        for (UINT i = 0; i < tilesPerFrame; ++i) {
            const UINT tile = (first + i) % kNumTiles;
            std::memcpy(f.mapped + static_cast<size_t>(i) * kTileBytes, source.data() + offsetOf(n, tile), kTileBytes);
            lastFrame[tile] = n;
        }

        const UINT64 value = n + 1;
        if (copyQueue) {
            Check(f.copyAlloc->Reset(), "Reset");
            Check(f.copyList->Reset(f.copyAlloc.Get(), nullptr), "Reset");
            recordCopies(f.copyList.Get(), f, first);
            Check(f.copyList->Close(), "Close");
            ID3D12CommandList* lists[] = {f.copyList.Get()};
            copy->ExecuteCommandLists(1, lists);
            // El fotograma usa lo que se subió en el anterior, como un sistema de streaming real.
            if (n > 0) Check(g.queue->Wait(copyFence.Get(), n), "Wait");
        }
        Check(copy->Signal(copyFence.Get(), value), "Signal");

        Check(f.directAlloc->Reset(), "Reset");
        Check(f.directList->Reset(f.directAlloc.Get(), pso), "Reset");
        f.directList->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * n);
        if (!copyQueue && tilesPerFrame > 0) {
            D3D12_RESOURCE_BARRIER b{};
            b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource   = texture.Get();
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
            b.Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_DEST;
            f.directList->ResourceBarrier(1, &b);
            recordCopies(f.directList.Get(), f, first);
            std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
            f.directList->ResourceBarrier(1, &b);
        }
        f.directList->SetComputeRootSignature(g.rootSignature.Get());
        f.directList->SetComputeRootShaderResourceView(0, g.input->GetGPUVirtualAddress());
        f.directList->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
        D3D12_RESOURCE_BARRIER uav{};
        uav.Type          = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        uav.UAV.pResource = output.Get();
        for (UINT d = 0; d < dispatches; ++d) {
            f.directList->Dispatch(kNumGroups, 1, 1);
            f.directList->ResourceBarrier(1, &uav);
        }
        f.directList->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * n + 1);
        f.directList->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * n, 2, stamps.Get(), 2 * n * sizeof(UINT64));
        Check(f.directList->Close(), "Close");
        ID3D12CommandList* lists[] = {f.directList.Get()};
        g.queue->ExecuteCommandLists(1, lists);
        Check(g.queue->Signal(directFence.Get(), value), "Signal");
        f.fenceValue = value;
    }
    waitFor(directFence.Get(), total);
    waitFor(copyFence.Get(), total);
    Check(dev->GetDeviceRemovedReason(), "Dispositivo eliminado (device removed)");

    StreamStats s{};
    void* p = nullptr;
    Check(stamps->Map(0, nullptr, &p), "Map (timestamps)");
    const UINT64* t = static_cast<const UINT64*>(p);
    std::vector<double> gpuMs;
    for (UINT n = kWarmup; n < total; ++n)
        gpuMs.push_back(static_cast<double>(t[2 * n + 1] - t[2 * n]) * 1e3 / static_cast<double>(freq));
    stamps->Unmap(0, nullptr);
    s.gpu50 = Percentile(gpuMs, 0.5);
    s.gpu99 = Percentile(gpuMs, 0.99);
    s.cpu50 = Percentile(cpuMs, 0.5);
    s.cpu99 = Percentile(cpuMs, 0.99);

    // Relee la textura entera y compara cada tesela con lo último que se escribió.
    if (tilesPerFrame > 0) {
        auto readback = CreateBuffer(dev, static_cast<UINT64>(kTexSize) * kTexSize * 4, D3D12_HEAP_TYPE_READBACK,
                                     D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        Check(g.allocator->Reset(), "Reset");
        Check(g.list->Reset(g.allocator.Get(), nullptr), "Reset");
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        src.pResource = texture.Get();
        src.Type      = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = readback.Get();
        dst.Type      = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, kTexSize, kTexSize, 1, kTexSize * 4};
        g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Check(g.list->Close(), "Close");
        ID3D12CommandList* lists[] = {g.list.Get()};
        g.queue->ExecuteCommandLists(1, lists);
        WaitForGpu(g);
        Check(readback->Map(0, nullptr, &p), "Map (textura)");
        const uint8_t* pixels = static_cast<const uint8_t*>(p);
        for (UINT tile = 0; tile < kNumTiles; ++tile) {
            if (lastFrame[tile] < 0) continue;
            const uint8_t* want = source.data() + offsetOf(static_cast<UINT>(lastFrame[tile]), tile);
            bool ok = true;
            for (UINT row = 0; row < kTileSide && ok; ++row) {
                const size_t y = static_cast<size_t>(tile / kTilesPerRow) * kTileSide + row;
                const size_t x = static_cast<size_t>(tile % kTilesPerRow) * kTileSide;
                ok = std::memcmp(pixels + (y * kTexSize + x) * 4, want + static_cast<size_t>(row) * kTileSide * 4, kTileSide * 4) == 0;
            }
            s.badTiles += !ok;
        }
        readback->Unmap(0, nullptr);
    }
    return s;
}

// Devuelve cuántas teselas llegaron mal.
size_t RunStreaming(Gpu& g, const fs::path& shaderDir, const std::vector<uint32_t>& input) {
    RunPlacement(g, shaderDir, input);

    std::vector<uint8_t> source(64u << 20);
    for (size_t i = 0; i < source.size(); i += 4) {
        const uint32_t h = Hash(static_cast<uint32_t>(i));
        std::memcpy(source.data() + i, &h, 4);
    }
    auto physical = CreatePso(g, ReadBinary(shaderDir / "divergence_wave.cso"), "carga física");
    auto emulated = CreatePso(g, ReadBinary(shaderDir / "divergence_logical64.cso"), "carga emulada");
    constexpr UINT kDispatches = 70;

    size_t bad = 0;
    std::printf("\n=== Streaming: %u dispatches de divergencia por fotograma, 400 fotogramas (ms) ===\n", kDispatches);
    std::printf("  carga    | cola    | MB/fot. | GPU p50 |  p99   | fotograma p50 |  p99   | teselas mal\n");
    for (const bool emu : {false, true}) {
        for (const bool copyQueue : {false, true}) {
            for (const UINT mb : {0u, 1u, 4u, 16u, 64u}) {
                if (mb == 0 && copyQueue) continue;  // sin copias las dos colas son el mismo caso
                const StreamStats s = RunStream(g, emu ? emulated.Get() : physical.Get(), kDispatches, mb * 16, copyQueue, source);
                bad += s.badTiles;
                std::printf("  %-8s | %-7s | %7u | %7.2f | %6.2f | %13.2f | %6.2f | %zu\n", emu ? "emulada" : "física",
                            mb == 0 ? "-" : copyQueue ? "copia" : "directa", mb, s.gpu50, s.gpu99, s.cpu50, s.cpu99, s.badTiles);
            }
        }
    }
    std::printf("Streaming: %s (%zu teselas mal)\n", bad == 0 ? "PASS" : "FAIL", bad);
    return bad;
}
