// wave64_prefix_test
//
// Comprueba si una GPU (pensado para NVIDIA, que expone ondas de 32 lanes)
// reproduce con Direct3D 12 una suma prefija exclusiva sobre 64 hilos
// lógicos, comparando valor por valor con una referencia en CPU.
//
// Rutas en GPU:
//   1. Física (diagnóstico): WavePrefixSum con el ancho de onda por defecto.
//      Muestra dónde reinicia la suma en cada onda física.
//   2. Lógica de 64 (principal): groupshared + barreras, indexada por
//      SV_GroupIndex. Decide PASS/FAIL y el código de salida.
//   3. Nativa [WaveSize(64)] (opcional): solo si el adaptador la admite.
//
// Códigos de salida:
//   0 = las rutas lógicas de 64 hilos (suma, divergencia, bucles anidados, return, floats y casos especiales) coinciden con la CPU (PASS)
//   1 = alguna ruta lógica de 64 hilos discrepa de la CPU (FAIL)
//   2 = error de configuración (sin dispositivo, sin SM 6.0, shader no encontrado...)
//       o, con --debug, algún error de la capa de depuración

#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>  // ID3D12Debug, ID3D12InfoQueue
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kLogicalWave   = 64;
constexpr uint32_t kNumGroups     = 16384;  // grupo 0: 64 unos; resto: enteros de semilla fija. Con 2 grupos las carreras apenas aparecen.
constexpr uint32_t kShownGroups   = 2;      // grupos que se imprimen en la tabla
constexpr uint32_t kNumElems      = kLogicalWave * kNumGroups;
constexpr uint32_t kSeed          = 0x5EED1234u;
constexpr uint32_t kLogicalMarker = 0xC0DEu;

constexpr int kExitPass        = 0;
constexpr int kExitLogicalFail = 1;
constexpr int kExitSetupError  = 2;

// Debe coincidir con uint4 en los shaders.
struct Record {
    uint32_t value;      // suma exclusiva calculada en GPU
    uint32_t lane;       // lane física (rutas de onda) o SV_GroupIndex (ruta lógica)
    uint32_t laneCount;  // WaveGetLaneCount() o 64 en la ruta lógica
    uint32_t waveId;     // WaveReadLaneFirst(SV_GroupIndex) o 0xC0DE en la ruta lógica
};
static_assert(sizeof(Record) == 16, "Record debe ocupar 16 bytes (uint4)");

// ---------------------------------------------------------------- utilidades

void Check(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        char buf[256];
        std::snprintf(buf, sizeof(buf), "%s falló (HRESULT 0x%08X)", what,
                      static_cast<unsigned>(hr));
        throw std::runtime_error(buf);
    }
}

std::string ToUtf8(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

const char* VendorName(UINT id) {
    switch (id) {
        case 0x10DE: return "NVIDIA";
        case 0x1002:
        case 0x1022: return "AMD";
        case 0x8086: return "Intel";
        case 0x1414: return "Microsoft";
        default:     return "desconocido";
    }
}

std::vector<uint8_t> ReadBinary(const fs::path& p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("No se pudo abrir el shader: " + p.string());
    const std::streamsize size = f.tellg();
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(static_cast<size_t>(size));
    if (size > 0 && !f.read(reinterpret_cast<char*>(data.data()), size))
        throw std::runtime_error("No se pudo leer el shader: " + p.string());
    return data;
}

fs::path ExeDir() {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n == 0 || n == MAX_PATH) return fs::current_path();
    return fs::path(buf).parent_path();
}

const char* YesNo(bool b) { return b ? "sí" : "no"; }

// ------------------------------------------------------- datos y referencia

std::vector<uint32_t> MakeInput() {
    std::vector<uint32_t> in(kNumElems);
    // Caso 0: 64 valores iguales a 1.
    for (uint32_t i = 0; i < kLogicalWave; ++i) in[i] = 1;
    // Resto de grupos: enteros pequeños (0..15) con un LCG de semilla fija. Se usa un
    // LCG explícito, no std::uniform_int_distribution, para que la secuencia
    // sea idéntica con cualquier compilador o biblioteca estándar.
    uint32_t state = kSeed;
    for (uint32_t i = kLogicalWave; i < kNumElems; ++i) {
        state = state * 1664525u + 1013904223u;
        in[i] = (state >> 16) & 0xFu;
    }
    return in;
}

// Suma prefija exclusiva por grupo de 64 hilos lógicos: e[i] = suma(v[0..i-1]).
std::vector<uint32_t> CpuExclusiveScan(const std::vector<uint32_t>& in) {
    std::vector<uint32_t> out(in.size());
    for (size_t g = 0; g < in.size() / kLogicalWave; ++g) {
        uint32_t acc = 0;
        for (uint32_t i = 0; i < kLogicalWave; ++i) {
            const size_t k = g * kLogicalWave + i;
            out[k] = acc;
            acc += in[k];
        }
    }
    return out;
}

// ------------------------------------------------------------------- D3D12

struct Gpu {
    Gpu() = default;
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;
    ~Gpu() { if (fenceEvent) CloseHandle(fenceEvent); }

    ComPtr<IDXGIAdapter1>             adapter;
    DXGI_ADAPTER_DESC1                desc{};
    ComPtr<ID3D12Device>              device;
    ComPtr<ID3D12CommandQueue>        queue;
    ComPtr<ID3D12CommandAllocator>    allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence>               fence;
    HANDLE                            fenceEvent = nullptr;
    UINT64                            fenceValue = 0;
    ComPtr<ID3D12RootSignature>       rootSignature;
    ComPtr<ID3D12Resource>            input;  // DEFAULT heap, leído como SRV
};

struct Features {
    bool waveOps    = false;
    UINT laneMin    = 0;
    UINT laneMax    = 0;
    UINT highestSM  = 0;  // 0x60 = 6.0 ... 0x66 = 6.6; 0 = sin DXIL
    bool waveSize64 = false;
    bool native16   = false;  // float16_t
    UINT minPrecision = 0;
};

void CreateDevice(Gpu& g, int requestedIndex) {
    ComPtr<IDXGIFactory6> factory;
    Check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "CreateDXGIFactory2 (IDXGIFactory6)");

    std::vector<ComPtr<IDXGIAdapter1>> adapters;
    std::printf("Adaptadores (orden de alto rendimiento):\n");
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> a;
        if (FAILED(factory->EnumAdapterByGpuPreference(
                i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&a))))
            break;
        DXGI_ADAPTER_DESC1 d{};
        a->GetDesc1(&d);
        std::printf("  [%u] %s (VendorId 0x%04X)%s\n", i, ToUtf8(d.Description).c_str(),
                    d.VendorId, (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) ? " [software]" : "");
        adapters.push_back(a);
    }

    for (size_t i = 0; i < adapters.size(); ++i) {
        if (requestedIndex >= 0 && static_cast<int>(i) != requestedIndex) continue;
        DXGI_ADAPTER_DESC1 d{};
        adapters[i]->GetDesc1(&d);
        if (requestedIndex < 0 && (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
        ComPtr<ID3D12Device> dev;
        if (SUCCEEDED(D3D12CreateDevice(adapters[i].Get(), D3D_FEATURE_LEVEL_11_0,
                                        IID_PPV_ARGS(&dev)))) {
            g.adapter = adapters[i];
            g.desc    = d;
            g.device  = dev;
            return;
        }
    }
    throw std::runtime_error("No se pudo crear un dispositivo D3D12 en el adaptador solicitado.");
}

Features QueryFeatures(ID3D12Device* dev) {
    Features f;

    D3D12_FEATURE_DATA_D3D12_OPTIONS1 o1{};
    if (SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &o1, sizeof(o1)))) {
        f.waveOps = (o1.WaveOps != FALSE);
        f.laneMin = o1.WaveLaneCountMin;
        f.laneMax = o1.WaveLaneCountMax;
    }

    // Se pide el modelo más alto que interesa (6.6) y se baja si el runtime no
    // lo conoce. Se usan valores numéricos para no depender de la versión del SDK.
    for (UINT sm = 0x66; sm >= 0x60; --sm) {
        D3D12_FEATURE_DATA_SHADER_MODEL d{static_cast<D3D_SHADER_MODEL>(sm)};
        if (SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &d, sizeof(d)))) {
            f.highestSM = static_cast<UINT>(d.HighestShaderModel);
            break;
        }
    }

    D3D12_FEATURE_DATA_D3D12_OPTIONS4 o4{};
    if (SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS4, &o4, sizeof(o4))))
        f.native16 = (o4.Native16BitShaderOpsSupported != FALSE);
    D3D12_FEATURE_DATA_D3D12_OPTIONS o0{};
    if (SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o0, sizeof(o0))))
        f.minPrecision = static_cast<UINT>(o0.MinPrecisionSupport);

    f.waveSize64 = f.waveOps && f.highestSM >= 0x66 && f.laneMin <= kLogicalWave &&
                   kLogicalWave <= f.laneMax;
    return f;
}

void CreateCommandObjects(Gpu& g) {
    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    Check(g.device->CreateCommandQueue(&qd, IID_PPV_ARGS(&g.queue)), "CreateCommandQueue");
    Check(g.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                           IID_PPV_ARGS(&g.allocator)),
          "CreateCommandAllocator");
    Check(g.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g.allocator.Get(),
                                      nullptr, IID_PPV_ARGS(&g.list)),
          "CreateCommandList");
    Check(g.list->Close(), "ID3D12GraphicsCommandList::Close");
    Check(g.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g.fence)), "CreateFence");
    g.fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g.fenceEvent) throw std::runtime_error("CreateEventW falló");
}

// Raíz: t0 = SRV raíz (StructuredBuffer<uint>), u0 = UAV raíz (RWStructuredBuffer<uint4>).
// Los descriptores raíz evitan necesitar descriptor heaps en un test tan pequeño.
void CreateRootSignature(Gpu& g, bool probeConstants = false) {
    D3D12_ROOT_PARAMETER params[3] = {};
    params[0].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[0].Descriptor.ShaderRegister = 0;
    params[0].Descriptor.RegisterSpace  = 0;
    params[0].ShaderVisibility          = D3D12_SHADER_VISIBILITY_ALL;
    params[1].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[1].Descriptor.ShaderRegister = 0;
    params[1].Descriptor.RegisterSpace  = 0;
    params[1].ShaderVisibility          = D3D12_SHADER_VISIBILITY_ALL;

    if (probeConstants) {
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[2].Constants.ShaderRegister = 0;
        params[2].Constants.Num32BitValues = 2;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = probeConstants ? 3u : 2u;
    desc.pParameters   = params;
    desc.Flags         = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ComPtr<ID3DBlob> blob, error;
    const HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1,
                                                   &blob, &error);
    if (FAILED(hr)) {
        std::string msg = "D3D12SerializeRootSignature falló";
        if (error) msg += ": " + std::string(static_cast<const char*>(error->GetBufferPointer()),
                                             error->GetBufferSize());
        throw std::runtime_error(msg);
    }
    Check(g.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                        IID_PPV_ARGS(&g.rootSignature)),
          "CreateRootSignature");
}

ComPtr<ID3D12Resource> CreateBuffer(ID3D12Device* dev, UINT64 size, D3D12_HEAP_TYPE heapType,
                                    D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type             = heapType;
    hp.CreationNodeMask = 1;
    hp.VisibleNodeMask  = 1;

    D3D12_RESOURCE_DESC rd{};
    rd.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width            = size;
    rd.Height           = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels        = 1;
    rd.Format           = DXGI_FORMAT_UNKNOWN;
    rd.SampleDesc.Count = 1;
    rd.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    rd.Flags            = flags;

    ComPtr<ID3D12Resource> r;
    Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, state, nullptr,
                                       IID_PPV_ARGS(&r)),
          "CreateCommittedResource");
    return r;
}

