// ¿Lee un pipeline guardado en caché con los samplers de su firma raíz cuando lo carga otro proceso? Se
// incluye desde main.cpp (--cache). Usa la firma raíz de streaming.h, la lectura de bc.h y el dibujo de output.h.
#pragma once

constexpr const char* kCacheKinds[] = {"gráficos", "cómputo", "malla", "gráficos, shader grande", "cómputo, shader grande"};
constexpr float kCacheExpected[]    = {0, 0.25f, 1.1875f};  // lo que dan, en la textura de abajo, los samplers sin filtrar, lineal y trilineal

// Lo que crea un proceso además de los tres samplers suyos. Los samplers van por número: 0 a 2, los suyos; de
// 10 en adelante, trilineales con MipLODBias distinto.
struct CachePrefix {
    const char*      name;
    std::vector<int> before, after;
    bool             released = false;  // los de antes, ya soltados cuando crea los suyos
};
const CachePrefix kCachePrefixes[] = {
    {"nada"},
    {"otros 10 antes", {10, 11, 12, 13, 14, 15, 16, 17, 18, 19}},
    {"los suyos al revés", {2, 1, 0}},
    {"otros 10 después", {}, {10, 11, 12, 13, 14, 15, 16, 17, 18, 19}},
    {"otros 10, liberados", {10, 11, 12, 13, 14, 15, 16, 17, 18, 19}, {}, true},
    {"preludio", {10, 11, 12, 13, 14, 0, 1, 2, 15, 16, 17, 18, 19}},
    {"preludio, 10 más", {10, 11, 12, 13, 14, 0, 1, 2, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29}},
    {"uno más, preludio", {20, 10, 11, 12, 13, 14, 0, 1, 2, 15, 16, 17, 18, 19}},
    {"preludio desordenado", {0, 1, 2, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19}},
    {"preludio, liberado", {10, 11, 12, 13, 14, 0, 1, 2, 15, 16, 17, 18, 19}, {}, true},
    {"liberado, 10 más", {10, 11, 12, 13, 14, 0, 1, 2, 15, 16, 17, 18, 19}, {20, 21, 22, 23, 24, 25, 26, 27, 28, 29}, true},
};
// Qué crea el proceso que guarda y qué el que lee. En malla y con shaders grandes, solo los marcados.
struct CacheRow { int writer, reader; bool all; };
constexpr CacheRow kCacheRows[] = {{0, 0, true}, {0, 1, true}, {0, 2, true}, {0, 3, false}, {0, 4, false}, {0, 10, false},
                                   {1, 0, false}, {1, 1, true}, {1, 2, false}, {1, 3, false}, {1, 4, false},
                                   {5, 0, false}, {5, 4, false}, {5, 5, false}, {5, 6, true}, {5, 7, true}, {5, 8, false}, {5, 9, false}, {5, 10, false}};

struct CacheResult {
    HRESULT hr = E_FAIL;
    float   v[3] = {}, later[3] = {};  // later: con el mismo pipeline, 1 s después si lo primero está mal
    double  ms = 0;                    // en crear o cargar el pipeline
};

bool CacheEquals(const float* v, const float* to) {
    for (int i = 0; i < 3; ++i)
        if (!(std::abs(v[i] - to[i]) <= 1.0f / 128)) return false;
    return true;
}

ComPtr<ID3D12RootSignature> CreateCacheRoot(ID3D12Device* dev, const std::vector<int>& ids, UINT space = 0) {
    const D3D12_FILTER filters[] = {D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D12_FILTER_MIN_MAG_MIP_LINEAR};
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    for (const int id : ids) {
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter         = filters[std::min(id, 2)];
        s.AddressU       = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.MipLODBias     = id < 3 ? 0 : 0.5f * static_cast<float>(id - 9);
        s.MaxLOD         = D3D12_FLOAT32_MAX;
        s.ShaderRegister = static_cast<UINT>(samplers.size());
        samplers.push_back(s);
    }
    return CreateStreamRootSignature(dev, samplers.data(), static_cast<UINT>(samplers.size()), space);
}

