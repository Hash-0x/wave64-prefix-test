// H2: ¿cuánto pesan la memoria y el streaming por PCIe? Se incluye desde main.cpp (--stream, --disk).
//
// 1. Datos dinámicos: el mismo shader lee su entrada de 4 MB desde distintos sitios.
// 2. Texturas: cada fotograma sube teselas de 64 KB a una textura de 64 capas de 4 MB, un
//    shader lee 16 capas y la GPU ejecuta una carga fija. El shader suma cada tesela que
//    lee y la CPU comprueba, fotograma a fotograma, que veía el contenido correcto.
// 3. Disco: lo mismo, con teselas leídas al azar de un archivo (--disk).
#pragma once

constexpr UINT kSliceSide     = 1024;  // RGBA8: 4 MB por capa
constexpr UINT kSlices        = 64;    // debe coincidir con stream_read.hlsl
constexpr UINT kReadSlices    = 16;    // 64 MB leídos por fotograma
constexpr UINT kTileSide      = 128;   // 128 x 128 x 4 = 64 KB
constexpr UINT kTileBytes     = kTileSide * kTileSide * 4;
constexpr UINT kTilesPerRow   = kSliceSide / kTileSide;
constexpr UINT kTilesPerSlice = kTilesPerRow * kTilesPerRow;
constexpr UINT kReadTiles     = kReadSlices * kTilesPerSlice;
constexpr UINT kPatterns      = 1024;  // 64 MB de contenidos posibles
constexpr UINT kInFlight      = 3;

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

enum class Policy { Direct, CopySameFrame, CopyNextFrame };

struct Patterns {
    std::vector<uint8_t>  bytes;  // kPatterns teselas
    std::vector<uint32_t> sums;
};

// Suma de control de una tesela. Debe coincidir con stream_read.hlsl.
uint32_t TileSum(const uint8_t* tile) {
    uint32_t sum = 0;
    for (uint32_t i = 0; i < kTileSide * kTileSide; ++i) {
        uint32_t word;
        std::memcpy(&word, tile + i * 4, 4);
        sum += word ^ (i * 0x9E3779B1u);
    }
    return sum;
}

Patterns MakePatterns() {
    Patterns p{std::vector<uint8_t>(static_cast<size_t>(kPatterns) * kTileBytes), std::vector<uint32_t>(kPatterns)};
    for (size_t i = 0; i < p.bytes.size(); i += 4) {
        const uint32_t h = Hash(static_cast<uint32_t>(i));
        std::memcpy(p.bytes.data() + i, &h, 4);
    }
    for (uint32_t k = 0; k < kPatterns; ++k) p.sums[k] = TileSum(p.bytes.data() + static_cast<size_t>(k) * kTileBytes);
    return p;
}

#include "disk.h"

// Copia a la CPU un búfer que la GPU ya ha terminado de escribir.
std::vector<uint8_t> ReadBuffer(Gpu& g, ID3D12Resource* buffer, UINT64 bytes) {
    auto readback = CreateBuffer(g.device.Get(), bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    Check(g.list->Reset(g.allocator.Get(), nullptr), "ID3D12GraphicsCommandList::Reset");
    g.list->CopyBufferRegion(readback.Get(), 0, buffer, 0, bytes);  // desde COMMON se promociona sola
    Check(g.list->Close(), "ID3D12GraphicsCommandList::Close");
    ID3D12CommandList* lists[] = {g.list.Get()};
    g.queue->ExecuteCommandLists(1, lists);
    WaitForGpu(g);
    void* p = nullptr;
    Check(readback->Map(0, nullptr, &p), "Map (copia)");
    std::vector<uint8_t> out(static_cast<size_t>(bytes));
    std::memcpy(out.data(), p, out.size());
    const D3D12_RANGE none{0, 0};
    readback->Unmap(0, &none);
    return out;
}

struct StreamStats {
    double gpu50, gpu99, cpu50, cpu99;
    double issue50, wait50, wait99;  // disco: pedir las lecturas y esperarlas
    size_t lateFrames;               // más de un 5 % por encima del periodo
    size_t badTiles, checkedTiles;
};

ComPtr<ID3D12RootSignature> CreateStreamRootSignature(ID3D12Device* dev, const D3D12_STATIC_SAMPLER_DESC* samplers = nullptr, UINT count = 1, UINT space = 0) {
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType      = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER params[3] = {};
    params[0].ParameterType                       = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[1].ParameterType                       = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants.Num32BitValues            = 1;
    params[1].Constants.RegisterSpace             = space;
    params[2].ParameterType                       = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable.NumDescriptorRanges = 1;
    params[2].DescriptorTable.pDescriptorRanges   = &range;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters     = 3;
    desc.pParameters       = params;
    desc.NumStaticSamplers = samplers ? count : 0;
    desc.pStaticSamplers   = samplers;
    ComPtr<ID3DBlob> blob, error;
    Check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error), "D3D12SerializeRootSignature");
    ComPtr<ID3D12RootSignature> root;
    Check(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)), "CreateRootSignature");
    return root;
}