void WaitForGpu(Gpu& g) {
    const UINT64 v = ++g.fenceValue;
    Check(g.queue->Signal(g.fence.Get(), v), "ID3D12CommandQueue::Signal");
    if (g.fence->GetCompletedValue() < v) {
        Check(g.fence->SetEventOnCompletion(v, g.fenceEvent), "SetEventOnCompletion");
        WaitForSingleObject(g.fenceEvent, INFINITE);
    }
    Check(g.device->GetDeviceRemovedReason(), "Dispositivo eliminado (device removed)");
}

void UploadInput(Gpu& g, const std::vector<uint32_t>& data) {
    const UINT64 bytes = data.size() * sizeof(uint32_t);
    auto upload = CreateBuffer(g.device.Get(), bytes, D3D12_HEAP_TYPE_UPLOAD,
                               D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    // En VRAM: leer la entrada por PCIe dominaría los tiempos de --bench.
    g.input = CreateBuffer(g.device.Get(), bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_NONE,
                           D3D12_RESOURCE_STATE_COMMON);
    void* p = nullptr;
    const D3D12_RANGE noRead{0, 0};
    Check(upload->Map(0, &noRead, &p), "Map (entrada)");
    std::memcpy(p, data.data(), static_cast<size_t>(bytes));
    upload->Unmap(0, nullptr);

    Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    Check(g.list->Reset(g.allocator.Get(), nullptr), "ID3D12GraphicsCommandList::Reset");
    g.list->CopyResource(g.input.Get(), upload.Get());
    Check(g.list->Close(), "ID3D12GraphicsCommandList::Close");
    ID3D12CommandList* lists[] = {g.list.Get()};
    g.queue->ExecuteCommandLists(1, lists);
    WaitForGpu(g);
}

ComPtr<ID3D12PipelineState> CreatePso(Gpu& g, const std::vector<uint8_t>& cso, const char* name) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
    d.pRootSignature = g.rootSignature.Get();
    d.CS             = {cso.data(), cso.size()};
    ComPtr<ID3D12PipelineState> pso;
    const std::string what = std::string("CreateComputePipelineState (") + name + ")";
    Check(g.device->CreateComputePipelineState(&d, IID_PPV_ARGS(&pso)), what.c_str());
    return pso;
}

// La prueba global inicializa toda la salida para detectar también escrituras omitidas.
constexpr uint32_t kProbeGuard = 0xA57B09D1u;

template <class T>
std::vector<T> RunBufferPass(Gpu& g, ID3D12PipelineState* pso, UINT groups, size_t count,
                             const UINT* logicalCount = nullptr, UINT rounds = 0) {
    const UINT64 bytes = sizeof(T) * count;
    // Los búferes se crean en COMMON y se promocionan implícitamente a
    // UNORDERED_ACCESS en el primer uso.
    auto output   = CreateBuffer(g.device.Get(), bytes, D3D12_HEAP_TYPE_DEFAULT,
                                 D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                 logicalCount ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON);
    auto readback = CreateBuffer(g.device.Get(), bytes, D3D12_HEAP_TYPE_READBACK,
                                 D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);

    Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    Check(g.list->Reset(g.allocator.Get(), pso), "ID3D12GraphicsCommandList::Reset");

    ComPtr<ID3D12Resource> init;
    if (logicalCount) {
        init = CreateBuffer(g.device.Get(), bytes, D3D12_HEAP_TYPE_UPLOAD,
                            D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
        void* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        Check(init->Map(0, &noRead, &mapped), "Map (guardia)");
        const std::vector<uint32_t> guard(static_cast<size_t>(bytes / sizeof(uint32_t)), kProbeGuard);
        std::memcpy(mapped, guard.data(), guard.size() * sizeof(uint32_t));
        init->Unmap(0, nullptr);
        g.list->CopyResource(output.Get(), init.Get());

        D3D12_RESOURCE_BARRIER before{};
        before.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        before.Transition.pResource = output.Get();
        before.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        before.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        before.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        g.list->ResourceBarrier(1, &before);
    }

    g.list->SetComputeRootSignature(g.rootSignature.Get());
    g.list->SetComputeRootShaderResourceView(0, g.input->GetGPUVirtualAddress());
    g.list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
    if (logicalCount) {
        const UINT parameters[] = {*logicalCount, rounds};
        g.list->SetComputeRoot32BitConstants(2, 2, parameters, 0);
    }
    g.list->Dispatch(groups, 1, 1);

    D3D12_RESOURCE_BARRIER b{};
    b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource   = output.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    b.Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_SOURCE;
    g.list->ResourceBarrier(1, &b);
    g.list->CopyResource(readback.Get(), output.Get());
    Check(g.list->Close(), "ID3D12GraphicsCommandList::Close");

    ID3D12CommandList* lists[] = {g.list.Get()};
    g.queue->ExecuteCommandLists(1, lists);
    WaitForGpu(g);

    std::vector<T> result(count);
    void* p = nullptr;
    const D3D12_RANGE readRange{0, static_cast<SIZE_T>(bytes)};
    Check(readback->Map(0, &readRange, &p), "Map (readback)");
    std::memcpy(result.data(), p, static_cast<size_t>(bytes));
    const D3D12_RANGE noWrite{0, 0};
    readback->Unmap(0, &noWrite);
    return result;
}

std::vector<Record> RunPass(Gpu& g, ID3D12PipelineState* pso, UINT groups = kNumGroups) {
    return RunBufferPass<Record>(g, pso, groups, kNumElems);
}

// --------------------------------------------------------------- tiempos

struct BenchCase {
    std::string                 name;
    UINT                        groups;
    ComPtr<ID3D12PipelineState> pso;
    std::vector<double>         us;
};

// Mide cada shader con timestamps de GPU. El orden rota en cada repetición, y cada
// repetición va en su lista para no acercarse al límite de TDR (2 s).
void RunBench(Gpu& g, std::vector<BenchCase>& cases) {
    constexpr UINT kWarmup = 50;
    constexpr UINT kReps   = 100;
    // En NVIDIA los timestamps avanzan a saltos de ~1 us, sea cual sea la frecuencia
    // declarada: se miden varios dispatches por intervalo para diluir ese error.
    constexpr UINT kDispatches = 16;
    const UINT n       = static_cast<UINT>(cases.size());
    const UINT queries = 2 * n * (kWarmup + kReps);

    D3D12_QUERY_HEAP_DESC qh{};
    qh.Type  = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qh.Count = queries;
    ComPtr<ID3D12QueryHeap> heap;
    Check(g.device->CreateQueryHeap(&qh, IID_PPV_ARGS(&heap)), "CreateQueryHeap");
    UINT64 freq = 0;
    Check(g.queue->GetTimestampFrequency(&freq), "GetTimestampFrequency");

    const UINT64 bytes = queries * sizeof(UINT64);
    auto output   = CreateBuffer(g.device.Get(), sizeof(Record) * kNumElems, D3D12_HEAP_TYPE_DEFAULT,
                                 D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                 D3D12_RESOURCE_STATE_COMMON);
    auto readback = CreateBuffer(g.device.Get(), bytes, D3D12_HEAP_TYPE_READBACK,
                                 D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);

    auto begin = [&] {
        Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
        Check(g.list->Reset(g.allocator.Get(), nullptr), "ID3D12GraphicsCommandList::Reset");
    };
    auto submit = [&] {
        Check(g.list->Close(), "ID3D12GraphicsCommandList::Close");
        ID3D12CommandList* lists[] = {g.list.Get()};
        g.queue->ExecuteCommandLists(1, lists);
        WaitForGpu(g);
    };

    D3D12_RESOURCE_BARRIER uav{};
    uav.Type          = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    uav.UAV.pResource = output.Get();
    for (UINT r = 0; r < kWarmup + kReps; ++r) {
        begin();
        g.list->SetComputeRootSignature(g.rootSignature.Get());
        g.list->SetComputeRootShaderResourceView(0, g.input->GetGPUVirtualAddress());
        g.list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
        for (UINT i = 0; i < n; ++i) {
            const UINT c = (r + i) % n;
            const UINT q = 2 * (r * n + c);
            g.list->SetPipelineState(cases[c].pso.Get());
            g.list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q);
            for (UINT d = 0; d < kDispatches; ++d) {
                g.list->Dispatch(cases[c].groups, 1, 1);
                g.list->ResourceBarrier(1, &uav);
            }
            g.list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q + 1);
        }
        submit();
    }
    begin();
    g.list->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, queries, readback.Get(), 0);
    submit();

    void* p = nullptr;
    const D3D12_RANGE readRange{0, static_cast<SIZE_T>(bytes)};
    Check(readback->Map(0, &readRange, &p), "Map (timestamps)");
    const UINT64* t = static_cast<const UINT64*>(p);
    for (UINT r = kWarmup; r < kWarmup + kReps; ++r) {
        for (UINT c = 0; c < n; ++c) {
            const UINT q = 2 * (r * n + c);
            if (t[q + 1] <= t[q]) throw std::runtime_error("timestamps no crecientes");
            cases[c].us.push_back(static_cast<double>(t[q + 1] - t[q]) * 1e6 /
                                  (static_cast<double>(freq) * kDispatches));
        }
    }
    const D3D12_RANGE noWrite{0, 0};
    readback->Unmap(0, &noWrite);

    std::printf("\n=== Tiempos de GPU (us por dispatch de %u hilos; %u repeticiones de %u dispatches) ===\n",
                kNumElems, kReps, kDispatches);
    for (auto& c : cases) {
        std::sort(c.us.begin(), c.us.end());
        std::printf("  %s: mediana %.2f us (p10 %.2f, p90 %.2f)\n", c.name.c_str(), c.us[kReps / 2],
                    c.us[kReps / 10], c.us[kReps * 9 / 10]);
    }
    const double full = cases[0].us[kReps / 2];
    const double bare = cases[1].us[kReps / 2];
    std::printf("  Coste aproximado de las barreras (grupos de 64): %+.2f us por dispatch (x%.2f)\n", full - bare,
                full / bare);
}

// --------------------------------------------------------------- análisis

struct LogicalReport {
    size_t mismatches = 0;
    std::vector<std::string> details;
};

// Comparación valor por valor de la ruta lógica contra la CPU.
LogicalReport AnalyzeLogical(const std::vector<Record>& rec, const std::vector<uint32_t>& cpu) {
    LogicalReport r;
    for (uint32_t k = 0; k < kNumElems; ++k) {
        const uint32_t gi = k % kLogicalWave;
        const Record& x   = rec[k];
        const bool ok = x.value == cpu[k] && x.lane == gi && x.laneCount == kLogicalWave &&
                        x.waveId == kLogicalMarker;
        if (!ok) {
            ++r.mismatches;
            if (r.details.size() < 10) {
                char buf[192];
                std::snprintf(buf, sizeof(buf),
                              "grupo %u gi %2u: GPU=%u CPU=%u (gi devuelto=%u, ancho=%u, marcador=0x%X)",
                              k / kLogicalWave, gi, x.value, cpu[k], x.lane, x.laneCount, x.waveId);
                r.details.emplace_back(buf);
            }
        }
    }
    return r;
}

struct WaveReport {
    bool   consistent         = true;  // coherente con las ondas físicas que reporta el driver
    bool   matchesLogical     = true;  // coincide con la suma lógica de 64 (orden SV_GroupIndex)
    bool   laneEqualsGroupIdx = true;  // lane == SV_GroupIndex mod ancho (orden "natural")
    UINT   minLanes           = UINT_MAX;
    UINT   maxLanes           = 0;
    size_t numWaves           = 0;
    std::vector<std::string> problems;
};

