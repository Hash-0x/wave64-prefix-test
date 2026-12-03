// Standalone WARP-only texture demo. The main benchmark stays unchanged.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
namespace {
void Check(HRESULT hr, const char* op) {
    if (FAILED(hr)) {
        char status[20]{};
        std::snprintf(status, sizeof(status), " (0x%08lX)", static_cast<unsigned long>(hr));
        throw std::runtime_error(std::string(op) + status);
    }
}

struct Gpu {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12RootSignature> rootSignature;
    HANDLE event = nullptr;
    UINT64 fenceValue = 0;
    ~Gpu() { if (event) CloseHandle(event); }
};

void InitWarp(Gpu& g) {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> adapter;
    Check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "CreateDXGIFactory2");
    Check(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "EnumWarpAdapter");
    DXGI_ADAPTER_DESC1 desc{};
    Check(adapter->GetDesc1(&desc), "GetDesc1");
    if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
        throw std::runtime_error("this demo requires the WARP software adapter");
    Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g.device)), "D3D12CreateDevice (WARP)");
    D3D12_COMMAND_QUEUE_DESC queue{};
    queue.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    Check(g.device->CreateCommandQueue(&queue, IID_PPV_ARGS(&g.queue)), "CreateCommandQueue");
    Check(g.device->CreateCommandAllocator(queue.Type, IID_PPV_ARGS(&g.allocator)), "CreateCommandAllocator");
    Check(g.device->CreateCommandList(0, queue.Type, g.allocator.Get(), nullptr, IID_PPV_ARGS(&g.list)), "CreateCommandList");
    Check(g.list->Close(), "Close initial command list");
    Check(g.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g.fence)), "CreateFence");
    g.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g.event) throw std::runtime_error("CreateEventW failed");
}

void WaitForGpu(Gpu& g) {
    Check(g.queue->Signal(g.fence.Get(), ++g.fenceValue), "Signal (WARP)");
    Check(g.fence->SetEventOnCompletion(g.fenceValue, g.event), "SetEventOnCompletion");
    if (WaitForSingleObject(g.event, INFINITE) != WAIT_OBJECT_0)
        throw std::runtime_error("WARP completion wait failed");
    Check(g.device->GetDeviceRemovedReason(), "WARP device removed");
}

fs::path ExeDir() {
    wchar_t path[32768]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(sizeof(path) / sizeof(*path)));
    if (!n || n >= sizeof(path) / sizeof(*path)) throw std::runtime_error("cannot resolve exe path");
    return fs::path(path).parent_path();
}

std::vector<uint8_t> ReadBinary(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("missing shader: " + path.string());
    std::vector<uint8_t> data(std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{});
    if (data.empty()) throw std::runtime_error("empty shader: " + path.string());
    return data;
}

ComPtr<ID3D12PipelineState> CreatePso(Gpu& g, const std::vector<uint8_t>& bytes, const char* op) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = g.rootSignature.Get();
    desc.CS = {bytes.data(), bytes.size()};
    ComPtr<ID3D12PipelineState> result;
    Check(g.device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&result)), op);
    return result;
}

ComPtr<ID3D12Resource> CreateReadback(ID3D12Device* device, UINT64 size) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> result;
    Check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
              D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&result)), "CreateReadback");
    return result;
}

struct NightFrames { std::vector<uint32_t> before, after; };
#include "rdna2_night_texture.h"
#include "rdna2_luxcore_test.h"
#include "rdna2_luxcore_blur.h"

void WritePpm(const fs::path& path, UINT width, UINT height, const std::vector<uint32_t>& pixels) {
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out << "P6\n" << width << " " << height << "\n255\n";
    for (const uint32_t p : pixels) {
        const uint8_t rgb[] = {static_cast<uint8_t>(p), static_cast<uint8_t>(p >> 8), static_cast<uint8_t>(p >> 16)};
        out.write(reinterpret_cast<const char*>(rgb), sizeof(rgb));
    }
    out.close();
}

void Render(Gpu& g, const fs::path& output, UINT width, UINT height, bool threeD = false,
            bool nativeImage = false) {
    const auto frames = RenderNightTextures(g, width, height, threeD, nativeImage);
    size_t matches = 0;
    for (size_t i = 0; i < frames.before.size(); ++i) {
        const uint32_t p = frames.before[i];
        const uint32_t r = (p & 255u) / 4u;
        const uint32_t green = ((p / 256u) % 256u) / 2u;
        const uint32_t b = ((p / 65536u) % 256u) / 2u + 48u;
        const uint32_t ref = 0xFF000000u + b * 65536u + green * 256u + r;
        matches += (p >> 24) == 255u && frames.after[i] == ref;
    }
    if (matches != frames.before.size()) throw std::runtime_error("texture filter differs from CPU reference");
    std::printf("WARP texturas %ux%u: %zu/%zu pixeles correctos\n",
                width, height, matches, frames.before.size());
    fs::create_directories(output);
    WritePpm(output / "antes.ppm", width, height, frames.before);
    WritePpm(output / "despues.ppm", width, height, frames.after);
}
constexpr uint32_t kOutlineColor = 0xffecd75au;

