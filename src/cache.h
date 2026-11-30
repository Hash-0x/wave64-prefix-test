// ¿Lee un pipeline guardado en caché con los samplers de su firma raíz cuando lo carga otro proceso? Se
// incluye desde main.cpp (--cache). Usa la firma raíz de streaming.h, la lectura de bc.h y el dibujo de output.h.
#pragma once

constexpr const char* kCacheKinds[]   = {"gráficos", "cómputo"};
constexpr const char* kCachePrefixes[] = {"nada", "otros 10 antes", "los suyos al revés", "otros 10 después", "otros 10, liberados"};
constexpr int kCacheWriters[] = {0, 1};                // qué crea antes el proceso que guarda
constexpr float kCacheExpected[] = {0, 0.25f, 1.1875f};  // lo que dan, en la textura de abajo, los samplers sin filtrar, lineal y trilineal

struct CacheResult {
    HRESULT hr = E_FAIL;
    float   v[3] = {};
};

D3D12_STATIC_SAMPLER_DESC CacheSampler(D3D12_FILTER filter, float bias, UINT index) {
    D3D12_STATIC_SAMPLER_DESC s{};
    s.Filter         = filter;
    s.AddressU       = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    s.MipLODBias     = bias;
    s.MaxLOD         = D3D12_FLOAT32_MAX;
    s.ShaderRegister = index;
    return s;
}

std::vector<D3D12_STATIC_SAMPLER_DESC> CacheOwnSamplers(bool reversed) {
    const D3D12_FILTER filters[] = {D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D12_FILTER_MIN_MAG_MIP_LINEAR};
    std::vector<D3D12_STATIC_SAMPLER_DESC> s;
    for (UINT i = 0; i < 3; ++i) s.push_back(CacheSampler(filters[reversed ? 2 - i : i], 0, i));
    return s;
}

std::vector<D3D12_STATIC_SAMPLER_DESC> CacheOtherSamplers() {
    std::vector<D3D12_STATIC_SAMPLER_DESC> s;
    for (UINT i = 0; i < 10; ++i) s.push_back(CacheSampler(D3D12_FILTER_MIN_MAG_MIP_LINEAR, 0.5f * static_cast<float>(i + 1), i));
    return s;
}

// Lo que daría si la caché guardara el puesto de cada sampler en una tabla del proceso, por orden de creación.
void CacheTableModel(int writer, int reader, float out[3]) {
    const std::vector<float> own(std::begin(kCacheExpected), std::end(kCacheExpected));
    std::vector<float> others(10, 4.0f), table = own;  // los otros 10: solo el primero llega a mezclar los dos niveles
    others[0] = 3.0625f;
    if (reader == 1) table.insert(table.begin(), others.begin(), others.end());
    if (reader == 2) std::reverse(table.begin(), table.end());
    if (reader == 3) table.insert(table.end(), others.begin(), others.end());
    for (size_t i = 0; i < 3; ++i) {
        const size_t place = i + (writer == 1 ? 10 : 0);
        out[i] = place < table.size() ? table[place] : 0;  // un puesto vacío lee sin filtrar
    }
}

fs::path CacheFile(const fs::path& dir, int kind, int writer, const char* extension) {
    return dir / ("wave64_cache_" + std::to_string(kind) + "_" + std::to_string(writer) + extension);
}

void WriteBinary(const fs::path& p, const void* data, size_t bytes) {
    std::ofstream f(p, std::ios::binary);
    if (!f.write(static_cast<const char*>(data), static_cast<std::streamsize>(bytes))) throw std::runtime_error("No se pudo escribir " + p.string());
}