// Reconstruye cada onda física a partir de (grupo, waveId), ordena sus hilos por
// lane física y recalcula en CPU la suma exclusiva en ese orden. Así se valida
// WavePrefixSum sin suponer que el orden de lanes coincide con SV_GroupIndex.
WaveReport AnalyzeWave(const std::vector<Record>& rec, const std::vector<uint32_t>& in,
                       const std::vector<uint32_t>& cpuLogical) {
    WaveReport r;
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> waves;
    for (uint32_t k = 0; k < kNumElems; ++k) {
        const Record& x  = rec[k];
        const uint32_t gi = k % kLogicalWave;
        r.minLanes = std::min<UINT>(r.minLanes, x.laneCount);
        r.maxLanes = std::max<UINT>(r.maxLanes, x.laneCount);
        if (x.value != cpuLogical[k]) r.matchesLogical = false;
        if (x.laneCount == 0 || x.lane != gi % x.laneCount) r.laneEqualsGroupIdx = false;
        waves[{k / kLogicalWave, x.waveId}].push_back(k);
    }
    r.numWaves = waves.size();

    auto addProblem = [&r](const char* text) {
        r.consistent = false;
        if (r.problems.size() < 8) r.problems.emplace_back(text);
    };

    for (auto& entry : waves) {
        std::vector<uint32_t>& idx = entry.second;
        std::sort(idx.begin(), idx.end(),
                  [&rec](uint32_t a, uint32_t b) { return rec[a].lane < rec[b].lane; });
        const uint32_t width = rec[idx.front()].laneCount;
        if (idx.size() > width) addProblem("una onda física tiene más hilos que su ancho");
        uint32_t acc = 0;
        for (size_t j = 0; j < idx.size(); ++j) {
            const Record& x = rec[idx[j]];
            char buf[160];
            if (x.laneCount != width || x.lane >= width ||
                (j > 0 && x.lane == rec[idx[j - 1]].lane)) {
                std::snprintf(buf, sizeof(buf), "grupo %u gi %u: lane %u / ancho %u incoherente",
                              idx[j] / kLogicalWave, idx[j] % kLogicalWave, x.lane, x.laneCount);
                addProblem(buf);
            }
            if (x.value != acc) {
                std::snprintf(buf, sizeof(buf),
                              "grupo %u gi %u (lane %u): GPU=%u, esperado en orden de lanes=%u",
                              idx[j] / kLogicalWave, idx[j] % kLogicalWave, x.lane, x.value, acc);
                addProblem(buf);
            }
            acc += in[idx[j]];
        }
    }
    return r;
}

// ------------------------------------------------------------- divergencia

const char* const kPatternNames[8] = {"todas",           "ninguna",     "mitad baja",
                                      "mitad alta",      "alternas",    "solo lane 0",
                                      "solo lane 63",    "según el dato"};

// Debe coincidir con TakesBranch en common.hlsli.
bool TakesBranch(uint32_t group, uint32_t gi, uint32_t v) {
    switch (group % 8) {
        case 0:  return true;
        case 1:  return false;
        case 2:  return gi < 32;
        case 3:  return gi >= 32;
        case 4:  return (gi & 1) != 0;
        case 5:  return gi == 0;
        case 6:  return gi == 63;
        default: return (v & 1) != 0;
    }
}

// Ejecuta en CPU el programa original de divergence.hlsl para una onda de
// cualquier ancho. `wave` son los índices de sus hilos en orden de lane.
void SimulateDivergence(const std::vector<uint32_t>& in, const std::vector<uint32_t>& wave,
                        uint32_t levels, std::vector<uint32_t>& out) {
    auto countActive = [](const std::vector<char>& v) {
        return static_cast<uint32_t>(std::count(v.begin(), v.end(), char{1}));
    };
    std::vector<char> active(wave.size()), alive(wave.size(), 1);
    uint32_t thenSum = 0, elseSum = 0;
    for (size_t j = 0; j < wave.size(); ++j) {
        const uint32_t k = wave[j];
        const bool taken = TakesBranch(k / kLogicalWave, k % kLogicalWave, in[k]);
        uint32_t& sum    = taken ? thenSum : elseSum;
        out[k]           = (taken ? 0u : 1000u) + sum;
        sum += in[k];
        active[j] = taken && in[k] > 0;
    }
    for (uint32_t i = 0;; ++i) {
        const uint32_t total = countActive(active);
        if (total == 0) break;
        if (levels == 3) {
            std::vector<char> mid(wave.size());
            std::vector<uint32_t> t2(wave.size()), t3(wave.size());
            for (size_t j = 0; j < wave.size(); ++j) {
                t2[j]  = (out[wave[j]] + wave[j] % kLogicalWave) & 3;
                mid[j] = active[j] && t2[j] > 0;
            }
            for (uint32_t n = 0; countActive(mid) > 0; ++n) {
                std::vector<char> inner = mid;
                for (size_t j = 0; j < wave.size(); ++j) t3[j] = 1 + (out[wave[j]] & 1);
                for (uint32_t k = 0;; ++k) {
                    const uint32_t innerTotal = countActive(inner);
                    if (innerTotal == 0) break;
                    uint32_t innerPrefix = 0;
                    for (size_t j = 0; j < wave.size(); ++j) {
                        if (!inner[j]) continue;
                        uint32_t& acc = out[wave[j]];
                        acc += innerPrefix++ + innerTotal;
                        inner[j] = (acc & 7) != k && k + 1 < t3[j];
                        if ((acc & 31) == 5) {
                            acc += 5000;
                            alive[j] = active[j] = mid[j] = inner[j] = 0;
                        }
                    }
                }
                const uint32_t midTotal = countActive(mid);
                for (size_t j = 0; j < wave.size(); ++j) {
                    if (!mid[j]) continue;
                    out[wave[j]] += midTotal;
                    mid[j] = n + 1 < t2[j];
                }
            }
        } else if (levels == 2) {
            std::vector<char> inner(wave.size());
            std::vector<uint32_t> trips(wave.size());
            for (size_t j = 0; j < wave.size(); ++j) {
                trips[j] = (out[wave[j]] + wave[j] % kLogicalWave) & 3;
                inner[j] = active[j] && trips[j] > 0;
            }
            for (uint32_t n = 0;; ++n) {
                const uint32_t innerTotal = countActive(inner);
                if (innerTotal == 0) break;
                uint32_t innerPrefix = 0;
                for (size_t j = 0; j < wave.size(); ++j) {
                    if (!inner[j]) continue;
                    uint32_t& acc = out[wave[j]];
                    acc += innerPrefix++ + innerTotal;
                    inner[j] = (acc & 7) != n && n + 1 < trips[j];
                }
            }
        }
        uint32_t prefix = 0;
        for (size_t j = 0; j < wave.size(); ++j) {
            if (!active[j]) continue;
            const uint32_t k = wave[j];
            if (levels < 3) out[k] += (levels == 2 ? 0 : prefix++) + total;
            active[j] = (out[k] & 15) != i && i + 1 < in[k];
        }
    }
    if (levels < 3) return;
    const uint32_t aliveTotal = countActive(alive);
    for (size_t j = 0; j < wave.size(); ++j)
        if (alive[j]) out[wave[j]] += 10000 * aliveTotal;
}

std::vector<uint32_t> CpuDivergence(const std::vector<uint32_t>& in, uint32_t levels) {
    std::vector<uint32_t> out(in.size());
    std::vector<uint32_t> wave(kLogicalWave);
    for (uint32_t g = 0; g < kNumGroups; ++g) {
        for (uint32_t i = 0; i < kLogicalWave; ++i) wave[i] = g * kLogicalWave + i;
        SimulateDivergence(in, wave, levels, out);
    }
    return out;
}

// La misma simulación, pero sobre las ondas físicas que reportó la GPU.
std::vector<uint32_t> CpuDivergencePhysical(const std::vector<uint32_t>& in,
                                            const std::vector<Record>& rec, uint32_t levels) {
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> waves;
    for (uint32_t k = 0; k < kNumElems; ++k) waves[{k / kLogicalWave, rec[k].waveId}].push_back(k);
    std::vector<uint32_t> out(in.size());
    for (auto& entry : waves) {
        std::sort(entry.second.begin(), entry.second.end(),
                  [&rec](uint32_t a, uint32_t b) { return rec[a].lane < rec[b].lane; });
        SimulateDivergence(in, entry.second, levels, out);
    }
    return out;
}

struct DivergenceRun {
    std::string           title;
    std::vector<uint32_t> cpu, cpuPhysical;
    std::vector<Record>   logical, logical256, physical;  // physical queda vacío sin WaveOps
    LogicalReport         report, report256;
};

DivergenceRun RunDivergence(Gpu& g, const fs::path& shaderDir, const std::string& title,
                            const std::string& base, uint32_t levels, bool waveOps,
                            const std::vector<uint32_t>& in) {
    auto run = [&](const char* suffix, UINT groups) {
        const std::string file = base + suffix;
        auto pso = CreatePso(g, ReadBinary(shaderDir / file), file.c_str());
        return RunPass(g, pso.Get(), groups);
    };
    DivergenceRun d;
    d.title     = title;
    d.cpu       = CpuDivergence(in, levels);
    d.logical   = run("_logical64.cso", kNumGroups);
    d.report    = AnalyzeLogical(d.logical, d.cpu);
    // Las mismas ondas lógicas, agrupadas de cuatro en cuatro: la referencia no cambia.
    d.logical256 = run("_logical256.cso", kNumElems / 256);
    d.report256  = AnalyzeLogical(d.logical256, d.cpu);
    if (waveOps) {
        d.physical    = run("_wave.cso", kNumGroups);
        d.cpuPhysical = CpuDivergencePhysical(in, d.physical, levels);
    }
    return d;
}

void PrintDivergence(const DivergenceRun& d) {
    const bool physical = !d.physical.empty();
    size_t logicalBad[8] = {}, logical256Bad[8] = {}, physicalBad[8] = {}, modelBad = 0;
    for (uint32_t k = 0; k < kNumElems; ++k) {
        const uint32_t p = (k / kLogicalWave) % 8;
        logicalBad[p] += d.logical[k].value != d.cpu[k];
        logical256Bad[p] += d.logical256[k].value != d.cpu[k];
        if (physical) {
            physicalBad[p] += d.physical[k].value != d.cpu[k];
            modelBad += d.physical[k].value != d.cpuPhysical[k];
        }
    }
    std::printf("\n=== %s: valores que discrepan de la referencia de 64 lanes ===\n", d.title.c_str());
    for (uint32_t p = 0; p < 8; ++p) {
        std::printf("  Lanes en la rama: %s -> grupos de 64: %zu | de 256: %zu", kPatternNames[p], logicalBad[p],
                    logical256Bad[p]);
        if (physical) std::printf(" | física: %zu", physicalBad[p]);
        std::printf(" (de %u)\n", kNumElems / 8);
    }
    if (physical)
        std::printf("  Referencia de CPU frente a las ondas físicas reales: %s (%zu discrepancias)\n",
                    modelBad == 0 ? "coincide" : "NO coincide", modelBad);
    else
        std::printf("  Ruta física: OMITIDA\n");
}

// ------------------------------------------------------------------ floats

// Hash y MakeFloat deben coincidir con common.hlsli.
uint32_t Hash(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

uint32_t FloatBits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

float BitsToFloat(uint32_t u) {
    float f;
    std::memcpy(&f, &u, sizeof(f));
    return f;
}

float MakeFloat(uint32_t idx) {
    const uint32_t h = Hash(idx);
    if ((idx / kLogicalWave) % 2 == 0)
        return static_cast<float>(static_cast<int32_t>(h & 0xFFFF) - 32768) / 1024.0f;
    return BitsToFloat((h & 0x80000000u) | ((117 + ((h >> 23) & 0xFF) % 20) << 23) | (h & 0x7FFFFFu));
}

// Suma exclusiva en el mismo árbol que la traducción. Espera 64 lanes.
std::vector<float> TreePrefix(const std::vector<float>& x) {
    std::vector<float> t(x.size());
    for (size_t i = 1; i < x.size(); ++i) t[i] = x[i - 1];
    for (size_t offset = 1; offset < x.size(); offset <<= 1)
        for (size_t i = x.size() - 1; i >= offset; --i) t[i] += t[i - offset];
    return t;
}

std::vector<float> SequentialPrefix(const std::vector<float>& x) {
    std::vector<float> t(x.size());
    float acc = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        t[i] = acc;
        acc += x[i];
    }
    return t;
}