// Lo que daría si la caché guardara el puesto de cada sampler en una tabla del proceso, por orden de creación.
// Un puesto soltado conserva lo que tenía: se da al mismo sampler si vuelve y, si no, al primero que llegue.
std::vector<int> CachePlaces(const CachePrefix& p) {
    std::vector<int> places, taken;
    auto add = [&](const std::vector<int>& ids) {
        for (const int id : ids) {
            size_t i = std::find(places.begin(), places.end(), id) - places.begin();
            if (i == places.size()) i = std::find(taken.begin(), taken.end(), 0) - taken.begin();
            if (i == places.size()) places.push_back(id), taken.push_back(1);
            places[i] = id;
            taken[i]  = 1;
        }
    };
    add(p.before);
    if (p.released) std::fill(taken.begin(), taken.end(), 0);
    add({0, 1, 2});
    add(p.after);
    return places;
}
void CacheTableModel(int writer, int reader, float out[3]) {
    const std::vector<int> saved = CachePlaces(kCachePrefixes[writer]), now = CachePlaces(kCachePrefixes[reader]);
    for (int i = 0; i < 3; ++i) {
        const size_t place = std::find(saved.begin(), saved.end(), i) - saved.begin();
        const int id = place < now.size() ? now[place] : 0;  // un puesto vacío lee sin filtrar
        out[i] = id < 3 ? kCacheExpected[id] : id == 10 ? 3.0625f : 4.0f;  // solo el primero de los otros llega a mezclar los dos niveles
    }
}

// Los gráficos con mesh shader no tienen otra forma de describirse.
template <D3D12_PIPELINE_STATE_SUBOBJECT_TYPE kType, typename T>
struct alignas(void*) CachePart {
    D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type = kType;
    T                                   value{};
};
struct CacheMeshDesc {
    CachePart<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE, ID3D12RootSignature*>              root;
    CachePart<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS, D3D12_SHADER_BYTECODE>                         ms;
    CachePart<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS, D3D12_SHADER_BYTECODE>                         ps;
    CachePart<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER, D3D12_RASTERIZER_DESC>                 rasterizer;
    CachePart<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL, D3D12_DEPTH_STENCIL_DESC>           depth;
    CachePart<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY, D3D12_PRIMITIVE_TOPOLOGY_TYPE> topology;  // sin él, el runtime no acepta lo guardado
    CachePart<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS, D3D12_RT_FORMAT_ARRAY>      formats;
    CachePart<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO, D3D12_CACHED_PIPELINE_STATE>           cached;
};

void WriteBinary(const fs::path& p, const void* data, size_t bytes) {
    std::ofstream f(p, std::ios::binary);
    if (!f.write(static_cast<const char*>(data), static_cast<std::streamsize>(bytes))) throw std::runtime_error("No se pudo escribir " + p.string());
}