constexpr UINT kDispatches = 70;

struct StreamPsos {
    ComPtr<ID3D12PipelineState> physical, emulated, read;
    ComPtr<ID3D12RootSignature> readRoot;
};

StreamPsos CreateStreamPsos(Gpu& g, const fs::path& shaderDir) {
    StreamPsos p;
    p.physical = CreatePso(g, ReadBinary(shaderDir / "divergence_wave.cso"), "carga física");
    p.emulated = CreatePso(g, ReadBinary(shaderDir / "divergence_logical64.cso"), "carga emulada");
    p.readRoot = CreateStreamRootSignature(g.device.Get());
    const std::vector<uint8_t> code = ReadBinary(shaderDir / "stream_read.cso");
    D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = p.readRoot.Get();
    pd.CS             = {code.data(), code.size()};
    Check(g.device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&p.read)), "CreateComputePipelineState (lectura)");
    return p;
}

// Lo que --frame añade a cada fotograma: más dispatches de ondas y otro trabajo detrás.
struct FrameLoad {
    UINT                                            waveDispatches = kDispatches;
    std::function<void(ID3D12GraphicsCommandList*)> record;
    std::vector<Record>*                            waveResult = nullptr;  // lo último que escribieron las ondas
};

// Sin disco, los datos salen de patterns. Con disco, cada tesela se pide con `ahead`
// fotogramas de antelación (0: se pide y se espera en el mismo). Con periodMs, ningún
// fotograma empieza antes de ese tiempo desde el anterior.
StreamStats RunStream(Gpu& g, const StreamPsos& psos, bool emu, UINT slicesPerFrame, Policy policy,
                      const Patterns& patterns, DiskFile* disk = nullptr, UINT ahead = 0, double periodMs = 0,
                      const FrameLoad& extra = {}) {
    ID3D12PipelineState* load = emu ? psos.emulated.Get() : psos.physical.Get();
    const std::vector<uint32_t>& sums = disk ? disk->sums : patterns.sums;
    constexpr UINT kWarmup = 60, kFrames = 400;
    ID3D12Device* dev = g.device.Get();
    const bool copyQueue = policy != Policy::Direct;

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
    td.Width            = kSliceSide;
    td.Height           = kSliceSide;
    td.DepthOrArraySize = static_cast<UINT16>(kSlices);
    td.MipLevels        = 1;
    td.Format           = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    td.SampleDesc.Count = 1;
    ComPtr<ID3D12Resource> texture;
    Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                       IID_PPV_ARGS(&texture)),
          "CreateCommittedResource (textura)");
    D3D12_DESCRIPTOR_HEAP_DESC dh{};
    dh.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    dh.NumDescriptors = 1;
    dh.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    Check(dev->CreateDescriptorHeap(&dh, IID_PPV_ARGS(&descriptors)), "CreateDescriptorHeap");
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format                   = DXGI_FORMAT_R8G8B8A8_UINT;
    sv.ViewDimension            = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    sv.Shader4ComponentMapping  = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2DArray.MipLevels = 1;
    sv.Texture2DArray.ArraySize = kSlices;
    dev->CreateShaderResourceView(texture.Get(), &sv, descriptors->GetCPUDescriptorHandleForHeapStart());

    auto output = CreateBuffer(dev, sizeof(Record) * kNumElems, D3D12_HEAP_TYPE_DEFAULT,
                               D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
    constexpr UINT64 kSumBytes = kReadTiles * sizeof(uint32_t);
    auto zeros = CreateBuffer(dev, kSumBytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);

    const UINT tilesPerFrame = slicesPerFrame * kTilesPerSlice;
    const D3D12_RANGE noRead{0, 0};
    struct Frame {
        ComPtr<ID3D12CommandAllocator>    directAlloc, copyAlloc;
        ComPtr<ID3D12GraphicsCommandList> directList, copyList;
        ComPtr<ID3D12Resource>            sums, sumsRead;
        UINT64                            fenceValue = 0;
        std::vector<int64_t>              expected;  // contenido de cada tesela leída; -1 = nunca escrita
    } frames[kInFlight];
    for (auto& f : frames) {
        Check(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.directAlloc)), "CreateCommandAllocator");
        Check(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COPY, IID_PPV_ARGS(&f.copyAlloc)), "CreateCommandAllocator");
        Check(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, f.directAlloc.Get(), nullptr, IID_PPV_ARGS(&f.directList)), "CreateCommandList");
        Check(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COPY, f.copyAlloc.Get(), nullptr, IID_PPV_ARGS(&f.copyList)), "CreateCommandList");
        Check(f.directList->Close(), "Close");
        Check(f.copyList->Close(), "Close");
        f.sums     = CreateBuffer(dev, kSumBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
        f.sumsRead = CreateBuffer(dev, kSumBytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    }
    struct Upload {
        ComPtr<ID3D12Resource> buffer;
        uint8_t*               mapped = nullptr;
        DiskFile::Batch        reads;
    };
    std::vector<Upload> uploads(kInFlight + ahead);
    for (auto& u : uploads) {
        u.buffer = CreateBuffer(dev, std::max<UINT64>(1, tilesPerFrame) * kTileBytes, D3D12_HEAP_TYPE_UPLOAD,
                                D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
        Check(u.buffer->Map(0, &noRead, reinterpret_cast<void**>(&u.mapped)), "Map (subida)");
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
    auto transition = [](ID3D12GraphicsCommandList* list, ID3D12Resource* r, UINT sub, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource   = r;
        b.Transition.Subresource = sub;
        b.Transition.StateBefore = before;
        b.Transition.StateAfter  = after;
        list->ResourceBarrier(1, &b);
    };
    auto recordCopies = [&](ID3D12GraphicsCommandList* list, const Upload& u, UINT firstSlice) {
        for (UINT i = 0; i < tilesPerFrame; ++i) {
            const UINT slice = (firstSlice + i / kTilesPerSlice) % kSlices, tile = i % kTilesPerSlice;
            D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
            dst.pResource        = texture.Get();
            dst.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = slice;
            src.pResource        = u.buffer.Get();
            src.Type             = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset    = static_cast<UINT64>(i) * kTileBytes;
            src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_TYPELESS, kTileSide, kTileSide, 1, kTileSide * 4};
            list->CopyTextureRegion(&dst, (tile % kTilesPerRow) * kTileSide, (tile / kTilesPerRow) * kTileSide, 0, &src, nullptr);
        }
    };

    StreamStats s{};
    auto verify = [&](Frame& f) {
        if (f.expected.empty()) return;
        const uint32_t* got = nullptr;
        Check(f.sumsRead->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint32_t**>(&got))), "Map (sumas)");
        for (UINT t = 0; t < kReadTiles; ++t) {
            if (f.expected[t] < 0) continue;
            ++s.checkedTiles;
            s.badTiles += got[t] != sums[static_cast<size_t>(f.expected[t])];
        }
        f.sumsRead->Unmap(0, &noRead);
        f.expected.clear();
    };

    auto tileFor = [&](UINT n, UINT i) { return Hash(n * 4099u + i) % static_cast<UINT>(sums.size()); };
    auto requestReads = [&](UINT n) {
        Upload& u = uploads[n % uploads.size()];
        for (UINT i = 0; i < tilesPerFrame; ++i)
            disk->Read(u.reads, static_cast<UINT64>(tileFor(n, i)) * kTileBytes, kTileBytes, u.mapped + static_cast<size_t>(i) * kTileBytes);
    };
    if (disk)
        for (UINT n = 0; n < ahead; ++n) requestReads(n);

    std::vector<int64_t> content(static_cast<size_t>(kSlices) * kTilesPerSlice, -1);
    std::vector<double> cpuMs, issueMs, waitMs;
    LARGE_INTEGER qpf, previous{};
    QueryPerformanceFrequency(&qpf);
    auto msBetween = [&](const LARGE_INTEGER& a, const LARGE_INTEGER& b) {
        return static_cast<double>(b.QuadPart - a.QuadPart) * 1e3 / static_cast<double>(qpf.QuadPart);
    };
    for (UINT n = 0; n < total; ++n) {
        Frame& f = frames[n % kInFlight];
        waitFor(directFence.Get(), f.fenceValue);
        waitFor(copyFence.Get(), f.fenceValue);
        verify(f);
        LARGE_INTEGER now;
        do QueryPerformanceCounter(&now);  // espera activa: Sleep no tiene precisión suficiente
        while (msBetween(previous, now) < periodMs);
        if (n > kWarmup) cpuMs.push_back(msBetween(previous, now));
        previous = now;

        // Se escriben las capas siguientes a las del fotograma anterior. Con «fotograma
        // siguiente» se leen las 16 anteriores a estas; si no, las 16 que acaban en estas.
        const UINT firstWrite = static_cast<UINT>(static_cast<UINT64>(n) * slicesPerFrame % kSlices);
        const UINT lastRead   = firstWrite + (policy == Policy::CopyNextFrame ? 0 : slicesPerFrame);
        const UINT firstRead  = (lastRead + kSlices - kReadSlices) % kSlices;
        auto snapshot = [&] {
            f.expected.resize(kReadTiles);
            for (UINT t = 0; t < kReadTiles; ++t)
                f.expected[t] = content[static_cast<size_t>((firstRead + t / kTilesPerSlice) % kSlices) * kTilesPerSlice + t % kTilesPerSlice];
        };
        if (policy == Policy::CopyNextFrame) snapshot();
        // Este búfer lo usó por última vez el fotograma n - kInFlight, que ya ha terminado; el
        // de n + ahead, también.
        Upload& u = uploads[n % uploads.size()];
        if (disk) {
            LARGE_INTEGER a, b, c;
            QueryPerformanceCounter(&a);
            if (n + ahead < total) requestReads(n + ahead);
            QueryPerformanceCounter(&b);
            disk->Wait(u.reads);
            QueryPerformanceCounter(&c);
            if (n >= kWarmup && n + ahead < total) {
                issueMs.push_back(msBetween(a, b));
                waitMs.push_back(msBetween(b, c));
            }
        }
        for (UINT i = 0; i < tilesPerFrame; ++i) {
            const UINT tile = tileFor(n, i);
            if (!disk)
                std::memcpy(u.mapped + static_cast<size_t>(i) * kTileBytes,
                            patterns.bytes.data() + static_cast<size_t>(tile) * kTileBytes, kTileBytes);
            content[static_cast<size_t>((firstWrite + i / kTilesPerSlice) % kSlices) * kTilesPerSlice + i % kTilesPerSlice] = tile;
        }
        if (policy != Policy::CopyNextFrame) snapshot();

        const UINT64 value = n + 1;
        if (copyQueue) {
            Check(f.copyAlloc->Reset(), "Reset");
            Check(f.copyList->Reset(f.copyAlloc.Get(), nullptr), "Reset");
            recordCopies(f.copyList.Get(), u, firstWrite);
            Check(f.copyList->Close(), "Close");
            ID3D12CommandList* lists[] = {f.copyList.Get()};
            copy->ExecuteCommandLists(1, lists);
        }
        Check(copy->Signal(copyFence.Get(), value), "Signal");
        if (policy == Policy::CopySameFrame) Check(g.queue->Wait(copyFence.Get(), value), "Wait");
        if (policy == Policy::CopyNextFrame && n > 0) Check(g.queue->Wait(copyFence.Get(), value - 1), "Wait");

        ID3D12GraphicsCommandList* list = f.directList.Get();
        Check(f.directAlloc->Reset(), "Reset");
        Check(list->Reset(f.directAlloc.Get(), psos.read.Get()), "Reset");
        list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * n);
        if (!copyQueue) {
            for (UINT i = 0; i < slicesPerFrame; ++i)
                transition(list, texture.Get(), (firstWrite + i) % kSlices, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
            recordCopies(list, u, firstWrite);
            for (UINT i = 0; i < slicesPerFrame; ++i)
                transition(list, texture.Get(), (firstWrite + i) % kSlices, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        list->CopyBufferRegion(f.sums.Get(), 0, zeros.Get(), 0, kSumBytes);
        transition(list, f.sums.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        ID3D12DescriptorHeap* heaps[] = {descriptors.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(psos.readRoot.Get());
        list->SetComputeRootUnorderedAccessView(0, f.sums->GetGPUVirtualAddress());
        list->SetComputeRoot32BitConstant(1, firstRead, 0);
        list->SetComputeRootDescriptorTable(2, descriptors->GetGPUDescriptorHandleForHeapStart());
        list->Dispatch(kSliceSide / 16, kSliceSide / 16, kReadSlices);
        transition(list, f.sums.Get(), 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(f.sumsRead.Get(), 0, f.sums.Get(), 0, kSumBytes);

        list->SetPipelineState(load);
        list->SetComputeRootSignature(g.rootSignature.Get());
        list->SetComputeRootShaderResourceView(0, g.input->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
        D3D12_RESOURCE_BARRIER uav{};
        uav.Type          = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        uav.UAV.pResource = output.Get();
        for (UINT d = 0; d < extra.waveDispatches; ++d) {
            list->Dispatch(kNumGroups, 1, 1);
            list->ResourceBarrier(1, &uav);
        }
        if (extra.record) extra.record(list);
        if (!copyQueue)
            for (UINT i = 0; i < slicesPerFrame; ++i)
                transition(list, texture.Get(), (firstWrite + i) % kSlices, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
        list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * n + 1);
        list->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * n, 2, stamps.Get(), 2 * n * sizeof(UINT64));
        Check(list->Close(), "Close");
        ID3D12CommandList* lists[] = {list};
        g.queue->ExecuteCommandLists(1, lists);
        Check(g.queue->Signal(directFence.Get(), value), "Signal");
        f.fenceValue = value;
    }
    waitFor(directFence.Get(), total);
    waitFor(copyFence.Get(), total);
    Check(dev->GetDeviceRemovedReason(), "Dispositivo eliminado (device removed)");
    for (auto& f : frames) verify(f);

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
    if (disk) {
        s.issue50 = Percentile(issueMs, 0.5);
        s.wait50  = Percentile(waitMs, 0.5);
        s.wait99  = Percentile(waitMs, 0.99);
    }
    for (const double ms : cpuMs) s.lateFrames += periodMs > 0 && ms > periodMs * 1.05;
    if (extra.waveResult) {
        const auto bytes = ReadBuffer(g, output.Get(), sizeof(Record) * kNumElems);
        extra.waveResult->resize(kNumElems);
        std::memcpy(extra.waveResult->data(), bytes.data(), bytes.size());
    }
    return s;
}

// Devuelve cuántas teselas leyó mal el shader.
size_t RunStreaming(Gpu& g, const fs::path& shaderDir, const std::vector<uint32_t>& input) {
    RunPlacement(g, shaderDir, input);

    const Patterns patterns = MakePatterns();
    const StreamPsos psos = CreateStreamPsos(g, shaderDir);

    size_t bad = 0, checked = 0;
    std::printf("\n=== Streaming: 64 MB de textura leídos y %u dispatches por fotograma, 400 fotogramas (ms) ===\n", kDispatches);
    std::printf("  carga    | política             | MB/fot. | GPU p50 |  p99   | fotograma p50 |  p99   | teselas mal\n");
    const std::pair<Policy, const char*> policies[] = {{Policy::Direct, "directa"},
                                                       {Policy::CopySameFrame, "copia, mismo fot."},
                                                       {Policy::CopyNextFrame, "copia, siguiente"}};
    for (const bool emu : {false, true}) {
        for (const auto& policy : policies) {
            for (const UINT mb : {0u, 4u, 16u, 64u}) {
                if (mb == 0 && policy.first != Policy::Direct) continue;  // sin copias es el mismo caso
                const StreamStats s = RunStream(g, psos, emu, mb / 4, policy.first, patterns);
                bad += s.badTiles;
                checked += s.checkedTiles;
                std::printf("  %-8s | %-20s | %7u | %7.2f | %6.2f | %13.2f | %6.2f | %zu\n", emu ? "emulada" : "física",
                            mb == 0 ? "-" : policy.second, mb, s.gpu50, s.gpu99, s.cpu50, s.cpu99, s.badTiles);
            }
        }
    }
    std::printf("Streaming: %s (%zu teselas mal de %zu comprobadas)\n", bad == 0 ? "PASS" : "FAIL", bad, checked);
    return bad;
}

// ------------------------------------------------------------------ 3. disco

// Velocidad del disco leyendo directamente al búfer de subida: lotes de `count` peticiones.
void MeasureDisk(DiskFile& disk, uint8_t* dst, const char* name, UINT count, DWORD bytes, UINT batches) {
    LARGE_INTEGER qpf, a, b, c;
    QueryPerformanceFrequency(&qpf);
    const UINT zones = static_cast<UINT>(static_cast<UINT64>(DiskFile::kTiles) * kTileBytes / bytes);
    std::vector<double> issueMs, totalMs;
    double sum = 0;
    for (UINT n = 0; n < batches; ++n) {
        DiskFile::Batch batch;
        QueryPerformanceCounter(&a);
        for (UINT i = 0; i < count; ++i)
            disk.Read(batch, static_cast<UINT64>(Hash(n * 4099u + i) % zones) * bytes, bytes, dst + static_cast<size_t>(i) * bytes);
        QueryPerformanceCounter(&b);
        disk.Wait(batch);
        QueryPerformanceCounter(&c);
        issueMs.push_back(static_cast<double>(b.QuadPart - a.QuadPart) * 1e3 / static_cast<double>(qpf.QuadPart));
        totalMs.push_back(static_cast<double>(c.QuadPart - a.QuadPart) * 1e3 / static_cast<double>(qpf.QuadPart));
        sum += totalMs.back();
    }
    std::printf("  %-28s | %7.3f | %7.3f | %13.3f | %5.2f\n", name, Percentile(totalMs, 0.5), Percentile(totalMs, 0.99),
                Percentile(issueMs, 0.5), static_cast<double>(count) * bytes * batches / sum / 1e6);
}

// Devuelve cuántas teselas leyó mal el shader.
size_t RunDisk(Gpu& g, const fs::path& shaderDir, const fs::path& dir) {
    const Patterns patterns = MakePatterns();
    const StreamPsos psos = CreateStreamPsos(g, shaderDir);
    std::printf("\nCreando un archivo temporal de 2 GB en %s\n", dir.string().c_str());
    DiskFile disk(dir, patterns.bytes);

    auto upload = CreateBuffer(g.device.Get(), 64ull << 20, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE,
                               D3D12_RESOURCE_STATE_GENERIC_READ);
    uint8_t* mapped = nullptr;
    const D3D12_RANGE noRead{0, 0};
    Check(upload->Map(0, &noRead, reinterpret_cast<void**>(&mapped)), "Map (disco)");
    std::printf("\n=== Disco, sin caché de Windows (ms por lote) ===\n");
    std::printf("  lote                         |   p50   |   p99   | pedir, p50    | GB/s\n");
    MeasureDisk(disk, mapped, "1 x 64 KB al azar", 1, kTileBytes, 4000);
    MeasureDisk(disk, mapped, "64 x 64 KB al azar (4 MB)", 64, kTileBytes, 400);
    MeasureDisk(disk, mapped, "1024 x 64 KB al azar (64 MB)", 1024, kTileBytes, 100);
    MeasureDisk(disk, mapped, "16 x 4 MB (64 MB)", 16, 4u << 20, 100);
    upload->Unmap(0, nullptr);

    constexpr double kPeriodMs = 1000.0 / 60;
    size_t bad = 0, checked = 0;
    std::printf("\n=== Streaming desde disco a 60 fps: teselas de 64 KB al azar, cola de copia, carga emulada (ms) ===\n");
    std::printf("  origen            | MB/fot. | pedir, p50 | esperar, p50 |  p99   | fotograma p50 |  p99   | tarde de 399 | teselas mal\n");
    for (const UINT mb : {4u, 16u, 48u, 64u}) {
        for (const int ahead : {-1, 0, 2}) {
            const StreamStats s = RunStream(g, psos, true, mb / 4, Policy::CopySameFrame, patterns,
                                            ahead < 0 ? nullptr : &disk, ahead < 0 ? 0 : static_cast<UINT>(ahead), kPeriodMs);
            bad += s.badTiles;
            checked += s.checkedTiles;
            std::printf("  %-17s | %7u | %10.2f | %12.2f | %6.2f | %13.2f | %6.2f | %12zu | %zu\n",
                        ahead < 0 ? "memoria" : ahead == 0 ? "disco, mismo fot." : "disco, 2 antes", mb, s.issue50, s.wait50,
                        s.wait99, s.cpu50, s.cpu99, s.lateFrames, s.badTiles);
        }
    }
    std::printf("Disco: %s (%zu teselas mal de %zu comprobadas)\n", bad == 0 ? "PASS" : "FAIL", bad, checked);
    return bad;
}