struct FloatRun {
    LogicalReport report;
    size_t wide = 0, sameAsSequential = 0;  // datos con redondeo: cuántos dan la suma secuencial
    double worst = 0;                       // peor error / cota teórica
};

// Un valor es correcto si la suma coincide bit a bit con el mismo árbol en CPU y
// respeta la cota de error, y si mínimo, máximo y punto fijo son exactos.
FloatRun AnalyzeFloats(const std::vector<Record>& rec) {
    FloatRun r;
    for (uint32_t g = 0; g < kNumGroups; ++g) {
        std::vector<float> x(kLogicalWave);
        for (uint32_t i = 0; i < kLogicalWave; ++i) x[i] = MakeFloat(g * kLogicalWave + i);
        const std::vector<float> tree = TreePrefix(x);
        const float lo = *std::min_element(x.begin(), x.end());
        const float hi = *std::max_element(x.begin(), x.end());

        float   sequential = 0;
        double  exact = 0, absSum = 0;  // 64 floats en 20 exponentes caben exactos en double
        int32_t fixed = 0;
        for (uint32_t i = 0; i < kLogicalWave; ++i) {
            const Record& q    = rec[g * kLogicalWave + i];
            const double bound = 6.001 * std::ldexp(absSum, -24);  // árbol de 6 sumas
            const double error = std::fabs(static_cast<double>(BitsToFloat(q.value)) - exact);
            const bool sumOk   = q.value == FloatBits(tree[i]) && error <= bound &&
                               (g % 2 != 0 || q.value == FloatBits(sequential));
            if (!sumOk || q.lane != FloatBits(lo) || q.laneCount != FloatBits(hi) ||
                q.waveId != static_cast<uint32_t>(fixed)) {
                ++r.report.mismatches;
                if (r.report.details.size() < 10) {
                    char buf[192];
                    std::snprintf(buf, sizeof(buf),
                                  "grupo %u gi %2u: suma %.9g (CPU %.9g), min %.9g (%.9g), max %.9g (%.9g), fijo %d (%d)",
                                  g, i, BitsToFloat(q.value), tree[i], BitsToFloat(q.lane), lo,
                                  BitsToFloat(q.laneCount), hi, static_cast<int>(q.waveId), fixed);
                    r.report.details.emplace_back(buf);
                }
            }
            if (g % 2 != 0) {
                ++r.wide;
                r.sameAsSequential += q.value == FloatBits(sequential);
                if (bound > 0) r.worst = std::max(r.worst, error / bound);
            }
            sequential += x[i];
            exact += x[i];
            absSum += std::fabs(x[i]);
            fixed += static_cast<int32_t>(std::nearbyint(x[i] * 16384.0f));
        }
    }
    return r;
}

// Diagnóstico: ¿suma WavePrefixSum en el orden secuencial de las lanes físicas?
void PrintFloats(const FloatRun& r, const std::vector<Record>& physical) {
    std::printf("\n=== Floats ===\n");
    std::printf("  Datos con redondeo: la suma emulada iguala bit a bit a la secuencial en %zu de %zu\n",
                r.sameAsSequential, r.wide);
    std::printf("  Peor error de la suma emulada: %.2f veces la cota teórica (<= 1)\n", r.worst);
    if (physical.empty()) {
        std::printf("  Ruta física: OMITIDA\n");
        return;
    }
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> waves;
    for (uint32_t k = 0; k < kNumElems; ++k) waves[{k / kLogicalWave, physical[k].waveId}].push_back(k);
    size_t same[2] = {};
    for (auto& entry : waves) {
        std::sort(entry.second.begin(), entry.second.end(),
                  [&](uint32_t a, uint32_t b) { return physical[a].lane < physical[b].lane; });
        float sequential = 0;
        for (const uint32_t k : entry.second) {
            same[entry.first.first % 2] += physical[k].value == FloatBits(sequential);
            sequential += MakeFloat(k);
        }
    }
    std::printf("  WavePrefixSum física igual a la secuencial: %zu de %u (datos exactos), %zu de %u (con redondeo)\n",
                same[0], kNumElems / 2, same[1], kNumElems / 2);
}

// Programa original de float_divergence.hlsl sobre una onda. `prefix` decide el
// orden de las sumas; `trips` devuelve las vueltas que dio cada lane.
struct FloatDivergence {
    std::vector<float>    acc, mn;
    std::vector<uint32_t> trips;
};

FloatDivergence SimulateFloatDivergence(const std::vector<uint32_t>& wave, bool nested,
                                        std::vector<float> (*prefix)(const std::vector<float>&)) {
    const size_t n = wave.size();
    FloatDivergence d{std::vector<float>(n), std::vector<float>(n), std::vector<uint32_t>(n)};
    std::vector<float> x(n);
    std::vector<uint32_t> maxTrips(n);
    std::vector<char> taken(n), other(n), active(n);
    for (size_t j = 0; j < n; ++j) {
        const uint32_t k = wave[j];
        x[j]        = MakeFloat(k);
        maxTrips[j] = Hash(k + 0x9E3779B9u) & 7;
        taken[j]    = TakesBranch(k / kLogicalWave / 2, k % kLogicalWave, maxTrips[j]);
        other[j]    = !taken[j];
        active[j]   = taken[j] && maxTrips[j] > 0;
    }
    auto masked = [&](const std::vector<char>& mask) {
        std::vector<float> m(n);
        for (size_t j = 0; j < n; ++j) m[j] = mask[j] ? x[j] : 0.0f;
        return m;
    };
    for (const auto* mask : {&taken, &other}) {
        const std::vector<float> sum = prefix(masked(*mask));
        float lo = INFINITY;
        for (size_t j = 0; j < n; ++j)
            if ((*mask)[j]) lo = std::min(lo, x[j]);
        for (size_t j = 0; j < n; ++j) {
            if (!(*mask)[j]) continue;
            d.acc[j] = sum[j];
            d.mn[j]  = lo;
        }
    }
    auto anyOf = [](const std::vector<char>& mask) { return std::count(mask.begin(), mask.end(), char{1}) > 0; };
    while (anyOf(active)) {
        std::vector<float> sum;
        if (nested) {
            std::vector<char> inner(n);
            std::vector<uint32_t> laps(n);
            float lo = INFINITY;
            for (size_t j = 0; j < n; ++j) {
                laps[j]  = (FloatBits(d.acc[j]) + wave[j] % kLogicalWave) & 3;
                inner[j] = active[j] && laps[j] > 0;
                if (active[j]) lo = std::min(lo, x[j]);
            }
            for (uint32_t lap = 1; anyOf(inner); ++lap) {
                const std::vector<float> part = prefix(masked(inner));
                for (size_t j = 0; j < n; ++j) {
                    if (!inner[j]) continue;
                    d.acc[j] += part[j];
                    inner[j] = (FloatBits(d.acc[j]) & 7) != lap && lap < laps[j];
                }
            }
            sum.assign(n, lo);
        } else {
            sum = prefix(masked(active));
        }
        for (size_t j = 0; j < n; ++j) {
            if (!active[j]) continue;
            d.acc[j] += sum[j];
            ++d.trips[j];
            const bool exits = d.acc[j] < d.mn[j] || (FloatBits(d.acc[j]) & 7) == d.trips[j];
            active[j] = !exits && d.trips[j] < maxTrips[j];
        }
    }
    return d;
}

struct FloatDivergenceReport {
    LogicalReport groups64, groups256;
};

FloatDivergenceReport CheckFloatDivergence(const char* title, bool nested, const std::vector<Record>& rec,
                                           const std::vector<Record>& rec256,
                                           const std::vector<Record>& physical) {
    FloatDivergenceReport r;
    size_t wide = 0, sameBits = 0, otherTrips = 0;
    std::vector<uint32_t> wave(kLogicalWave);
    std::vector<uint32_t> cpuBits(kNumElems);
    for (uint32_t g = 0; g < kNumGroups; ++g) {
        for (uint32_t i = 0; i < kLogicalWave; ++i) wave[i] = g * kLogicalWave + i;
        const FloatDivergence tree = SimulateFloatDivergence(wave, nested, TreePrefix);
        const FloatDivergence seq  = SimulateFloatDivergence(wave, nested, SequentialPrefix);
        for (uint32_t i = 0; i < kLogicalWave; ++i) {
            const bool same = FloatBits(tree.acc[i]) == FloatBits(seq.acc[i]);
            cpuBits[wave[i]] = FloatBits(tree.acc[i]);
            if (g % 2 != 0) {
                ++wide;
                sameBits += same;
                otherTrips += tree.trips[i] != seq.trips[i];
            }
            // Con datos exactos el orden no puede influir: tree y seq deben coincidir.
            auto check = [&](const Record& q, LogicalReport& report) {
                if (q.value == FloatBits(tree.acc[i]) && q.lane == FloatBits(tree.mn[i]) && q.laneCount == i &&
                    q.waveId == kLogicalMarker && (g % 2 != 0 || same))
                    return;
                ++report.mismatches;
                if (report.details.size() < 10) {
                    char buf[192];
                    std::snprintf(buf, sizeof(buf), "grupo %u gi %2u: acc %.9g (CPU %.9g), min %.9g (%.9g)", g, i,
                                  BitsToFloat(q.value), tree.acc[i], BitsToFloat(q.lane), tree.mn[i]);
                    report.details.emplace_back(buf);
                }
            };
            check(rec[wave[i]], r.groups64);
            check(rec256[wave[i]], r.groups256);
        }
    }
    std::printf("\n=== %s ===\n", title);
    std::printf("  Datos con redondeo: emulada igual bit a bit a la secuencial en %zu de %zu\n", sameBits, wide);
    std::printf("  Lanes que dan otro número de vueltas solo por el orden de suma: %zu de %zu\n", otherTrips, wide);
    if (physical.empty()) {
        std::printf("  Ruta física: OMITIDA\n");
        return r;
    }
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> waves;
    for (uint32_t k = 0; k < kNumElems; ++k) waves[{k / kLogicalWave, physical[k].waveId}].push_back(k);
    size_t same[2] = {}, different64 = 0;
    for (auto& entry : waves) {
        std::sort(entry.second.begin(), entry.second.end(),
                  [&](uint32_t a, uint32_t b) { return physical[a].lane < physical[b].lane; });
        const FloatDivergence seq = SimulateFloatDivergence(entry.second, nested, SequentialPrefix);
        for (size_t j = 0; j < entry.second.size(); ++j) {
            const uint32_t k = entry.second[j];
            same[entry.first.first % 2] += physical[k].value == FloatBits(seq.acc[j]);
            if (entry.first.first % 2 == 0) different64 += physical[k].value != cpuBits[k];
        }
    }
    std::printf("  Física igual a la referencia secuencial de su onda: %zu de %u (datos exactos), %zu de %u (con redondeo)\n",
                same[0], kNumElems / 2, same[1], kNumElems / 2);
    std::printf("  Física distinta de la de 64 lanes, con datos exactos: %zu de %u\n", different64, kNumElems / 2);
    return r;
}

// -------------------------------------------------------- casos especiales

float DecodeHalf(uint32_t h) {
    const int      exponent = (h >> 10) & 31;
    const uint32_t mantissa = h & 0x3FF;
    if (exponent == 31) return BitsToFloat(((h & 0x8000u) << 16) | 0x7F800000u | (mantissa << 13));
    const float f = exponent == 0 ? std::ldexp(static_cast<float>(mantissa), -24)
                                  : std::ldexp(static_cast<float>(1024 + mantissa), exponent - 25);
    return (h & 0x8000) ? -f : f;
}

float HalfToFloat(uint32_t h) {
    static const std::vector<float> table = [] {
        std::vector<float> t(65536);
        for (uint32_t u = 0; u < 65536; ++u) t[u] = DecodeHalf(u);
        return t;
    }();
    return table[h];
}