// Un solo caso, en su propio proceso: "tipo qué_crea origen número". Origen: -1 compila y guarda, 0 en frío,
// 1 CachedPSO, 2 biblioteca. El número hace distinta la firma raíz.
size_t RunCacheCase(Gpu& g, const fs::path& shaderDir, const fs::path& dir, const std::string& text) {
    int kind = 0, prefix = 0, source = 0;
    UINT unique = 0;
    if (sscanf_s(text.c_str(), "%d %d %d %u", &kind, &prefix, &source, &unique) != 4 || kind < 0 || kind >= static_cast<int>(std::size(kCacheKinds)) ||
        prefix < 0 || prefix >= static_cast<int>(std::size(kCachePrefixes)))
        throw std::runtime_error("Caso no válido: " + text);
    ID3D12Device* dev = g.device.Get();
    const bool compute = kind == 1 || kind == 4, mesh = kind == 2;
    const CachePrefix& p = kCachePrefixes[prefix];
    ComPtr<ID3D12RootSignature> before, after;
    if (!p.before.empty()) before = CreateCacheRoot(dev, p.before);
    if (p.released) before.Reset();
    const auto root = CreateCacheRoot(dev, {0, 1, 2}, unique);
    if (!p.after.empty()) after = CreateCacheRoot(dev, p.after);

    const std::vector<uint8_t> geometry = ReadBinary(shaderDir / (mesh ? "cache_ms.cso" : "output_vs.cso"));
    const std::vector<uint8_t> code     = ReadBinary(shaderDir / (std::string(compute ? "cache_cs" : "cache_ps") + (kind >= 3 ? "_big.cso" : ".cso")));
    const std::vector<uint8_t> blob     = source == 1 ? ReadBinary(dir / "wave64_cache.blob") : std::vector<uint8_t>{};
    const std::vector<uint8_t> stored   = source == 2 ? ReadBinary(dir / "wave64_cache.lib") : std::vector<uint8_t>{};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC gd{};
    gd.pRootSignature                  = root.Get();
    gd.VS                              = {geometry.data(), geometry.size()};
    gd.PS                              = {code.data(), code.size()};
    gd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    gd.SampleMask                      = UINT_MAX;
    gd.RasterizerState.FillMode        = D3D12_FILL_MODE_SOLID;
    gd.RasterizerState.CullMode        = D3D12_CULL_MODE_NONE;
    gd.RasterizerState.DepthClipEnable = TRUE;
    gd.PrimitiveTopologyType           = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    gd.NumRenderTargets                = 1;
    gd.RTVFormats[0]                   = kRgba32f.format;
    gd.SampleDesc.Count                = 1;
    gd.CachedPSO                       = {blob.data(), blob.size()};
    D3D12_COMPUTE_PIPELINE_STATE_DESC cd{};
    cd.pRootSignature = root.Get();
    cd.CS             = gd.PS;
    cd.CachedPSO      = gd.CachedPSO;
    CacheMeshDesc md;
    md.root.value       = root.Get();
    md.ms.value         = gd.VS;
    md.ps.value         = gd.PS;
    md.rasterizer.value = gd.RasterizerState;
    md.topology.value   = gd.PrimitiveTopologyType;
    md.formats.value    = {{kRgba32f.format}, 1};
    md.cached.value     = gd.CachedPSO;
    const D3D12_PIPELINE_STATE_STREAM_DESC sd{sizeof(md), &md};

    CacheResult result;
    ComPtr<ID3D12PipelineState> pso;
    ComPtr<ID3D12Device2> dev2;
    ComPtr<ID3D12PipelineLibrary> library;
    ComPtr<ID3D12PipelineLibrary1> library1;
    Check(g.device.As(&dev2), "ID3D12Device2");
    result.hr = source == 2 ? dev2->CreatePipelineLibrary(stored.data(), stored.size(), IID_PPV_ARGS(&library)) : S_OK;
    if (SUCCEEDED(result.hr) && library) Check(library.As(&library1), "ID3D12PipelineLibrary1");
    if (SUCCEEDED(result.hr)) {
        const auto start = std::chrono::steady_clock::now();
        if (library) result.hr = mesh ? library1->LoadPipeline(L"pso", &sd, IID_PPV_ARGS(&pso))
                               : compute ? library->LoadComputePipeline(L"pso", &cd, IID_PPV_ARGS(&pso)) : library->LoadGraphicsPipeline(L"pso", &gd, IID_PPV_ARGS(&pso));
        else         result.hr = mesh ? dev2->CreatePipelineState(&sd, IID_PPV_ARGS(&pso))
                               : compute ? dev->CreateComputePipelineState(&cd, IID_PPV_ARGS(&pso)) : dev->CreateGraphicsPipelineState(&gd, IID_PPV_ARGS(&pso));
        result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
    if (SUCCEEDED(result.hr)) {
        // Nivel 0: 0 y 1; nivel 1: 4.
        const float levels[2][4] = {{0, 1, 0, 1}, {4}};
        std::vector<std::vector<uint8_t>> mips;
        for (int m = 0; m < 2; ++m) mips.emplace_back(reinterpret_cast<const uint8_t*>(levels[m]), reinterpret_cast<const uint8_t*>(levels[m] + (m == 0 ? 4 : 1)));
        auto read = [&](float out[3]) {
            if (compute) {
                const auto values = ReadOnGpu(g, root.Get(), pso.Get(), DXGI_FORMAT_R32_FLOAT, 2, mips, 1);
                std::memcpy(out, values.data(), sizeof(result.v));
            } else {
                const GpuTexture texture = UploadTexture(g, DXGI_FORMAT_R32_FLOAT, 2, mips);
                const auto image = RunOutputPasses(g, root.Get(), kRgba32f, DXGI_FORMAT_UNKNOWN, {{pso.Get(), 0, texture.descriptors.Get(), mesh}}).color[0];
                std::memcpy(out, image.data(), sizeof(result.v));
            }
        };
        read(result.v);
        if (source == 2) {
            if (!CacheEquals(result.v, kCacheExpected)) Sleep(1000);
            read(result.later);
        }
    }
    if (source < 0) {
        ComPtr<ID3DBlob> cached;
        Check(result.hr, "CreatePipelineState (caché)");
        Check(pso->GetCachedBlob(&cached), "GetCachedBlob");
        WriteBinary(dir / "wave64_cache.blob", cached->GetBufferPointer(), cached->GetBufferSize());
        Check(dev2->CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(&library)), "CreatePipelineLibrary");
        Check(library->StorePipeline(L"pso", pso.Get()), "StorePipeline");
        std::vector<uint8_t> bytes(library->GetSerializedSize());
        Check(library->Serialize(bytes.data(), bytes.size()), "ID3D12PipelineLibrary::Serialize");
        WriteBinary(dir / "wave64_cache.lib", bytes.data(), bytes.size());
    }
    WriteBinary(dir / "wave64_cache_result.bin", &result, sizeof(result));
    return 0;
}