size_t VerifyOutline(const NightFrames& frames, UINT width, UINT height) {
    const auto green = [&](UINT x, UINT y) {
        return static_cast<int>((frames.before[static_cast<size_t>(y) * width + x] / 256u) % 256u);
    };
    size_t matches = 0, edges = 0;
    for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) {
            const size_t i = static_cast<size_t>(y) * width + x;
            const int dx = std::abs(green(x == 0 ? 0 : x - 1, y) - green(std::min(x + 1, width - 1), y));
            const int dy = std::abs(green(x, y == 0 ? 0 : y - 1) - green(x, std::min(y + 1, height - 1)));
            const bool edge = dx >= 28 || dy >= 28;
            const uint32_t ref = edge ? kOutlineColor : frames.before[i];
            matches += (frames.before[i] >> 24) == 255u && frames.after[i] == ref;
            edges += edge;
        }
    }
    if (matches != frames.before.size() || edges == 0 || edges == frames.before.size())
        throw std::runtime_error("outline verification failed or the scene lacks both edge and flat pixels");
    return edges;
}

void RenderMotion(Gpu& g, const fs::path& output) {
    const auto corner = RenderNightTextures(g, 5, 4, false, false, true);
    VerifyOutline(corner, 5, 4);
    for (const size_t index : {0u, 4u, 15u, 19u})
        if (corner.after[index] != corner.before[index])
            throw std::runtime_error("flat corner generated a false edge");
    std::printf("WARP esquinas: 20/20 pixeles, cuatro esquinas intactas\n");

    constexpr UINT width = 640, height = 360;
    constexpr int frames = 8;
    NightFrames prior;
    for (int frame = 0; frame < frames; ++frame) {
        auto result = RenderNightTextures(g, width, height, true, false, true, -.8f + float(frame) * .55f);
        const size_t edges = VerifyOutline(result, width, height);
        if (frame > 0) {
            size_t changedScene = 0, changedOutline = 0;
            for (size_t i = 0; i < result.before.size(); ++i) {
                changedScene += result.before[i] != prior.before[i];
                changedOutline += (result.after[i] == kOutlineColor) != (prior.after[i] == kOutlineColor);
            }
            if (changedScene < 300 || changedOutline < 50)
                throw std::runtime_error("buggy or contours did not move between frames");
        }
        const auto dir = output / ("frame-" + std::to_string(frame));
        fs::create_directories(dir);
        WritePpm(dir / "antes.ppm", width, height, result.before);
        WritePpm(dir / "despues.ppm", width, height, result.after);
        std::printf("WARP cuadro %d: %u/%u pixeles, %zu de contorno\n",
                    frame, width * height, width * height, edges);
        prior = std::move(result);
    }
}
#include "rdna2_vkquake_probe.h"
#include "rdna2_stk_motion.h"
#include "rdna2_openmw_fresnel.h"
#include "rdna2_openmw_ripples.h"