// Redondeo al par más cercano, con denormales.
uint32_t FloatToHalf(float f) {
    const uint32_t sign = (FloatBits(f) >> 16) & 0x8000;
    const float    a    = std::fabs(f);
    if (a != a) return sign | 0x7E00;
    if (a >= 65520.0f) return sign | 0x7C00;
    if (a < std::ldexp(1.0f, -14)) return sign | static_cast<uint32_t>(std::nearbyint(std::ldexp(a, 24)));
    const int e = std::ilogb(a);
    return sign | ((static_cast<uint32_t>(e + 15) << 10) +
                   static_cast<uint32_t>(std::nearbyint(std::ldexp(a, 10 - e))) - 1024);
}

uint32_t FlushDenormal(uint32_t u) { return (u & 0x7F800000u) ? u : (u & 0x80000000u); }
uint32_t AddPreserve(uint32_t a, uint32_t b) { return FloatBits(BitsToFloat(a) + BitsToFloat(b)); }
uint32_t AddFlush(uint32_t a, uint32_t b) {
    return FlushDenormal(AddPreserve(FlushDenormal(a), FlushDenormal(b)));
}
uint32_t AddHalf(uint32_t a, uint32_t b) { return FloatToHalf(HalfToFloat(a) + HalfToFloat(b)); }

// Debe coincidir con MakeSpecial en specials.hlsl.
uint32_t MakeSpecial(uint32_t idx, bool half) {
    const uint32_t h = Hash(idx), group = idx / kLogicalWave, lane = idx % kLogicalWave;
    const uint32_t p = Hash(group ^ 0x5bd1e995u) & 63, q = (p + 17) & 63;
    const uint32_t signBit = half ? 0x8000u : 0x80000000u, inf = half ? 0x7C00u : 0x7F800000u;
    const uint32_t sign = (half ? h >> 16 : h) & signBit;
    const uint32_t normal = half ? sign | ((10 + ((h >> 10) & 7)) << 10) | (h & 0x3FF)
                                 : FloatBits(static_cast<float>(static_cast<int32_t>(h & 0xFFFF) - 32768) / 1024.0f);
    const uint32_t nan = sign | inf | 1 | (h & (half ? 0x3FFu : 0x7FFFFFu));
    switch (group % 8) {
        case 0:  return sign | (h & (half ? 0x3FFu : 0x1FFFFu));
        case 1:  return sign | (h & (half ? 0x7FFu : 0xFFFFFFu));
        case 2:  return lane == p ? inf : normal;
        case 3:  return lane == p ? inf : lane == q ? (inf | signBit) : normal;
        case 4:  return lane == p ? nan : normal;
        case 5:  return sign;
        case 6:  return lane == p ? nan : lane == q ? inf : normal;
        default: return nan;
    }
}

bool IsNanBits(uint32_t u, bool half) {
    return (u & (half ? 0x7FFFu : 0x7FFFFFFFu)) > (half ? 0x7C00u : 0x7F800000u);
}

// HLSL no fija los bits de un NaN: basta con que lo sea.
bool SameBits(uint32_t a, uint32_t b, bool half) {
    return a == b || (IsNanBits(a, half) && IsNanBits(b, half));
}

using AddBits = uint32_t (*)(uint32_t, uint32_t);

// Suma exclusiva en el árbol de la traducción o lane a lane.
std::vector<uint32_t> PrefixBits(const std::vector<uint32_t>& x, AddBits add, bool tree) {
    std::vector<uint32_t> t(x.size());
    for (size_t i = 1; i < x.size(); ++i) t[i] = tree ? x[i - 1] : add(t[i - 1], x[i - 1]);
    if (tree)
        for (size_t offset = 1; offset < x.size(); offset <<= 1)
            for (size_t i = x.size() - 1; i >= offset; --i) t[i] = add(t[i], t[i - offset]);
    return t;
}

// Mínimo y máximo ignorando NaN; NaN si todas las lanes de la máscara lo son.
std::pair<uint32_t, uint32_t> MinMaxBits(const std::vector<uint32_t>& x, const std::vector<char>& mask, bool half,
                                         AddBits add) {
    const uint32_t signBit = half ? 0x8000u : 0x80000000u, all = half ? 0xFFFFu : 0xFFFFFFFFu;
    auto key = [&](uint32_t u) { return (u & signBit) ? (~u & all) : (u | signBit); };
    uint32_t lo = half ? 0x7E00u : 0x7FC00000u, hi = lo;
    for (size_t i = 0; i < x.size(); ++i) {
        const uint32_t v = add == AddFlush ? FlushDenormal(x[i]) : x[i];
        if (!mask[i] || IsNanBits(v, half)) continue;
        if (IsNanBits(lo, half) || key(v) < key(lo)) lo = v;
        if (IsNanBits(hi, half) || key(v) > key(hi)) hi = v;
    }
    return {lo, hi};
}

struct SpecialWave {
    std::vector<uint32_t> sum, lo, hi;
};

// Programa original de specials.hlsl sobre una onda (índices de sus hilos en orden de lane).
SpecialWave SimulateSpecial(const std::vector<uint32_t>& wave, bool half, uint32_t levels, AddBits add, bool tree) {
    const size_t n = wave.size();
    std::vector<uint32_t> x(n), trips(n);
    std::vector<char> taken(n, 1), other(n, 0), active(n, 0);
    for (size_t j = 0; j < n; ++j) {
        x[j] = MakeSpecial(wave[j], half);
        if (levels == 0) continue;
        trips[j]  = Hash(wave[j] + 0x9E3779B9u) & 7;
        taken[j]  = TakesBranch(wave[j] / kLogicalWave / 8, wave[j] % kLogicalWave, trips[j]);
        other[j]  = !taken[j];
        active[j] = taken[j] && trips[j] > 0;
    }
    auto prefix = [&](const std::vector<char>& mask) {
        std::vector<uint32_t> m(n);
        for (size_t j = 0; j < n; ++j) m[j] = mask[j] ? x[j] : 0;
        return PrefixBits(m, add, tree);
    };
    auto value = [&](uint32_t u) { return half ? HalfToFloat(u) : BitsToFloat(u); };
    SpecialWave w{std::vector<uint32_t>(n), std::vector<uint32_t>(n), std::vector<uint32_t>(n)};
    for (const auto* mask : {&taken, &other}) {
        const std::vector<uint32_t> sum = prefix(*mask);
        const auto mm = MinMaxBits(x, *mask, half, add);
        for (size_t j = 0; j < n; ++j) {
            if (!(*mask)[j]) continue;
            w.sum[j] = sum[j];
            w.lo[j]  = mm.first;
            w.hi[j]  = mm.second;
        }
    }
    for (uint32_t lap = 1; std::count(active.begin(), active.end(), char{1}) > 0; ++lap) {
        // Con levels == 2 el bucle interno da hasta (lane + i) & 3 vueltas; si no, una.
        std::vector<char> inner = active;
        for (uint32_t step = 1; std::count(inner.begin(), inner.end(), char{1}) > 0; ++step) {
            for (size_t j = 0; j < n; ++j)
                if (levels == 2 && step > ((wave[j] % kLogicalWave + lap - 1) & 3)) inner[j] = 0;
            const std::vector<uint32_t> sum = prefix(inner);
            const float limit = value(MinMaxBits(x, inner, half, add).first);
            for (size_t j = 0; j < n; ++j) {
                if (!inner[j]) continue;
                w.sum[j] = add(w.sum[j], sum[j]);
                inner[j] = levels == 2 && !(value(w.sum[j]) < limit);
            }
        }
        const float lo = value(MinMaxBits(x, active, half, add).first);
        for (size_t j = 0; j < n; ++j) {
            if (!active[j]) continue;
            const float acc = value(w.sum[j]);
            active[j] = !(acc < lo || acc > value(w.hi[j])) && lap < trips[j];
        }
    }
    return w;
}

// La referencia es la misma para grupos de 64 y de 256: se simula una vez.
void CheckSpecial(const std::vector<Record>& rec64, const std::vector<Record>& rec256, bool half, uint32_t levels,
                  AddBits add, LogicalReport& r64, LogicalReport& r256) {
    std::vector<uint32_t> wave(kLogicalWave);
    for (uint32_t g = 0; g < kNumGroups; ++g) {
        for (uint32_t i = 0; i < kLogicalWave; ++i) wave[i] = g * kLogicalWave + i;
        const SpecialWave w = SimulateSpecial(wave, half, levels, add, true);
        auto check = [&](const Record& q, uint32_t i, LogicalReport& r) {
            if (SameBits(q.value, w.sum[i], half) && SameBits(q.lane, w.lo[i], half) &&
                SameBits(q.laneCount, w.hi[i], half) && q.waveId == (i | 0xC0DE0000u))
                return;
            ++r.mismatches;
            if (r.details.size() < 10) {
                char buf[192];
                std::snprintf(buf, sizeof(buf), "grupo %u (patrón %u) gi %2u: suma %08X (CPU %08X), min %08X (%08X), max %08X (%08X)",
                              g, g % 8, i, q.value, w.sum[i], q.lane, w.lo[i], q.laneCount, w.hi[i]);
                r.details.emplace_back(buf);
            }
        };
        for (uint32_t i = 0; i < kLogicalWave; ++i) {
            check(rec64[wave[i]], i, r64);
            check(rec256[wave[i]], i, r256);
        }
    }
}

const char* const kSpecialNames[8] = {"solo denormales", "denormales y normales", "+inf", "+inf y -inf",
                                      "un NaN", "+0 y -0", "NaN e inf", "todo NaN"};

// Reducción en mariposa que reproduce WaveActiveMin/Max con float16_t en la RTX 4070 SUPER:
// cada lane se combina con su pareja a distancia 16, 8, 4, 2 y 1, sin tratar los NaN.
std::vector<uint32_t> ButterflyHalf(std::vector<uint32_t> v, bool minimum) {
    for (size_t distance = v.size() / 2; distance > 0; distance /= 2) {
        const std::vector<uint32_t> old = v;
        for (size_t j = 0; j < v.size(); ++j) {
            const float a = HalfToFloat(old[j]), b = HalfToFloat(old[j ^ distance]);
            v[j] = (minimum ? a < b : a > b) ? old[j] : old[j ^ distance];
        }
    }
    return v;
}

// Diagnóstico: ¿coincide la onda física con la suma secuencial y con min/max sin NaN?
std::string DescribeSpecial(const std::string& title, const std::vector<Record>& physical, bool half, uint32_t levels,
                            AddBits add) {
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> waves;
    for (uint32_t k = 0; k < kNumElems; ++k) waves[{k / kLogicalWave, physical[k].waveId >> 16}].push_back(k);
    size_t sum[8] = {}, lo[8] = {}, hi[8] = {}, model[2] = {};
    for (auto& entry : waves) {
        std::sort(entry.second.begin(), entry.second.end(), [&](uint32_t a, uint32_t b) {
            return (physical[a].waveId & 0xFF) < (physical[b].waveId & 0xFF);
        });
        const SpecialWave w = SimulateSpecial(entry.second, half, levels, add, false);
        const uint32_t p = entry.first.first % 8;
        for (size_t j = 0; j < entry.second.size(); ++j) {
            const Record& q = physical[entry.second[j]];
            sum[p] += SameBits(q.value, w.sum[j], half);
            lo[p] += SameBits(q.lane, w.lo[j], half);
            hi[p] += SameBits(q.laneCount, w.hi[j], half);
        }
        if (!half || levels > 0) continue;
        std::vector<uint32_t> x;
        for (const uint32_t k : entry.second) x.push_back(MakeSpecial(k, half));
        const std::vector<uint32_t> mn = ButterflyHalf(x, true), mx = ButterflyHalf(x, false);
        for (size_t j = 0; j < x.size(); ++j) {
            model[0] += SameBits(physical[entry.second[j]].lane, mn[j], half);
            model[1] += SameBits(physical[entry.second[j]].laneCount, mx[j], half);
        }
    }
    std::string text = "\n=== " + title + ": onda física igual a la referencia secuencial (% de valores) ===\n";
    char buf[160];
    for (uint32_t p = 0; p < 8; ++p) {
        std::snprintf(buf, sizeof(buf), "  %-22s suma %5.1f | min %5.1f | max %5.1f\n", kSpecialNames[p],
                      sum[p] * 800.0 / kNumElems, lo[p] * 800.0 / kNumElems, hi[p] * 800.0 / kNumElems);
        text += buf;
    }
    if (half && levels == 0) {
        std::snprintf(buf, sizeof(buf), "  Reducción en mariposa sin tratar NaN: min %zu y max %zu de %u valores\n", model[0],
                      model[1], kNumElems);
        text += buf;
    }
    return text;
}