// Lanza este mismo programa con un caso y lee lo que ha dejado.
CacheResult LaunchCacheCase(int adapter, bool debug, const fs::path& shaderDir, const fs::path& dir, const std::string& text) {
    wchar_t exe[MAX_PATH] = {};
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) throw std::runtime_error("GetModuleFileNameW falló");
    std::wstring line = L"\"" + std::wstring(exe) + L"\" --shaders \"" + shaderDir.wstring() + L"\" --cache \"" + dir.wstring() + L"\" --case \"" + fs::path(text).wstring() + L"\"";
    if (adapter >= 0) line += L" --adapter " + std::to_wstring(adapter);
    if (debug) line += L" --debug";
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    const HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb         = sizeof(si);
    si.dwFlags    = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = nul;
    PROCESS_INFORMATION pi{};
    const BOOL started = CreateProcessW(exe, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi);
    CloseHandle(nul);
    if (!started) throw std::runtime_error("CreateProcessW falló");
    DWORD code = WAIT_TIMEOUT;
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else                                                          TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    const fs::path file = dir / "wave64_cache_result.bin";
    if (code != 0) throw std::runtime_error("El caso \"" + text + "\" acabó con el código " + std::to_string(code));
    const std::vector<uint8_t> bytes = ReadBinary(file);
    fs::remove(file);
    CacheResult r;
    if (bytes.size() != sizeof(r)) throw std::runtime_error("Resultado no válido en " + file.string());
    std::memcpy(&r, bytes.data(), sizeof(r));
    return r;
}