void VerifyGraphicsPipeline(Gpu& g, const fs::path& output) {
    constexpr UINT width = 640, height = 360, pixels = width * height;
    std::vector<uint32_t> first;
    for (const bool alternate : {false, true}) {
        const auto reference = RenderNightTextures(g, width, height, true, true, false, 0.0f,
                                                   MeshRoute::Reference, alternate);
        const auto vertex = RenderNightTextures(g, width, height, true, true, false, 0.0f,
                                                MeshRoute::TranslatedVS, alternate);
        auto full = RenderNightTextures(g, width, height, true, true, false, 0.0f,
                                        MeshRoute::TranslatedVSPS, alternate);
        UINT vsMatch = 0, allMatch = 0, postMatch = 0, geometry = 0, cameraDifference = 0;
        for (UINT i = 0; i < pixels; ++i) {
            vsMatch += vertex.before[i] == reference.before[i] && vertex.after[i] == reference.after[i];
            allMatch += full.before[i] == reference.before[i] && full.after[i] == reference.after[i];
            const uint32_t p = full.before[i];
            const uint32_t r = (p & 255u) / 4u;
            const uint32_t green = ((p / 256u) % 256u) / 2u;
            const uint32_t b = ((p / 65536u) % 256u) / 2u + 48u;
            postMatch += (p >> 24) == 255u && full.after[i] == 0xFF000000u + b * 65536u + green * 256u + r;
            geometry += p != kGraphicsClear;
            if (alternate) cameraDifference += p != first[i];
        }
        std::printf("WARP camara %u: VS %u/%u, VS+PS %u/%u, posproceso %u/%u, malla %u, diferencia %u\n",
                    alternate ? 2u : 1u, vsMatch, pixels, allMatch, pixels, postMatch, pixels, geometry, cameraDifference);
        if (vsMatch != pixels || allMatch != pixels || postMatch != pixels || geometry < 1000
                || geometry > pixels - 1000 || (alternate && cameraDifference < 1000))
            throw std::runtime_error("translated graphics pipeline does not match the reference");
        const auto dir = output / (alternate ? "camara-2" : "camara-1");
        fs::create_directories(dir);
        WritePpm(dir / "antes.ppm", width, height, full.before);
        WritePpm(dir / "despues.ppm", width, height, full.after);
        if (!alternate) first = std::move(full.before);
    }
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    const bool luxBlur = argc == 2 && std::wcscmp(argv[1], L"--luxcore-blur") == 0;
    if (luxBlur || (argc == 2 && std::wcscmp(argv[1], L"--luxcore-linear") == 0)) {
        try {
            Gpu g;
            InitWarp(g);
            return luxBlur ? VerifyLuxCoreBlur(g) : VerifyLuxCoreLinear(g);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "ERROR: %s\n", e.what());
            return 2;
        }
    }
    const bool pondCompute = argc > 1 && std::wcscmp(argv[1], L"--openmw-pond-compute") == 0;
    const bool waveCompute = argc > 1 && std::wcscmp(argv[1], L"--openmw-compute") == 0;
    const bool pond = pondCompute || (argc > 1 && std::wcscmp(argv[1], L"--openmw-pond") == 0);
    const bool ripples = argc > 1 && std::wcscmp(argv[1], L"--openmw-ripples") == 0;
    const bool openmw = argc > 1 && std::wcscmp(argv[1], L"--openmw-fresnel") == 0;
    const bool stk = argc > 1 && std::wcscmp(argv[1], L"--stk-motion") == 0;
    const bool quake = argc > 1 && std::wcscmp(argv[1], L"--vkquake-fog") == 0;
    const bool graphics = argc > 1 && std::wcscmp(argv[1], L"--3d-translated-graphics") == 0;
    const bool motion = argc > 1 && std::wcscmp(argv[1], L"--3d-moving-outline") == 0;
    const bool nativeImage = argc > 1 && std::wcscmp(argv[1], L"--3d-native-image") == 0;
    const bool threeD = nativeImage || (argc > 1 && std::wcscmp(argv[1], L"--3d") == 0);
    const int first = threeD || motion || graphics || quake || stk || openmw || ripples || pond || waveCompute ? 2 : 1;
    if (argc > first + 1) {
        std::fprintf(stderr, "Uso: rdna2_night_textures.exe [--3d | --3d-native-image | --3d-moving-outline | --3d-translated-graphics | --vkquake-fog | --stk-motion | --openmw-fresnel | --openmw-ripples | --openmw-pond | --openmw-compute | --openmw-pond-compute] [carpeta]\n");
        return 2;
    }
    const fs::path output = argc > first ? fs::path(argv[first]) :
                            fs::path(pondCompute ? L"rdna2-openmw-pond-compute" : waveCompute ? L"rdna2-openmw-compute" : pond ? L"rdna2-openmw-pond" : ripples ? L"rdna2-openmw-ripples" : openmw ? L"rdna2-openmw-fresnel" : stk ? L"rdna2-stk-motion" : quake ? L"rdna2-vkquake-fog" : graphics ? L"rdna2-translated-graphics" :
                                     motion ? L"rdna2-moving-outline" :
                                     nativeImage ? L"rdna2-native-image" :
                                     (threeD ? L"rdna2-night-3d" : L"rdna2-night-textures"));
    try {
        Gpu g;
        InitWarp(g);
        if (ripples || pond || waveCompute) {
            VerifyOpenMWRipples(g, output, pond, waveCompute || pondCompute);
        } else if (openmw) {
            VerifyOpenMWFresnel(g, output);
        } else if (stk) {
            VerifyStkMotion(g, output);
        } else if (quake) {
            VerifyQuakeFog(g, output);
        } else if (graphics) {
            VerifyGraphicsPipeline(g, output);
        } else if (motion) {
            RenderMotion(g, output);
        } else if (threeD) {
            Render(g, output, 640, 360, true, nativeImage);
        } else {
            Render(g, output, 320, 180);
            Render(g, output / "borde", 319, 179);
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ERROR: %s\n", e.what());
        return 2;
    }
}