// Diagnóstico: ¿con qué precisión calcula el driver min16float?
void PrintMinPrecision(const std::vector<Record>& rec, UINT support) {
    size_t as16 = 0, as32 = 0, total = 0;
    std::vector<uint32_t> x(kLogicalWave), wide(kLogicalWave);
    for (uint32_t g = 0; g < kNumGroups; ++g) {
        for (uint32_t i = 0; i < kLogicalWave; ++i) {
            x[i]    = MakeSpecial(g * kLogicalWave + i, true);
            wide[i] = FloatBits(HalfToFloat(x[i]));
        }
        const std::vector<uint32_t> w16 = PrefixBits(x, AddHalf, true);
        const std::vector<uint32_t> w32 = PrefixBits(wide, AddPreserve, true);
        for (uint32_t i = 0; i < kLogicalWave; ++i) {
            const uint32_t v = rec[g * kLogicalWave + i].value;
            const uint32_t e16 = FloatBits(HalfToFloat(w16[i]));
            if (SameBits(e16, w32[i], false)) continue;  // no distingue las dos precisiones
            ++total;
            as16 += SameBits(v, e16, false);
            as32 += SameBits(v, w32[i], false);
        }
    }
    std::printf("\n=== min16float (MinPrecisionSupport = 0x%X) ===\n", support);
    std::printf("  De %zu sumas que dependen de la precisión: %zu salen como 16 bits y %zu como 32\n", total, as16, as32);
}

// ------------------------------------------------------------------ salida

void PrintBoundary(const std::vector<uint32_t>& in, const std::vector<uint32_t>& cpu,
                   const std::vector<Record>& logical, const std::vector<Record>* physical,
                   const std::vector<Record>* native) {
    static const uint32_t rows[] = {0, 30, 31, 32, 33, 62, 63};
    static const char* names[kShownGroups] = {"Caso 0: 64 valores = 1",
                                            "Caso 1: enteros 0..15, semilla 0x5EED1234"};
    for (uint32_t g = 0; g < kShownGroups; ++g) {
        std::printf("\n%s\n", names[g]);
        std::printf("   gi | entrada |  CPU | lógica64 | física: suma (lane/ancho) | nativa64\n");
        std::printf("  ----+---------+------+----------+---------------------------+---------\n");
        for (uint32_t gi : rows) {
            const uint32_t k = g * kLogicalWave + gi;
            char phys[48] = "omitida";
            char nat[24]  = "omitida";
            if (physical) {
                const Record& p = (*physical)[k];
                std::snprintf(phys, sizeof(phys), "%u (L%u/%u)", p.value, p.lane, p.laneCount);
            }
            if (native) std::snprintf(nat, sizeof(nat), "%u", (*native)[k].value);
            std::printf("   %2u | %7u | %4u | %8u%s | %-25s | %s\n", gi, in[k], cpu[k],
                        logical[k].value, logical[k].value == cpu[k] ? " " : "!", phys, nat);
        }
        if (physical) {
            std::printf("  La suma física reinicia (lane 0) en gi:");
            for (uint32_t gi = 0; gi < kLogicalWave; ++gi)
                if ((*physical)[g * kLogicalWave + gi].lane == 0) std::printf(" %u", gi);
            std::printf("\n");
        }
    }
}

void PrintWaveReport(const char* title, const WaveReport& r) {
    std::printf("\n%s\n", title);
    std::printf("  Ancho de onda observado: %u..%u lanes, %zu ondas físicas en %u grupos\n",
                r.minLanes, r.maxLanes, r.numWaves, kNumGroups);
    std::printf("  Coherente con las ondas físicas reportadas: %s\n", YesNo(r.consistent));
    std::printf("  Coincide con la suma lógica de 64 hilos:    %s\n", YesNo(r.matchesLogical));
    std::printf("  lane == SV_GroupIndex mod ancho:            %s (no garantizado por HLSL)\n",
                YesNo(r.laneEqualsGroupIdx));
    for (const auto& p : r.problems) std::printf("    - %s\n", p.c_str());
}

void PrintVerdict(const char* title, const LogicalReport& r) {
    if (r.mismatches == 0) {
        std::printf("%s: PASS (%u/%u valores coinciden con la CPU)\n", title, kNumElems, kNumElems);
        return;
    }
    std::printf("%s: FAIL (%zu de %u valores discrepan)\n", title, r.mismatches, kNumElems);
    for (const auto& d : r.details) std::printf("  - %s\n", d.c_str());
}

// Mensajes de la capa de depuración, sin repetir. Devuelve cuántos son errores.
size_t PrintDebugMessages(ID3D12Device* device) {
    ComPtr<ID3D12InfoQueue> queue;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&queue)))) return 0;
    std::map<std::string, size_t> seen;
    size_t errors = 0, warnings = 0;
    const UINT64 stored = queue->GetNumStoredMessages();
    for (UINT64 i = 0; i < stored; ++i) {
        SIZE_T size = 0;
        if (FAILED(queue->GetMessage(i, nullptr, &size))) continue;
        std::vector<uint8_t> buffer(size);
        auto* m = reinterpret_cast<D3D12_MESSAGE*>(buffer.data());
        if (FAILED(queue->GetMessage(i, m, &size)) || m->Severity > D3D12_MESSAGE_SEVERITY_WARNING) continue;
        (m->Severity == D3D12_MESSAGE_SEVERITY_WARNING ? warnings : errors) += 1;
        ++seen[m->pDescription];
    }
    std::printf("\n=== Capa de depuración ===\n  %zu errores y %zu avisos en %llu mensajes (%llu descartados)\n", errors,
                warnings, static_cast<unsigned long long>(stored),
                static_cast<unsigned long long>(queue->GetNumMessagesDiscardedByMessageCountLimit()));
    for (const auto& e : seen) std::printf("  - (x%zu) %s\n", e.second, e.first.c_str());
    return errors;
}

#include "streaming.h"
#include "bc.h"
#include "filter.h"
#include "emulate.h"
#include "frame.h"
#include "lod.h"
#include "raster.h"
#include "output.h"
#include "cache.h"

void PrintUsage() {
    std::printf("Uso: wave64_prefix_test.exe [--adapter N] [--shaders DIR] [--debug] [--bench] [--stream] [--disk DIR] [--bc] [--filter] [--emulate] [--frame] [--lod] [--raster] [--output] [--cache DIR]\n");
}

// Este prototipo solo se ejecuta en WARP. No cae al adaptador físico si falla.
enum class Rdna2Probe { Raw, Hsaco, OpenCL, UniformLoop, DivergentLoop, FusedExchange };

void CreateRdna2WarpDevice(Gpu& g) {
    ComPtr<IDXGIFactory4> factory;
    Check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "CreateDXGIFactory2 (WARP)");
    Check(factory->EnumWarpAdapter(IID_PPV_ARGS(&g.adapter)), "EnumWarpAdapter");
    Check(g.adapter->GetDesc1(&g.desc), "GetDesc1 (WARP)");
    if (!(g.desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
        throw std::runtime_error("la prueba RDNA 2 exige un adaptador por software");
    }
    Check(D3D12CreateDevice(g.adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g.device)),
          "D3D12CreateDevice (WARP)");
    CreateCommandObjects(g);
}

int RunRdna2Probe(Rdna2Probe mode = Rdna2Probe::Raw) {
    Gpu g;
    CreateRdna2WarpDevice(g);
    CreateRootSignature(g);

    constexpr UINT groups = 4;
    constexpr uint32_t ldsGroupSize = 2 * kLogicalWave;
    std::vector<uint32_t> input(groups * ldsGroupSize);
    for (uint32_t i = 0; i < input.size(); ++i)
        input[i] = 0xFFFFFF00u + i * 7u;
    UploadInput(g, input);

    const auto shaders = ExeDir() / "shaders";
    const auto verify = [&](const char* file, const char* name, uint32_t groupSize,
                            const auto& reference) {
        const auto pso = CreatePso(g, ReadBinary(shaders / file), name);
        const auto result = RunPass(g, pso.Get(), groups);
        size_t failures = 0;
        const uint32_t count = groups * groupSize;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t expected = reference(i);
            const Record& got = result[i];
            if (got.value != expected || got.lane != i % kLogicalWave ||
                got.laneCount != kLogicalWave || got.waveId != kLogicalMarker) {
                if (failures++ == 0) {
                    std::fprintf(stderr, "%s: elemento %u, esperado %u, obtenido %u.\n",
                                 name, i, expected, got.value);
                }
            }
        }
        std::printf("RDNA 2 gfx1030 -> DXIL en WARP (%s): %zu/%u valores correctos (%s)\n",
                    name, count - failures, count, failures ? "FAIL" : "PASS");
        return failures == 0;
    };

    // Oráculos independientes: no leen los bytes ni el shader generado.
    const bool straight = verify("rdna2_readlane40.cso", "readlane40", kLogicalWave, [&](uint32_t i) {
        return input[i] + input[i - i % kLogicalWave + 40];
    });
    const bool split = verify("rdna2_split_wave64.cso", "split_wave64", kLogicalWave, [&](uint32_t i) {
        const uint32_t lane = i % kLogicalWave;
        return input[i] + input[i - lane + (lane < 32 ? 40 : 8)];
    });
    const bool lds = verify("rdna2_lds_swap_wave64.cso", "lds_swap_wave64", ldsGroupSize, [&](uint32_t i) {
        // La primera wave lee la segunda, y viceversa, dentro de cada grupo.
        const uint32_t thread = i % ldsGroupSize;
        return input[thread < kLogicalWave ? i + kLogicalWave : i - kLogicalWave];
    });
    CreateRootSignature(g, true);
    const auto verifyBuffers = [&](const char* globalName, const auto& reference, UINT rounds = 0) {
        const std::string globalFile = std::string("rdna2_") + globalName + ".cso";
        const auto globalPso = CreatePso(g, ReadBinary(shaders / globalFile), globalName);
        bool global = true;
        for (const UINT count : {256u, 193u}) {
            if (count != 193u && (mode == Rdna2Probe::UniformLoop || mode == Rdna2Probe::DivergentLoop))
                continue;
            const UINT dispatchGroups = (count + ldsGroupSize - 1) / ldsGroupSize;
            const UINT padded = dispatchGroups * ldsGroupSize;
            const auto result = RunBufferPass<uint32_t>(g, globalPso.Get(), dispatchGroups, padded, &count, rounds);
            UINT valid = 0, guard = 0;
            for (UINT i = 0; i < padded; ++i) {
                const uint32_t expected = i >= count ? kProbeGuard : reference(i, count);
                if (result[i] != expected && ((i < count && valid == i) || (i >= count && guard == i - count))) {
                    std::fprintf(stderr, "%s (%u): elemento %u, esperado %u, obtenido %u.\n",
                                 globalName, count, i, expected, result[i]);
                }
                if (i < count) valid += result[i] == expected;
                else guard += result[i] == expected;
            }
            const bool ok = valid == count && guard == padded - count;
            std::printf("RDNA 2 gfx1030 -> DXIL en WARP (%s): "
                        "%u/%u valores, %u/%u guardias intactas (%s)\n",
                        globalName, valid, count, guard, padded - count, ok ? "PASS" : "FAIL");
            global &= ok;
        }
        return global;
    };
    bool global = false;
    if (mode == Rdna2Probe::OpenCL) {
        const bool parity = verifyBuffers("pointwise_parity", [&](UINT i, UINT) {
            const uint32_t value = input[i];
            return (value & 1u) ? value + 7u : value ^ 21u;
        });
        const bool threshold = verifyBuffers("pointwise_threshold", [&](UINT i, UINT) {
            const uint32_t value = input[i];
            return value < 64u ? value ^ 3u : value + 11u;
        });
        global = parity && threshold;
    } else if (mode == Rdna2Probe::UniformLoop) {
        global = true;
        for (const UINT rounds : {0u, 1u, 4u, 16u, 31u}) {
            std::printf("uniform_loop: %u vueltas solicitadas\n", rounds);
            global &= verifyBuffers("uniform_loop", [&](UINT i, UINT) {
                uint32_t value = input[i];
                const UINT limit = rounds < 16u ? rounds : 16u;
                for (UINT n = 0; n < limit; ++n) value = (value ^ 21u) + 7u;
                return value;
            }, rounds);
        }
    } else if (mode == Rdna2Probe::DivergentLoop) {
        // Every full wave mixes distinct exit points. Element 192 is the
        // only valid element in the last wave, and takes the zero-trip path.
        constexpr UINT trips[] = {0u, 3u, 16u, 31u};
        global = true;
        for (const bool mixed : {true, false}) {
            auto values = input;
            for (size_t i = 0; i < values.size(); ++i)
                values[i] = (values[i] & ~31u) | (mixed ? trips[i % 4] : 0u);
            UploadInput(g, values);
            std::printf("divergent_loop: %s\n", mixed ? "0, 3, 16 y 31 por lane" : "cero vueltas en todas las lanes");
            global &= verifyBuffers("divergent_loop", [&](UINT i, UINT) {
                uint32_t value = values[i];
                const UINT limit = mixed ? (i % 4 >= 2 ? 16u : trips[i % 4]) : 0u;
                for (UINT n = 0; n < limit; ++n) value = (value ^ 21u) + 7u;
                return value ^ 13u;
            });
        }
    } else if (mode == Rdna2Probe::FusedExchange) {
        constexpr UINT trips[] = {0u, 3u, 16u, 31u};
        auto values = input;
        for (size_t i = 0; i < values.size(); ++i)
            values[i] = (values[i] & ~31u) | trips[i % 4];
        UploadInput(g, values);
        global = verifyBuffers("fused_exchange", [&](UINT i, UINT count) {
            const UINT lane = i % ldsGroupSize;
            const UINT peer = lane < kLogicalWave ? i + kLogicalWave : i - kLogicalWave;
            if (peer >= count) return 0u;
            uint32_t value = values[peer];
            const UINT limit = peer % 4 >= 2 ? 16u : trips[peer % 4];
            for (UINT n = 0; n < limit; ++n) value = (value ^ 21u) + 7u;
            return value ^ 13u;
        });
    } else {
        const char* name = mode == Rdna2Probe::Hsaco ? "global_lds_hsaco" : "global_lds_wave64";
        global = verifyBuffers(name, [&](UINT i, UINT count) {
            const UINT lane = i % ldsGroupSize;
            const UINT peer = lane < kLogicalWave ? i + kLogicalWave : i - kLogicalWave;
            return peer < count ? input[peer] : 0u;
        });
    }
    return straight && split && lds && global ? kExitPass : kExitLogicalFail;
}