// Un solo caso, en su propio proceso: "tipo quien_guarda quien_lee origen número"; con quien_lee -1, compila y
// guarda. Origen: 0 en frío, 1 CachedPSO, 2 biblioteca. El número hace distinta la firma raíz.
size_t RunCacheCase(Gpu& g, const fs::path& shaderDir, const fs::path& dir, const std::string& text) {
    int kind = 0, writer = 0, reader = 0, source = 0;
    UINT unique = 0;
    if (sscanf_s(text.c_str(), "%d %d %d %d %u", &kind, &writer, &reader, &source, &unique) != 5) throw std::runtime_error("Caso no válido: " + text);
    ID3D12Device* dev = g.device.Get();
    const bool saves = reader < 0;
    const int prefix = saves ? writer : reader;
    const auto own = CacheOwnSamplers(false), reversed = CacheOwnSamplers(true), others = CacheOtherSamplers();
    ComPtr<ID3D12RootSignature> first;
    if (prefix == 1 || prefix == 4) first = CreateStreamRootSignature(dev, others.data(), 10);
    if (prefix == 2) first = CreateStreamRootSignature(dev, reversed.data(), 3);
    if (prefix == 4) first.Reset();
    const auto root = CreateStreamRootSignature(dev, own.data(), 3, unique);
    if (prefix == 3) first = CreateStreamRootSignature(dev, others.data(), 10);

    const std::vector<uint8_t> vs = ReadBinary(shaderDir / "output_vs.cso"), ps = ReadBinary(shaderDir / "cache_ps.cso"), cs = ReadBinary(shaderDir / "cache_cs.cso");
    const std::vector<uint8_t> blob = source == 1 ? ReadBinary(CacheFile(dir, kind, writer, ".blob")) : std::vector<uint8_t>{};
    const std::vector<uint8_t> stored = source == 2 ? ReadBinary(CacheFile(dir, kind, writer, ".lib")) : std::vector<uint8_t>{};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC gd{};
    gd.pRootSignature                  = root.Get();
    gd.VS                              = {vs.data(), vs.size()};
    gd.PS                              = {ps.data(), ps.size()};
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
    cd.CS             = {cs.data(), cs.size()};
    cd.CachedPSO      = {blob.data(), blob.size()};

    CacheResult result;
    ComPtr<ID3D12PipelineState> pso;
    ComPtr<ID3D12Device1> dev1;
    ComPtr<ID3D12PipelineLibrary> library;
    if (source == 2) {
        result.hr = g.device.As(&dev1);
        if (SUCCEEDED(result.hr)) result.hr = dev1->CreatePipelineLibrary(stored.data(), stored.size(), IID_PPV_ARGS(&library));
        if (SUCCEEDED(result.hr))
            result.hr = kind == 0 ? library->LoadGraphicsPipeline(L"pso", &gd, IID_PPV_ARGS(&pso)) : library->LoadComputePipeline(L"pso", &cd, IID_PPV_ARGS(&pso));
    } else {
        result.hr = kind == 0 ? dev->CreateGraphicsPipelineState(&gd, IID_PPV_ARGS(&pso)) : dev->CreateComputePipelineState(&cd, IID_PPV_ARGS(&pso));
    }
    if (SUCCEEDED(result.hr)) {
        // Nivel 0: 0 y 1; nivel 1: 4.
        const float levels[2][4] = {{0, 1, 0, 1}, {4}};
        std::vector<std::vector<uint8_t>> mips;
        for (int m = 0; m < 2; ++m) mips.emplace_back(reinterpret_cast<const uint8_t*>(levels[m]), reinterpret_cast<const uint8_t*>(levels[m] + (m == 0 ? 4 : 1)));
        if (kind == 0) {
            const GpuTexture texture = UploadTexture(g, DXGI_FORMAT_R32_FLOAT, 2, mips);
            const auto image = RunOutputPasses(g, root.Get(), kRgba32f, DXGI_FORMAT_UNKNOWN, {{pso.Get(), 0, texture.descriptors.Get()}}).color[0];
            std::memcpy(result.v, image.data(), sizeof(result.v));
        } else {
            const auto values = ReadOnGpu(g, root.Get(), pso.Get(), DXGI_FORMAT_R32_FLOAT, 2, mips, 1);
            std::memcpy(result.v, values.data(), sizeof(result.v));
        }
    }
    if (saves) {
        ComPtr<ID3DBlob> cached;
        Check(result.hr, "CreatePipelineState (caché)");
        Check(pso->GetCachedBlob(&cached), "GetCachedBlob");
        WriteBinary(CacheFile(dir, kind, writer, ".blob"), cached->GetBufferPointer(), cached->GetBufferSize());
        Check(g.device.As(&dev1), "ID3D12Device1");
        Check(dev1->CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(&library)), "CreatePipelineLibrary");
        Check(library->StorePipeline(L"pso", pso.Get()), "StorePipeline");
        std::vector<uint8_t> bytes(library->GetSerializedSize());
        Check(library->Serialize(bytes.data(), bytes.size()), "ID3D12PipelineLibrary::Serialize");
        WriteBinary(CacheFile(dir, kind, writer, ".lib"), bytes.data(), bytes.size());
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
size_t RunCache(int adapter, bool debug, const fs::path& shaderDir, const fs::path& dir) {
    std::printf("\n=== Caché de pipelines: cada lectura en su proceso; sin filtrar, lineal y trilineal deben dar 0, 0.25 y 1.1875 ===\n");
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    UINT unique = static_cast<UINT>(now.QuadPart) & 0x3FFFFFFF;
    size_t failed = 0, wrong = 0, asTable = 0, rejected = 0;
    for (int kind = 0; kind < 2; ++kind) {
        std::printf("  %s\n", kCacheKinds[kind]);
        std::printf("  al guardar      | al leer              | en frío        | CachedPSO      | otra vez       | tras en frío   | biblioteca     | veredicto\n");
        for (const int writer : kCacheWriters) {
            for (int reader = 0; reader < static_cast<int>(std::size(kCachePrefixes)); ++reader) {
                auto launch = [&](int who, int source) {
                    return LaunchCacheCase(adapter, debug, shaderDir, dir,
                                           std::to_string(kind) + " " + std::to_string(writer) + " " + std::to_string(who) + " " + std::to_string(source) + " " + std::to_string(unique));
                };
                // Tres pipelines que el driver no ha visto nunca: si no, puede usar su propia caché en vez de esta.
                CacheResult cells[5];
                launch(-1, 0);
                cells[0] = launch(reader, 0);
                cells[3] = launch(reader, 1);
                ++unique;
                launch(-1, 0);
                cells[1] = launch(reader, 1);
                cells[2] = launch(reader, 1);
                ++unique;
                launch(-1, 0);
                cells[4] = launch(reader, 2);
                ++unique;

                Pad(kCachePrefixes[writer], 15);
                std::printf("|");
                Pad(kCachePrefixes[reader], 20);
                bool pass = true;
                float table[3];
                CacheTableModel(writer, reader, table);
                for (const CacheResult& r : cells) {
                    auto equals = [&](const float* to) {
                        for (int i = 0; i < 3; ++i)
                            if (!(std::abs(r.v[i] - to[i]) <= 1.0f / 128)) return false;
                        return true;
                    };
                    char cell[64];
                    if (FAILED(r.hr)) {  // el driver puede no aceptarlo: quien lo usa lo compila entonces
                        std::snprintf(cell, sizeof(cell), "rechaza");
                        ++rejected;
                        pass = pass && &r != cells;
                    } else if (equals(kCacheExpected)) {
                        std::snprintf(cell, sizeof(cell), "bien");
                    } else {
                        std::snprintf(cell, sizeof(cell), "%g %g %g", r.v[0], r.v[1], r.v[2]);
                        ++wrong;
                        asTable += equals(table);
                        pass = false;
                    }
                    std::printf(" | %-14s", cell);
                }
                failed += !pass;
                std::printf(" | %s\n", pass ? "PASS" : "FAIL");
            }
        }
        for (const int writer : kCacheWriters)
            for (const char* extension : {".blob", ".lib"}) fs::remove(CacheFile(dir, kind, writer, extension));
    }
    std::printf("  %zu lecturas con otros samplers, %zu de ellas como si la caché guardara su puesto en una tabla del proceso; %zu rechazadas\n", wrong, asTable, rejected);
    std::printf("Caché: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