// Devuelve cuántas filas fallan.
size_t RunCache(Gpu& g, int adapter, bool debug, const fs::path& shaderDir, const fs::path& dir) {
    std::printf("\n=== Caché de pipelines: cada lectura en su proceso; sin filtrar, lineal y trilineal deben dar 0, 0.25 y 1.1875 ===\n");
    D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7{};
    const bool mesh = SUCCEEDED(g.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &options7, sizeof(options7))) && options7.MeshShaderTier != D3D12_MESH_SHADER_TIER_NOT_SUPPORTED;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    UINT unique = static_cast<UINT>(now.QuadPart) & 0x3FFFFFFF;
    size_t failed = 0, wrong = 0, asTable = 0, rejected = 0, reads = 0;
    for (int kind = 0; kind < static_cast<int>(std::size(kCacheKinds)); ++kind) {
        if (kind == 2 && !mesh) {
            std::printf("  %s: OMITIDA (el adaptador no tiene mesh shaders)\n", kCacheKinds[kind]);
            continue;
        }
        std::printf("  %s\n", kCacheKinds[kind]);
        std::printf("  al guardar      | al leer              | en frío        | CachedPSO      | otra vez       | tras en frío   | biblioteca     | 1 s después    | veredicto\n");
        std::vector<double> times[5];  // de las filas en las que los puestos cambian
        for (const CacheRow& row : kCacheRows) {
            if (kind >= 2 && !row.all) continue;
            auto launch = [&](int prefix, int source) {
                return LaunchCacheCase(adapter, debug, shaderDir, dir,
                                       std::to_string(kind) + " " + std::to_string(prefix) + " " + std::to_string(source) + " " + std::to_string(unique));
            };
            // Tres pipelines que el driver no ha visto nunca: si no, puede usar su propia caché en vez de esta.
            CacheResult cells[6];
            launch(row.writer, -1);
            cells[0] = launch(row.reader, 0);
            cells[3] = launch(row.reader, 1);
            ++unique;
            launch(row.writer, -1);
            cells[1] = launch(row.reader, 1);
            cells[2] = launch(row.reader, 1);
            ++unique;
            launch(row.writer, -1);
            cells[4] = cells[5] = launch(row.reader, 2);
            std::copy(cells[4].later, cells[4].later + 3, cells[5].v);
            ++unique;

            Pad(kCachePrefixes[row.writer].name, 15);
            std::printf("|");
            Pad(kCachePrefixes[row.reader].name, 20);
            bool pass = true;
            float table[3];
            CacheTableModel(row.writer, row.reader, table);
            const bool moved = !std::equal(table, table + 3, kCacheExpected);
            for (const CacheResult& r : cells) {
                ++reads;
                if (moved && &r < cells + 5) times[&r - cells].push_back(r.ms);
                char cell[64];
                if (FAILED(r.hr)) {  // el driver puede no aceptarlo: quien lo usa lo compila entonces
                    std::snprintf(cell, sizeof(cell), "rechaza");
                    ++rejected;
                    pass = pass && &r != cells;
                } else if (CacheEquals(r.v, kCacheExpected)) {
                    std::snprintf(cell, sizeof(cell), "bien");
                } else {
                    std::snprintf(cell, sizeof(cell), "%g %g %g", r.v[0], r.v[1], r.v[2]);
                    ++wrong;
                    asTable += CacheEquals(r.v, table);
                    pass = false;
                }
                std::printf(" | %-14s", cell);
            }
            failed += !pass;
            std::printf(" | %s\n", pass ? "PASS" : "FAIL");
        }
        std::printf("  ms, mediana si cambian los puestos    ");
        for (auto& t : times) {
            std::sort(t.begin(), t.end());
            std::printf(" | %-14.2f", t[t.size() / 2]);
        }
        std::printf(" |\n");
    }
    for (const char* file : {"wave64_cache.blob", "wave64_cache.lib"}) fs::remove(dir / file);
    std::printf("  %zu de %zu lecturas con otros samplers, %zu de ellas como si la caché guardara su puesto en una tabla del proceso; %zu rechazadas\n", wrong, reads, asTable, rejected);
    std::printf("Caché: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