void WriteDemoPpm(const fs::path& path, UINT width, UINT height,
                  const std::vector<uint32_t>& packed) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file << "P6\n" << width << " " << height << "\n255\n";
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
    for (size_t i = 0; i < rgb.size() / 3; ++i) {
        rgb[i * 3] = static_cast<uint8_t>(packed[i]);
        rgb[i * 3 + 1] = static_cast<uint8_t>(packed[i] >> 8);
        rgb[i * 3 + 2] = static_cast<uint8_t>(packed[i] >> 16);
    }
    file.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    file.close();
}

int RunRdna2NightDemo(const fs::path& outputDir) {
    Gpu g;
    CreateRdna2WarpDevice(g);
    CreateRootSignature(g, true);

    constexpr UINT width = 320, height = 180, count = width * height;
    constexpr UINT groupSize = 128;
    constexpr UINT groups = (count + groupSize - 1) / groupSize + 1; // Guard group.
    constexpr UINT padded = groups * groupSize;
    UploadInput(g, std::vector<uint32_t>{0}); // Scene pass does not read t0.
    const auto shaders = ExeDir() / "shaders";
    const auto scene = CreatePso(g, ReadBinary(shaders / "rdna2_night_scene.cso"), "night_scene");
    const auto before = RunBufferPass<uint32_t>(g, scene.Get(), groups, padded, &count, width);

    UploadInput(g, before);
    const auto grade = CreatePso(g, ReadBinary(shaders / "rdna2_night_grade.cso"), "night_grade");
    const auto after = RunBufferPass<uint32_t>(g, grade.Get(), groups, padded, &count);
    UINT correct = 0, changed = 0, guard = 0;
    for (UINT i = 0; i < count; ++i) {
        const uint32_t p = before[i];
        const uint32_t red = (p & 255u) / 4u;
        const uint32_t green = ((p / 256u) % 256u) / 2u;
        const uint32_t blue = ((p / 65536u) % 256u) / 2u + 48u;
        const uint32_t ref = 0xFF000000u + blue * 65536u + green * 256u + red;
        correct += (p >> 24) == 255u && after[i] == ref;
        changed += p != after[i];
    }
    for (UINT i = count; i < padded; ++i)
        guard += before[i] == kProbeGuard && after[i] == kProbeGuard;
    const bool ok = correct == count && guard == padded - count && changed > count / 2;
    std::printf("Postprocesado nocturno RDNA 2 -> DXIL en WARP: %u/%u pixeles, "
                "%u/%u guardias intactas, %u modificados (%s)\n",
                correct, count, guard, padded - count, changed, ok ? "PASS" : "FAIL");
    if (!ok) return kExitLogicalFail;

    fs::create_directories(outputDir);
    WriteDemoPpm(outputDir / "antes.ppm", width, height, before);
    WriteDemoPpm(outputDir / "despues.ppm", width, height, after);
    return kExitPass;
}

// ------------------------------------------------------------------- main

int Run(int argc, char** argv) {
    if ((argc == 2 || argc == 3) && std::strcmp(argv[1], "--rdna2-night-demo") == 0)
        return RunRdna2NightDemo(argc == 3 ? fs::path(argv[2]) : fs::path("rdna2-night-demo"));
    if (argc == 2 && std::strcmp(argv[1], "--rdna2-probe") == 0)
        return RunRdna2Probe();
    if (argc == 2 && std::strcmp(argv[1], "--rdna2-hsaco") == 0)
        return RunRdna2Probe(Rdna2Probe::Hsaco);
    if (argc == 2 && std::strcmp(argv[1], "--rdna2-opencl") == 0)
        return RunRdna2Probe(Rdna2Probe::OpenCL);
    if (argc == 2 && std::strcmp(argv[1], "--rdna2-loop") == 0)
        return RunRdna2Probe(Rdna2Probe::UniformLoop);
    if (argc == 2 && std::strcmp(argv[1], "--rdna2-divergent") == 0)
        return RunRdna2Probe(Rdna2Probe::DivergentLoop);
    if (argc == 2 && std::strcmp(argv[1], "--rdna2-exchange") == 0)
        return RunRdna2Probe(Rdna2Probe::FusedExchange);
    int adapterIndex = -1;
    bool debug = false;
    bool bench = false;
    bool stream = false;
    bool bc = false;
    bool filter = false;
    bool emulate = false;
    bool frame = false;
    bool lod = false;
    bool raster = false;
    bool output = false;
    fs::path shaderDir, diskDir, cacheDir;
    std::string cacheCase;  // solo para los procesos que lanza --cache
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--adapter" && i + 1 < argc)      adapterIndex = std::atoi(argv[++i]);
        else if (a == "--shaders" && i + 1 < argc) shaderDir = argv[++i];
        else if (a == "--debug")                   debug = true;
        else if (a == "--bench")                   bench = true;
        else if (a == "--stream")                  stream = true;
        else if (a == "--bc")                      bc = true;
        else if (a == "--filter")                  filter = true;
        else if (a == "--emulate")                 emulate = true;
        else if (a == "--frame")                   frame = true;
        else if (a == "--lod")                     lod = true;
        else if (a == "--raster")                  raster = true;
        else if (a == "--output")                  output = true;
        else if (a == "--disk" && i + 1 < argc)    diskDir = argv[++i];
        else if (a == "--cache" && i + 1 < argc)   cacheDir = argv[++i];
        else if (a == "--case" && i + 1 < argc)    cacheCase = argv[++i];
        else if (a == "--help" || a == "-h") { PrintUsage(); return kExitPass; }
        else { PrintUsage(); return kExitSetupError; }
    }

    if (shaderDir.empty()) {
        shaderDir = ExeDir() / "shaders";
        if (!fs::exists(shaderDir / "prefix_logical64.cso")) shaderDir = fs::current_path() / "shaders";
    }

    if (debug) {
        ComPtr<ID3D12Debug> dbg;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dbg)))) {
            dbg->EnableDebugLayer();
            std::printf("Capa de depuración D3D12 activada.\n");
        } else {
            debug = false;
            std::printf("Aviso: no se pudo activar la capa de depuración (¿Graphics Tools instaladas?).\n");
        }
    }

    Gpu g;
    CreateDevice(g, adapterIndex);
    // Si algo lanza una excepción, los mensajes de la capa salen igualmente.
    struct DebugDump {
        ID3D12Device* device;
        ~DebugDump() { if (device) PrintDebugMessages(device); }
    } debugDump{debug ? g.device.Get() : nullptr};
    const Features f = QueryFeatures(g.device.Get());

    std::printf("\n=== Adaptador ===\n");
    std::printf("  Nombre:   %s\n", ToUtf8(g.desc.Description).c_str());
    std::printf("  VendorId: 0x%04X (%s)\n", g.desc.VendorId, VendorName(g.desc.VendorId));
    if (g.desc.VendorId != 0x10DE)
        std::printf("  Aviso: no es una GPU NVIDIA; la prueba se ejecuta igualmente.\n");
    std::printf("  WaveOps: %s | WaveLaneCountMin: %u | WaveLaneCountMax: %u\n",
                YesNo(f.waveOps), f.laneMin, f.laneMax);
    if (f.highestSM >= 0x60)
        std::printf("  Shader Model consultado: %u.%u (se pidió hasta 6.6)\n", f.highestSM >> 4,
                    f.highestSM & 0xF);
    else
        std::printf("  Shader Model: sin soporte de SM 6.x\n");

    if (f.highestSM < 0x60) {
        std::fprintf(stderr, "ERROR: el adaptador no admite Shader Model 6.0 (DXIL).\n");
        return kExitSetupError;
    }

    CreateCommandObjects(g);
    CreateRootSignature(g);

    const std::vector<uint32_t> input = MakeInput();
    const std::vector<uint32_t> cpu   = CpuExclusiveScan(input);
    if (cpu[31] != 31 || cpu[32] != 32 || cpu[63] != 63) {
        std::fprintf(stderr, "ERROR interno: la referencia CPU no da 31/32/63 en el caso 0.\n");
        return kExitSetupError;
    }
    UploadInput(g, input);
    if (stream || bc || filter || emulate || frame || lod || raster || output || !diskDir.empty() || !cacheDir.empty()) {
        size_t bad = stream ? RunStreaming(g, shaderDir, input) : 0;
        if (!diskDir.empty()) bad += RunDisk(g, shaderDir, diskDir);
        if (bc) bad += RunBc(g, shaderDir);
        if (filter) bad += RunFilter(g, shaderDir);
        if (emulate) bad += RunEmulate(g, shaderDir);
        if (frame) bad += RunFrame(g, shaderDir);
        if (lod) bad += RunLod(g, shaderDir, f.highestSM);
        if (raster) bad += RunRaster(g, shaderDir);
        if (output) bad += RunOutput(g, shaderDir);
        if (!cacheDir.empty()) bad += cacheCase.empty() ? RunCache(g, adapterIndex, debug, shaderDir, cacheDir) : RunCacheCase(g, shaderDir, cacheDir, cacheCase);
        const size_t errors = debug ? PrintDebugMessages(g.device.Get()) : 0;
        debugDump.device = nullptr;
        return bad > 0 ? kExitLogicalFail : errors > 0 ? kExitSetupError : kExitPass;
    }
    std::printf("  Shaders:  %s\n", shaderDir.string().c_str());

    // Ruta 2 (principal): 64 hilos lógicos con groupshared y barreras.
    auto psoLogical = CreatePso(g, ReadBinary(shaderDir / "prefix_logical64.cso"), "lógica64");
    const std::vector<Record> logical = RunPass(g, psoLogical.Get());
    const LogicalReport lr = AnalyzeLogical(logical, cpu);

    // Ruta 1 (diagnóstico): WavePrefixSum con la onda física por defecto.
    std::vector<Record> physical;
    bool havePhysical = false;
    if (f.waveOps) {
        try {
            auto pso = CreatePso(g, ReadBinary(shaderDir / "prefix_wave_default.cso"), "física");
            physical = RunPass(g, pso.Get());
            havePhysical = true;
        } catch (const std::exception& e) {
            std::printf("  Ruta física no ejecutada: %s\n", e.what());
        }
    }

    // Ruta 3 (opcional): [WaveSize(64)] nativo.
    std::vector<Record> native;
    bool haveNative = false;
    std::string nativeSkip;
    if (!f.waveOps) {
        nativeSkip = "el adaptador no declara WaveOps";
    } else if (f.highestSM < 0x66) {
        nativeSkip = "Shader Model 6.6 no disponible";
    } else if (!f.waveSize64) {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "el rango de onda [%u, %u] no incluye 64", f.laneMin, f.laneMax);
        nativeSkip = buf;
    } else {
        try {
            auto pso = CreatePso(g, ReadBinary(shaderDir / "prefix_wave_native64.cso"), "nativa64");
            native = RunPass(g, pso.Get());
            haveNative = true;
        } catch (const std::exception& e) {
            nativeSkip = std::string("error al ejecutarla: ") + e.what();
        }
    }

    // Operaciones de onda dentro de ramas y bucles.
    const DivergenceRun divs[] = {
        RunDivergence(g, shaderDir, "Divergencia", "divergence", 1, f.waveOps, input),
        RunDivergence(g, shaderDir, "Bucles anidados", "nested", 2, f.waveOps, input),
        RunDivergence(g, shaderDir, "Tres niveles con return", "deep", 3, f.waveOps, input),
    };

    auto runFile = [&](const char* file, UINT groups) {
        auto pso = CreatePso(g, ReadBinary(shaderDir / file), file);
        return RunPass(g, pso.Get(), groups);
    };
    const LogicalReport lr256 = AnalyzeLogical(runFile("prefix_logical256.cso", kNumElems / 256), cpu);

    const FloatRun floats    = AnalyzeFloats(runFile("float_logical64.cso", kNumGroups));
    const FloatRun floats256 = AnalyzeFloats(runFile("float_logical256.cso", kNumElems / 256));
    std::vector<Record> floatPhysical;
    if (f.waveOps) {
        floatPhysical = runFile("float_wave.cso", kNumGroups);
    }

    // ---- Resultados
    std::printf("\n=== Resultados alrededor del límite 31/32 ===\n");
    std::printf("(! = la ruta lógica discrepa de la CPU)\n");
    PrintBoundary(input, cpu, logical, havePhysical ? &physical : nullptr,
                  haveNative ? &native : nullptr);

    if (havePhysical) {
        PrintWaveReport("Ruta física, WavePrefixSum por defecto (diagnóstico, no decide el resultado):",
                        AnalyzeWave(physical, input, cpu));
    } else {
        std::printf("\nRuta física: OMITIDA (%s)\n",
                    f.waveOps ? "error al ejecutarla" : "el adaptador no declara WaveOps");
    }

    bool nativePass = false;
    if (haveNative) {
        const WaveReport nr = AnalyzeWave(native, input, cpu);
        PrintWaveReport("Ruta nativa [WaveSize(64)]:", nr);
        nativePass = nr.consistent && nr.minLanes == kLogicalWave && nr.maxLanes == kLogicalWave;
    }

    for (const auto& d : divs) PrintDivergence(d);
    PrintFloats(floats, floatPhysical);
    auto checkFloatDiv = [&](const char* title, const std::string& base, bool nested) {
        return CheckFloatDivergence(
            title, nested, runFile((base + "_logical64.cso").c_str(), kNumGroups),
            runFile((base + "_logical256.cso").c_str(), kNumElems / 256),
            f.waveOps ? runFile((base + "_wave.cso").c_str(), kNumGroups) : std::vector<Record>{});
    };
    const FloatDivergenceReport fdr = checkFloatDiv("Floats con divergencia", "float_divergence", false);
    const FloatDivergenceReport fnr = checkFloatDiv("Floats en bucles anidados", "float_nested", true);

    // Casos especiales: el control de denormales y float16_t necesitan SM 6.2.
    struct SpecialTest {
        std::string title;
        std::string base;
        bool half;
        uint32_t levels;
        AddBits add;
        LogicalReport groups64, groups256;
    };
    std::vector<SpecialTest> specials;
    if (f.highestSM >= 0x62) {
        const char* const prefixes[] = {"Casos especiales", "Especiales con divergencia", "Especiales en bucles anidados"};
        const char* const suffixes[] = {"", "_div", "_nested"};
        for (uint32_t levels = 0; levels < 3; ++levels) {
            auto add = [&](const char* name, const std::string& base, bool half, AddBits f2) {
                specials.push_back({std::string(prefixes[levels]) + ", " + name, base + suffixes[levels], half, levels, f2, {}, {}});
            };
            add("denormales conservados", "special_preserve", false, AddPreserve);
            add("denormales a cero", "special_ftz", false, AddFlush);
            if (f.native16) add("float16_t", "half", true, AddHalf);
        }
    }
    // La GPU va en orden; las simulaciones de CPU son independientes y van en hilos.
    std::vector<std::future<std::string>> pending;
    for (auto& t : specials) {
        pending.push_back(std::async(
            std::launch::async,
            [&t](const std::vector<Record>& r64, const std::vector<Record>& r256, const std::vector<Record>& wave) {
                CheckSpecial(r64, r256, t.half, t.levels, t.add, t.groups64, t.groups256);
                return wave.empty() ? std::string{} : DescribeSpecial(t.title, wave, t.half, t.levels, t.add);
            },
            runFile((t.base + "_logical64.cso").c_str(), kNumGroups),
            runFile((t.base + "_logical256.cso").c_str(), kNumElems / 256),
            f.waveOps ? runFile((t.base + "_wave.cso").c_str(), kNumGroups) : std::vector<Record>{}));
    }
    for (auto& text : pending) std::printf("%s", text.get().c_str());
    PrintMinPrecision(runFile("min16_logical64.cso", kNumGroups), f.minPrecision);

    std::printf("\n=== Veredicto ===\n");
    PrintVerdict("Ruta lógica de 64 hilos (groupshared + barreras)", lr);
    PrintVerdict("Ruta lógica de 64 hilos, grupos de 256", lr256);
    size_t mismatches = lr.mismatches + lr256.mismatches;
    for (const auto& d : divs) {
        PrintVerdict((d.title + " en 64 hilos lógicos").c_str(), d.report);
        PrintVerdict((d.title + " en 64 hilos lógicos, grupos de 256").c_str(), d.report256);
        mismatches += d.report.mismatches + d.report256.mismatches;
    }
    PrintVerdict("Floats en 64 hilos lógicos", floats.report);
    PrintVerdict("Floats en 64 hilos lógicos, grupos de 256", floats256.report);
    PrintVerdict("Floats con divergencia en 64 hilos lógicos", fdr.groups64);
    PrintVerdict("Floats con divergencia en 64 hilos lógicos, grupos de 256", fdr.groups256);
    PrintVerdict("Floats en bucles anidados en 64 hilos lógicos", fnr.groups64);
    PrintVerdict("Floats en bucles anidados en 64 hilos lógicos, grupos de 256", fnr.groups256);
    mismatches += floats.report.mismatches + floats256.report.mismatches + fdr.groups64.mismatches +
                  fdr.groups256.mismatches + fnr.groups64.mismatches + fnr.groups256.mismatches;
    for (const auto& t : specials) {
        const std::string title = t.title + " en 64 hilos lógicos";
        PrintVerdict(title.c_str(), t.groups64);
        PrintVerdict((title + ", grupos de 256").c_str(), t.groups256);
        mismatches += t.groups64.mismatches + t.groups256.mismatches;
    }
    if (f.highestSM < 0x62) std::printf("Casos especiales: OMITIDOS (hace falta Shader Model 6.2)\n");
    else if (!f.native16) std::printf("Casos especiales, float16_t: OMITIDO (el adaptador no lo admite)\n");
    if (haveNative)
        std::printf("Comparación nativa [WaveSize(64)]: %s\n", nativePass ? "PASS" : "FAIL");
    else
        std::printf("Comparación nativa [WaveSize(64)]: OMITIDA (%s)\n", nativeSkip.c_str());

    if (bench) {
        std::vector<BenchCase> cases;
        auto add = [&](const std::string& name, const std::string& file, UINT groups = kNumGroups) {
            cases.push_back({name, groups, CreatePso(g, ReadBinary(shaderDir / file), name.c_str()), {}});
        };
        add("lógica64 con barreras", "prefix_logical64.cso");
        add("lógica64 sin barreras", "prefix_logical64_nobarrier.cso");
        add("lógica64 en grupos de 256 con barreras", "prefix_logical256.cso", kNumElems / 256);
        add("lógica64 en grupos de 256 sin barreras", "prefix_logical256_nobarrier.cso", kNumElems / 256);
        if (havePhysical) add("física (WavePrefixSum)", "prefix_wave_default.cso");
        add("divergencia lógica64", "divergence_logical64.cso");
        add("divergencia lógica64 en grupos de 256", "divergence_logical256.cso", kNumElems / 256);
        if (havePhysical) add("divergencia física", "divergence_wave.cso");
        add("anidados lógica64", "nested_logical64.cso");
        add("anidados lógica64 en grupos de 256", "nested_logical256.cso", kNumElems / 256);
        if (havePhysical) add("anidados física", "nested_wave.cso");
        add("tres niveles con return lógica64", "deep_logical64.cso");
        add("tres niveles con return lógica64 en grupos de 256", "deep_logical256.cso", kNumElems / 256);
        if (havePhysical) add("tres niveles con return física", "deep_wave.cso");
        add("floats lógica64", "float_logical64.cso");
        add("floats lógica64 en grupos de 256", "float_logical256.cso", kNumElems / 256);
        add("floats con divergencia lógica64", "float_divergence_logical64.cso");
        add("floats con divergencia lógica64 en grupos de 256", "float_divergence_logical256.cso", kNumElems / 256);
        if (havePhysical) add("floats con divergencia física", "float_divergence_wave.cso");
        add("floats anidados lógica64", "float_nested_logical64.cso");
        add("floats anidados lógica64 en grupos de 256", "float_nested_logical256.cso", kNumElems / 256);
        if (havePhysical) add("floats anidados física", "float_nested_wave.cso");
        for (const auto& t : specials) {
            add(t.base + " lógica64", t.base + "_logical64.cso");
            add(t.base + " lógica64 en grupos de 256", t.base + "_logical256.cso", kNumElems / 256);
            if (havePhysical) add(t.base + " física", t.base + "_wave.cso");
        }
        RunBench(g, cases);
    }

    const size_t debugErrors = debug ? PrintDebugMessages(g.device.Get()) : 0;
    debugDump.device = nullptr;
    const int code = (mismatches > 0) ? kExitLogicalFail : (debugErrors > 0) ? kExitSetupError : kExitPass;
    std::printf("Código de salida: %d\n", code);
    return code;
}

}  // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    try {
        return Run(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ERROR: %s\n", e.what());
        return kExitSetupError;
    }
}
