// Conformidad de imagen: formatos de salida, mezcla y prueba de profundidad frente a una referencia de
// CPU. Se incluye desde main.cpp (--output). Usa la firma raíz de streaming.h y bc.h.
#pragma once

constexpr UINT kOutputSide   = 512;  // igual en output.hlsl
constexpr UINT kOutputPixels = kOutputSide * kOutputSide;
constexpr double kConvertMargin = 0.6;  // pasos que la especificación de D3D11 admite al pasar a enteros (0.5 es lo ideal)
constexpr double kSampleMargin  = 1;    // códigos al leer la textura de la composición, un margen propio
constexpr double kResolveMargin = 2;    // pasos al resolver MSAA, un margen propio
constexpr double kBlendMargin   = 4;    // pasos al mezclar, un margen propio: del formato o, con flotantes, del mayor operando

struct OutputFormat {
    const char* name;
    DXGI_FORMAT format;
    UINT        bytes, channels;
    int         bits[4];   // de cada canal
    char        kind;      // 'u' UNORM, 's' SNORM, 'l' sRGB, 'f' flotante con signo, 'p' flotante sin signo
};
constexpr OutputFormat kRgba8   = {"RGBA8 UNORM", DXGI_FORMAT_R8G8B8A8_UNORM, 4, 4, {8, 8, 8, 8}, 'u'};
constexpr OutputFormat kRgba8s  = {"RGBA8 SRGB", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 4, 4, {8, 8, 8, 8}, 'l'};
constexpr OutputFormat kRgb10a2 = {"RGB10A2 UNORM", DXGI_FORMAT_R10G10B10A2_UNORM, 4, 4, {10, 10, 10, 2}, 'u'};
constexpr OutputFormat kR16     = {"R16 UNORM", DXGI_FORMAT_R16_UNORM, 2, 1, {16}, 'u'};
constexpr OutputFormat kR8s     = {"R8 SNORM", DXGI_FORMAT_R8_SNORM, 1, 1, {8}, 's'};
constexpr OutputFormat kRgba16f = {"RGBA16 FLOAT", DXGI_FORMAT_R16G16B16A16_FLOAT, 8, 4, {16, 16, 16, 16}, 'f'};
constexpr OutputFormat kRg11b10 = {"R11G11B10 FLOAT", DXGI_FORMAT_R11G11B10_FLOAT, 4, 3, {11, 11, 10}, 'p'};
constexpr OutputFormat kRgba32f = {"RGBA32 FLOAT", DXGI_FORMAT_R32G32B32A32_FLOAT, 16, 4, {32, 32, 32, 32}, 'f'};
constexpr OutputFormat kR32f    = {"R32 FLOAT", DXGI_FORMAT_R32_FLOAT, 4, 1, {32}, 'f'};

// El código de un canal dentro de un texel.
uint32_t ReadCode(const OutputFormat& f, const uint8_t* texel, UINT channel) {
    BitReader r{texel};
    for (UINT c = 0; c < channel; ++c) r.Get(static_cast<unsigned>(f.bits[c]));
    return r.Get(static_cast<unsigned>(f.bits[channel]));
}

// Un flotante pequeño de 5 bits de exponente y `mantissa` de mantisa. Al par o truncando.
uint32_t EncodeFloat(double v, int mantissa, bool sign, bool nearest) {
    if (!sign && v < 0) return 0;
    const uint32_t signBit = sign && std::signbit(v) ? 1u << (mantissa + 5) : 0, infinity = 31u << mantissa;
    const double a = std::abs(v);
    if (a == 0) return signBit;
    if (std::isinf(a)) return signBit | infinity;
    const int e = std::max(std::ilogb(a), -14);
    if (e > 15) return signBit | (nearest ? infinity : infinity - 1);
    const double q = std::ldexp(a, mantissa - e), n = nearest ? std::nearbyint(q) : std::floor(q);
    const uint32_t code = (static_cast<uint32_t>(e + 15) << mantissa) + static_cast<uint32_t>(n) - (1u << mantissa);
    return signBit | std::min(code, nearest ? infinity : infinity - 1);
}

uint32_t EncodeChannel(const OutputFormat& f, UINT channel, double v, bool nearest = true) {
    const int bits = f.bits[channel];
    if (f.kind == 'f' && bits == 32) {
        const float x = static_cast<float>(v);
        uint32_t code;
        std::memcpy(&code, &x, 4);
        return code;
    }
    if (f.kind == 'f') return EncodeFloat(v, 10, true, nearest);
    if (f.kind == 'p') return EncodeFloat(v, bits - 5, false, nearest);
    if (std::isnan(v)) return 0;
    if (f.kind == 's') return static_cast<uint32_t>(static_cast<int>(std::clamp(v, -1.0, 1.0) * 127 + (v < 0 ? -0.5 : 0.5))) & 0xFF;
    v = std::clamp(v, 0.0, 1.0);
    if (f.kind == 'l' && channel < 3) v = v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
    return static_cast<uint32_t>(std::floor(v * ((1u << bits) - 1) + 0.5));
}

// Cuántos pasos separan un código de un formato entero del valor ideal, sin redondear (sRGB, ya codificado).
double StepsOff(const OutputFormat& f, UINT channel, double v, uint32_t got) {
    if (std::isnan(v)) v = 0;
    if (f.kind == 's') return std::abs(std::max(-127, static_cast<int>(static_cast<int8_t>(got))) - std::clamp(v, -1.0, 1.0) * 127);
    v = std::clamp(v, 0.0, 1.0);
    if (f.kind == 'l' && channel < 3) v = v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
    return std::abs(got - v * ((1u << f.bits[channel]) - 1));
}

double DecodeChannel(const OutputFormat& f, UINT channel, uint32_t code) {
    if (f.kind == 'f') return HalfToFloat(code);
    const double v = static_cast<double>(code) / ((1u << f.bits[channel]) - 1);
    return f.kind == 'l' && channel < 3 ? SrgbToLinear(v) : v;
}

// ---- modelo de la RTX 4070 SUPER, ajustado a lo que devuelve

double RoundHalf(double v) {  // al flotante de 16 bits más cercano, los empates al par
    if (v == 0) return 0;
    const double ulp = std::ldexp(1.0, std::max(std::ilogb(v), -14) - 10);
    return std::nearbyint(v / ulp) * ulp;
}

double TruncateHalf(double v) {
    const double ulp = std::ldexp(1.0, std::max(v == 0 ? -14 : std::ilogb(v), -14) - 10);
    return std::trunc(v / ulp) * ulp;
}

// A un entero con 4 bits de más, truncando, y de ahí al más cercano; los empates, hacia abajo.
uint32_t NvidiaUnorm(double v, int bits) {
    const double scale = std::ldexp(1.0, bits + 4);
    return static_cast<uint32_t>(std::ceil(std::floor(v * scale) * ((1 << bits) - 1) / scale - 0.5));
}

// D24 sería z * 2^24 - z, redondeado; hasta 0,5, la z que se resta va truncada a 4 bits.
uint32_t NvidiaDepth(double z, int bits) {
    if (bits != 24) return NvidiaUnorm(z, bits);
    return static_cast<uint32_t>(std::floor(z * 16777216 - (z > 0.5 ? z : std::floor(z * 16) / 16) + 0.5));
}

struct SrgbTables {
    double read[256];      // lo que da cada código al leerlo
    double write[2][255];  // a partir de qué valor se guarda el código siguiente, en el color y en el alfa
};

uint32_t NvidiaEncode(const OutputFormat& f, UINT channel, double v, const SrgbTables& srgb) {
    if (f.kind == 'f' || f.kind == 'p') return EncodeChannel(f, channel, v, false);
    if (std::isnan(v)) return 0;
    if (f.kind == 's') {
        const int code = static_cast<int>(std::ceil(std::floor(std::min(std::abs(v), 1.0) * 2048) * 127 / 2048 - 0.5));
        return static_cast<uint32_t>(v < 0 ? -code : code) & 0xFF;
    }
    v = std::clamp(v, 0.0, 1.0);
    if (f.kind == 'l') {
        const double(&table)[255] = srgb.write[channel == 3];
        return static_cast<uint32_t>(std::upper_bound(table, table + 255, v) - table);
    }
    if (f.bits[channel] == 2) return (NvidiaUnorm(v, 10) + 128) / 320;
    return NvidiaUnorm(v, f.bits[channel]);
}

// s * fs + d * fd con flotantes de 16 bits: cada producto se trunca a 2 bits más que el mayor y guarda si
// ha perdido algo; la suma se redondea al par.
double NvidiaSum(double s, double fs, double d, double fd) {
    auto exponent = [](double a, double b) { return a == 0 || b == 0 ? -1000 : std::ilogb(a) + std::ilogb(b); };
    const int largest = std::max(exponent(s, fs), exponent(d, fd));
    if (largest == -1000) return 0;
    const double quantum = std::ldexp(1.0, largest - 12);
    double sum = 0;
    for (const double p : {s * fs, d * fd}) {
        const double kept = std::trunc(p / quantum) * quantum;
        sum += kept == p ? kept : kept + std::copysign(quantum / 2, p);
    }
    return RoundHalf(sum);
}

// El código que guarda la RTX al mezclar. `src` es el color del shader y `dst`, el código que había.
uint32_t NvidiaBlend(const OutputFormat& f, UINT channel, D3D12_BLEND_OP op, D3D12_BLEND factor, D3D12_BLEND dstFactor, const float src[4], uint32_t dst, const SrgbTables& srgb) {
    const bool multiply = factor == D3D12_BLEND_DEST_COLOR, alpha = factor == D3D12_BLEND_SRC_ALPHA, over = !alpha && dstFactor == D3D12_BLEND_INV_SRC_ALPHA;
    if (f.kind == 'u') {  // enteros: el color se convierte antes de mezclar
        const uint32_t max = (1u << f.bits[channel]) - 1, s = NvidiaEncode(f, channel, src[channel], srgb), a = NvidiaUnorm(std::clamp(static_cast<double>(src[3]), 0.0, 1.0), f.bits[channel]);
        if (op == D3D12_BLEND_OP_MIN) return std::min(s, dst);
        if (op == D3D12_BLEND_OP_REV_SUBTRACT) return dst > s ? dst - s : 0;
        if (multiply) return (2 * s * dst + max) / (2 * max);
        if (alpha) return (2 * (s * a + dst * (max - a)) + max) / (2 * max);
        if (over) return std::min(max, s + (2 * dst * (max - a) + max) / (2 * max));
        return std::min(max, s + dst);
    }
    const bool encoded = f.kind == 'l';  // sRGB: el color se codifica a 8 bits y se vuelve a leer
    const double s = encoded ? srgb.read[NvidiaEncode(f, channel, src[channel], srgb)] : TruncateHalf(src[channel]);
    const double d = encoded ? srgb.read[dst] : HalfToFloat(dst);
    const double a = TruncateHalf(encoded ? NvidiaEncode(f, 3, src[3], srgb) / 255.0 : src[3]);
    double v = 0;
    if (op == D3D12_BLEND_OP_MIN)               v = std::min(s, d);
    else if (op == D3D12_BLEND_OP_REV_SUBTRACT) v = NvidiaSum(-s, 1, d, 1);
    else if (multiply)                          v = NvidiaSum(s, d, 0, 0);
    else if (alpha)                             v = NvidiaSum(s, a, d, RoundHalf(1 - a));
    else if (over)                              v = NvidiaSum(s, 1, d, RoundHalf(1 - a));
    else                                        v = NvidiaSum(s, 1, d, 1);
    return encoded ? NvidiaEncode(f, channel, v, srgb) : EncodeFloat(v, 10, true, true);
}

// Posición de un código en su escala, para poder restar dos. Un NaN no tiene.
int64_t CodeOrder(const OutputFormat& f, UINT channel, uint32_t code, bool& nan) {
    const int bits = f.bits[channel];
    nan = false;
    if (f.kind == 's') return std::max(-127, static_cast<int>(static_cast<int8_t>(code)));
    if (f.kind != 'f' && f.kind != 'p') return code;
    const int mantissa = f.kind == 'p' ? bits - 5 : bits == 32 ? 23 : 10, exponentBits = bits == 32 ? 8 : 5;
    const uint32_t magnitude = code & ((1u << (mantissa + exponentBits)) - 1), infinity = ((1u << exponentBits) - 1) << mantissa;
    nan = magnitude > infinity;
    return f.kind == 'f' && (code >> (bits - 1)) ? -static_cast<int64_t>(magnitude) : static_cast<int64_t>(magnitude);
}

// Los mismos valores que output.hlsl.
void OutputColor(UINT n, UINT flags, float out[4]) {
    const UINT pass = flags & 0xFF, kind = (flags >> 8) & 3;
    uint32_t h[4];
    for (UINT c = 0; c < 4; ++c) h[c] = Hash(n * 4 + c + (pass << 24));
    for (UINT c = 0; c < 4; ++c) {
        if (kind == 0) {
            const float ramp = static_cast<float>(n) * 1.25f / 262144;
            out[c] = c == 0 ? ramp - 0.125f : c == 1 ? 1.125f - ramp : static_cast<float>(h[c - 2] & 0xFFFFFF) / 16777216;
        } else if (kind == 1) {
            std::memcpy(&out[c], &h[c], 4);
        } else {
            out[c] = kind == 2 ? static_cast<float>(h[c] % 65537) / 65536 : 0.0f;
        }
    }
}

float OutputDepth(UINT n, UINT pass) {
    const uint32_t d = Hash(n ^ 0x5bd1e995u);
    const float z = (d >> 31) ? static_cast<float>((d & 0x7FFFFF) | 0x800000) / static_cast<float>(1u << (24 + ((d >> 23) & 7))) : static_cast<float>(d & 0xFFFF) / 65536;
    if (pass == 0) return z;
    return std::clamp(z + (static_cast<float>((d >> 16) % 9) - 4) / static_cast<float>(1u << (10 + (d >> 20) % 16)), 0.0f, 1.0f);
}

struct OutputPass {
    ID3D12PipelineState* pso;
    UINT                 flags;
    ID3D12DescriptorHeap* texture = nullptr;  // la que lee el shader, si lee alguna
    bool                  mesh = false;       // con mesh shader en vez de vértices
};
struct OutputImages {
    std::vector<std::vector<uint8_t>> color;  // tras cada pasada, con las filas seguidas
    std::vector<uint8_t>              depth;  // al final
};

OutputImages RunOutputPasses(Gpu& g, ID3D12RootSignature* root, const OutputFormat& f, DXGI_FORMAT depthFormat, const std::vector<OutputPass>& passes) {
    ID3D12Device* dev = g.device.Get();
    auto createTarget = [&](DXGI_FORMAT format, bool depth) {
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type             = D3D12_HEAP_TYPE_DEFAULT;
        hp.CreationNodeMask = 1;
        hp.VisibleNodeMask  = 1;
        D3D12_RESOURCE_DESC td{};
        td.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width            = kOutputSide;
        td.Height           = kOutputSide;
        td.DepthOrArraySize = 1;
        td.MipLevels        = 1;
        td.Format           = format;
        td.SampleDesc.Count = 1;
        td.Flags            = depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        ComPtr<ID3D12Resource> r;
        Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET,
                                           nullptr, IID_PPV_ARGS(&r)),
              "CreateCommittedResource (salida)");
        return r;
    };
    auto createHeap = [&](D3D12_DESCRIPTOR_HEAP_TYPE type) {
        D3D12_DESCRIPTOR_HEAP_DESC dh{};
        dh.Type           = type;
        dh.NumDescriptors = 1;
        ComPtr<ID3D12DescriptorHeap> heap;
        Check(dev->CreateDescriptorHeap(&dh, IID_PPV_ARGS(&heap)), "CreateDescriptorHeap");
        return heap;
    };
    auto color = createTarget(f.format, false);
    auto rtvs  = createHeap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    const auto rtv = rtvs->GetCPUDescriptorHandleForHeapStart();
    dev->CreateRenderTargetView(color.Get(), nullptr, rtv);
    ComPtr<ID3D12Resource> depth;
    ComPtr<ID3D12DescriptorHeap> dsvs;
    D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
    if (depthFormat != DXGI_FORMAT_UNKNOWN) {
        depth = createTarget(depthFormat, true);
        dsvs  = createHeap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        dsv   = dsvs->GetCPUDescriptorHandleForHeapStart();
        dev->CreateDepthStencilView(depth.Get(), nullptr, dsv);
    }

    struct Copy {
        ComPtr<ID3D12Resource>             buffer;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT place{};
        UINT64                             rowBytes = 0;
    };
    std::vector<Copy> copies;
    ID3D12GraphicsCommandList* list = g.list.Get();
    auto copyOut = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES state) {
        Copy c;
        const D3D12_RESOURCE_DESC desc = r->GetDesc();
        UINT64 bytes = 0;
        dev->GetCopyableFootprints(&desc, 0, 1, 0, &c.place, nullptr, &c.rowBytes, &bytes);
        c.buffer = CreateBuffer(dev, bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_RESOURCE_BARRIER b{};
        b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource   = r;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = state;
        b.Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1, &b);
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        dst.pResource       = c.buffer.Get();
        dst.Type            = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = c.place;
        src.pResource       = r;
        src.Type            = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        list->ResourceBarrier(1, &b);
        copies.push_back(c);
    };
    Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    Check(list->Reset(g.allocator.Get(), nullptr), "ID3D12GraphicsCommandList::Reset");
    list->SetGraphicsRootSignature(root);
    const D3D12_VIEWPORT viewport{0, 0, kOutputSide, kOutputSide, 0, 1};
    const D3D12_RECT scissor{0, 0, kOutputSide, kOutputSide};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->OMSetRenderTargets(1, &rtv, FALSE, depth ? &dsv : nullptr);
    for (const auto& pass : passes) {
        list->SetPipelineState(pass.pso);
        list->SetGraphicsRoot32BitConstant(1, pass.flags, 0);
        if (pass.texture) {
            list->SetDescriptorHeaps(1, &pass.texture);
            list->SetGraphicsRootDescriptorTable(2, pass.texture->GetGPUDescriptorHandleForHeapStart());
        }
        if (pass.mesh) {
            ComPtr<ID3D12GraphicsCommandList6> list6;
            Check(g.list.As(&list6), "ID3D12GraphicsCommandList6");
            list6->DispatchMesh(1, 1, 1);
        } else {
            list->DrawInstanced(3, 1, 0, 0);
        }
        copyOut(color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    if (depth) copyOut(depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE);
    Check(list->Close(), "ID3D12GraphicsCommandList::Close");
    ID3D12CommandList* lists[] = {list};
    g.queue->ExecuteCommandLists(1, lists);
    WaitForGpu(g);

    OutputImages out;
    for (size_t i = 0; i < copies.size(); ++i) {
        const Copy& c = copies[i];
        const uint8_t* p = nullptr;
        Check(c.buffer->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&p))), "Map (salida)");
        std::vector<uint8_t> image;
        for (UINT y = 0; y < kOutputSide; ++y) image.insert(image.end(), p + static_cast<size_t>(y) * c.place.Footprint.RowPitch, p + static_cast<size_t>(y) * c.place.Footprint.RowPitch + c.rowBytes);
        const D3D12_RANGE none{0, 0};
        c.buffer->Unmap(0, &none);
        if (i < passes.size()) out.color.push_back(std::move(image));
        else                   out.depth = std::move(image);
    }
    return out;
}

// Dibuja con varias muestras, las resuelve y devuelve la imagen.
std::vector<uint8_t> RunResolve(Gpu& g, ID3D12RootSignature* root, ID3D12PipelineState* pso, const OutputFormat& f, UINT samples, UINT flags) {
    ID3D12Device* dev = g.device.Get();
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type             = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1;
    hp.VisibleNodeMask  = 1;
    D3D12_RESOURCE_DESC td{};
    td.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width            = kOutputSide;
    td.Height           = kOutputSide;
    td.DepthOrArraySize = 1;
    td.MipLevels        = 1;
    td.Format           = f.format;
    td.SampleDesc.Count = samples;
    td.Flags            = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> many, one;
    Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&many)), "CreateCommittedResource (MSAA)");
    td.SampleDesc.Count = 1;
    td.Flags            = D3D12_RESOURCE_FLAG_NONE;
    Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_RESOLVE_DEST, nullptr, IID_PPV_ARGS(&one)), "CreateCommittedResource (resuelta)");
    D3D12_DESCRIPTOR_HEAP_DESC dh{};
    dh.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    dh.NumDescriptors = 1;
    ComPtr<ID3D12DescriptorHeap> heap;
    Check(dev->CreateDescriptorHeap(&dh, IID_PPV_ARGS(&heap)), "CreateDescriptorHeap");
    const auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
    dev->CreateRenderTargetView(many.Get(), nullptr, rtv);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT place{};
    UINT64 rowBytes = 0, bytes = 0;
    dev->GetCopyableFootprints(&td, 0, 1, 0, &place, nullptr, &rowBytes, &bytes);
    auto readback = CreateBuffer(dev, bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);

    ID3D12GraphicsCommandList* list = g.list.Get();
    Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    Check(list->Reset(g.allocator.Get(), pso), "ID3D12GraphicsCommandList::Reset");
    list->SetGraphicsRootSignature(root);
    list->SetGraphicsRoot32BitConstant(1, flags, 0);
    const D3D12_VIEWPORT viewport{0, 0, kOutputSide, kOutputSide, 0, 1};
    const D3D12_RECT scissor{0, 0, kOutputSide, kOutputSide};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    list->DrawInstanced(3, 1, 0, 0);
    auto transition = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource   = r;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = before;
        b.Transition.StateAfter  = after;
        list->ResourceBarrier(1, &b);
    };
    transition(many.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
    list->ResolveSubresource(one.Get(), 0, many.Get(), 0, f.format);
    transition(one.Get(), D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.pResource       = readback.Get();
    dst.Type            = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint = place;
    src.pResource       = one.Get();
    src.Type            = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    Check(list->Close(), "ID3D12GraphicsCommandList::Close");
    ID3D12CommandList* lists[] = {list};
    g.queue->ExecuteCommandLists(1, lists);
    WaitForGpu(g);
    const uint8_t* p = nullptr;
    Check(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&p))), "Map (resuelta)");
    std::vector<uint8_t> image;
    for (UINT y = 0; y < kOutputSide; ++y) image.insert(image.end(), p + static_cast<size_t>(y) * place.Footprint.RowPitch, p + static_cast<size_t>(y) * place.Footprint.RowPitch + rowBytes);
    const D3D12_RANGE none{0, 0};
    readback->Unmap(0, &none);
    return image;
}

void Pad(const char* text, int width) {
    int letters = 0;
    for (const char* p = text; *p; ++p) letters += (*p & 0xC0) != 0x80;  // UTF-8
    std::printf("  %s%*s", text, std::max(0, width - letters), "");
}

// Devuelve cuántas filas fallan.
size_t RunOutput(Gpu& g, const fs::path& shaderDir) {
    D3D12_STATIC_SAMPLER_DESC sd{};
    sd.Filter   = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sd.MaxLOD   = D3D12_FLOAT32_MAX;
    auto root = CreateStreamRootSignature(g.device.Get(), &sd);
    const std::vector<uint8_t> vs = ReadBinary(shaderDir / "output_vs.cso"), ps = ReadBinary(shaderDir / "output_ps.cso"),
                               psDepth = ReadBinary(shaderDir / "output_ps_depth.cso"), psResolve = ReadBinary(shaderDir / "output_ps_resolve.cso"),
                               psCompose = ReadBinary(shaderDir / "output_ps_compose.cso");
    auto createPso = [&](DXGI_FORMAT target, const D3D12_RENDER_TARGET_BLEND_DESC* blend, DXGI_FORMAT depth, D3D12_COMPARISON_FUNC func, bool write, UINT samples = 1, bool compose = false) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
        const std::vector<uint8_t>& pixel = compose ? psCompose : samples > 1 ? psResolve : depth == DXGI_FORMAT_UNKNOWN ? ps : psDepth;
        pd.pRootSignature                  = root.Get();
        pd.VS                              = {vs.data(), vs.size()};
        pd.PS                              = {pixel.data(), pixel.size()};
        pd.SampleMask                      = UINT_MAX;
        pd.RasterizerState.FillMode        = D3D12_FILL_MODE_SOLID;
        pd.RasterizerState.CullMode        = D3D12_CULL_MODE_NONE;
        pd.RasterizerState.DepthClipEnable = TRUE;
        if (blend) pd.BlendState.RenderTarget[0] = *blend;
        pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pd.DepthStencilState.DepthEnable    = depth != DXGI_FORMAT_UNKNOWN;
        pd.DepthStencilState.DepthFunc      = func;
        pd.DepthStencilState.DepthWriteMask = write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        pd.DSVFormat                        = depth;
        pd.PrimitiveTopologyType            = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pd.NumRenderTargets                 = 1;
        pd.RTVFormats[0]                    = target;
        pd.SampleDesc.Count                 = samples;
        ComPtr<ID3D12PipelineState> pso;
        Check(g.device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&pso)), "CreateGraphicsPipelineState (salida)");
        return pso;
    };
    auto percent = [](size_t n, size_t total) { return 100.0 * static_cast<double>(n) / static_cast<double>(std::max<size_t>(1, total)); };

    // Las dos tablas de sRGB de este adaptador: al leer, de una textura; al escribir, de un barrido.
    SrgbTables srgb;
    {
        std::vector<uint8_t> codes(static_cast<size_t>(kBcSide) * kBcSide * 4);
        for (size_t i = 0; i < codes.size(); ++i) codes[i] = static_cast<uint8_t>(i / 4);
        const std::vector<uint8_t> read = ReadBinary(shaderDir / "bc_read.cso");
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = root.Get();
        pd.CS             = {read.data(), read.size()};
        ComPtr<ID3D12PipelineState> pso;
        Check(g.device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&pso)), "CreateComputePipelineState (sRGB)");
        const auto values = ReadOnGpu(g, root.Get(), pso.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kBcSide, {codes}, kBcSide / 8);
        for (UINT c = 0; c < 256; ++c) srgb.read[c] = values[static_cast<size_t>(c) * 4];
        const auto sweepPso = createPso(kRgba8s.format, nullptr, DXGI_FORMAT_UNKNOWN, D3D12_COMPARISON_FUNC_ALWAYS, false);
        const auto sweep = RunOutputPasses(g, root.Get(), kRgba8s, DXGI_FORMAT_UNKNOWN, {{sweepPso.Get(), 0x400}}).color[0];
        for (auto& table : srgb.write)
            for (double& w : table) w = 2;
        for (UINT n = 28673; n-- > 0;) {
            const uint32_t bits = 0x38800000u + n * 4096;
            float v;
            std::memcpy(&v, &bits, 4);
            for (UINT k = 0; k < 2; ++k)
                for (UINT c = 0; c < sweep[static_cast<size_t>(n) * 4 + 3 * k]; ++c) srgb.write[k][c] = v;
        }
    }

    size_t failed = 0;

    std::printf("\n=== Formatos de salida: %u píxeles por fila ===\n", kOutputPixels);
    Pad("formato", 16);
    std::printf(" | valores     | iguales, al más cercano | iguales, truncando | pasos del ideal, máx. | NaN bien | iguales al modelo RTX | veredicto\n");
    for (const auto& f : {kRgba8, kRgba8s, kRgb10a2, kR16, kR8s, kRgba16f, kRg11b10, kR32f}) {
        const bool floating = f.kind == 'f' || f.kind == 'p';
        const auto pso = createPso(f.format, nullptr, DXGI_FORMAT_UNKNOWN, D3D12_COMPARISON_FUNC_ALWAYS, false);
        for (const UINT kind : {0u, 1u}) {
            const auto image = RunOutputPasses(g, root.Get(), f, DXGI_FORMAT_UNKNOWN, {{pso.Get(), kind << 8}}).color[0];
            // Al perder precisión, los flotantes truncan (lo pide la especificación).
            size_t total = 0, nearest = 0, truncated = 0, nans = 0, goodNans = 0, rtx = 0;
            double worst = 0;
            for (UINT n = 0; n < kOutputPixels; ++n) {
                float v[4];
                OutputColor(n, kind << 8, v);
                for (UINT c = 0; c < f.channels; ++c) {
                    const uint32_t got = ReadCode(f, &image[static_cast<size_t>(n) * f.bytes], c);
                    if (std::isnan(v[c])) {  // NaN sigue siendo NaN en los flotantes y es 0 en los demás
                        bool nan = false;
                        const int64_t order = CodeOrder(f, c, got, nan);
                        ++nans;
                        goodNans += floating ? nan : order == 0;
                        continue;
                    }
                    ++total;
                    nearest += got == EncodeChannel(f, c, v[c]);
                    truncated += got == EncodeChannel(f, c, v[c], false);
                    rtx += got == NvidiaEncode(f, c, v[c], srgb);
                    if (!floating) worst = std::max(worst, StepsOff(f, c, v[c], got));
                }
            }
            const bool pass = (floating ? truncated == total : worst <= kConvertMargin) && goodNans == nans;
            failed += !pass;
            Pad(f.name, 16);
            std::printf(" | %s | %22.4f%% |", kind ? "bits azar  " : "rampa, azar", percent(nearest, total));
            if (floating) std::printf(" %17.4f%% |                     - |", percent(truncated, total));
            else          std::printf("                  - | %21.4f |", worst);
            if (nans) std::printf(" %7.2f%% |", percent(goodNans, nans));
            else      std::printf("        - |");
            std::printf(" %19.4f%% | %s\n", percent(rtx, total), pass ? "PASS" : "FAIL");
        }
    }

    struct BlendCase {
        const char*    name;
        D3D12_BLEND    src, dst;
        D3D12_BLEND_OP op;
    };
    const BlendCase blends[] = {{"suma", D3D12_BLEND_ONE, D3D12_BLEND_ONE, D3D12_BLEND_OP_ADD},
                                {"alfa", D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_OP_ADD},
                                {"premult.", D3D12_BLEND_ONE, D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_OP_ADD},
                                {"producto", D3D12_BLEND_DEST_COLOR, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD},
                                {"resta", D3D12_BLEND_ONE, D3D12_BLEND_ONE, D3D12_BLEND_OP_REV_SUBTRACT},
                                {"mínimo", D3D12_BLEND_ONE, D3D12_BLEND_ONE, D3D12_BLEND_OP_MIN}};
    std::printf("\n=== Mezcla: %u píxeles por fila (pasos del formato; en sRGB, de 1/255 lineal; en flotante, del mayor operando) ===\n", kOutputPixels);
    Pad("formato", 16);
    std::printf(" | mezcla   | iguales al ideal redondeado | pasos del ideal, máx. | iguales al modelo RTX | veredicto\n");
    for (const auto& f : {kRgba8, kRgba8s, kRgb10a2, kRgba16f}) {
        const auto first = createPso(f.format, nullptr, DXGI_FORMAT_UNKNOWN, D3D12_COMPARISON_FUNC_ALWAYS, false);
        for (const auto& b : blends) {
            D3D12_RENDER_TARGET_BLEND_DESC bd{};
            bd.BlendEnable    = TRUE;
            bd.SrcBlend       = b.src;
            bd.DestBlend      = b.dst;
            bd.BlendOp        = b.op;
            bd.SrcBlendAlpha  = D3D12_BLEND_ONE;
            bd.DestBlendAlpha = D3D12_BLEND_ZERO;
            bd.BlendOpAlpha   = D3D12_BLEND_OP_ADD;
            const auto second = createPso(f.format, &bd, DXGI_FORMAT_UNKNOWN, D3D12_COMPARISON_FUNC_ALWAYS, false);
            const auto images = RunOutputPasses(g, root.Get(), f, DXGI_FORMAT_UNKNOWN, {{first.Get(), 2u << 8}, {second.Get(), (2u << 8) | 1}});
            size_t total = 0, equal = 0, rtx = 0;
            double worst = 0;
            for (UINT n = 0; n < kOutputPixels; ++n) {
                float src[4];
                OutputColor(n, (2u << 8) | 1, src);
                for (UINT c = 0; c < 3; ++c) {
                    const uint32_t before = ReadCode(f, &images.color[0][static_cast<size_t>(n) * f.bytes], c);
                    const double s = src[c], d = DecodeChannel(f, c, before), a = src[3];
                    const double v = b.op == D3D12_BLEND_OP_MIN            ? std::min(s, d)
                                     : b.op == D3D12_BLEND_OP_REV_SUBTRACT ? d - s
                                     : b.src == D3D12_BLEND_SRC_ALPHA      ? s * a + d * (1 - a)
                                     : b.src == D3D12_BLEND_DEST_COLOR     ? s * d
                                     : b.dst == D3D12_BLEND_INV_SRC_ALPHA  ? s + d * (1 - a)
                                                                           : s + d;
                    const uint32_t got = ReadCode(f, &images.color[1][static_cast<size_t>(n) * f.bytes], c);
                    ++total;
                    equal += got == EncodeChannel(f, c, v, f.kind != 'f');  // los flotantes, truncando
                    rtx += got == NvidiaBlend(f, c, b.op, b.src, b.dst, src, before, srgb);
                    const double largest = std::max({s, d, std::abs(v)});
                    const double off = f.kind == 'u'   ? StepsOff(f, c, v, got)
                                       : f.kind == 'l' ? std::abs(DecodeChannel(f, c, got) - std::clamp(v, 0.0, 1.0)) * 255
                                       : largest > 0   ? std::abs(DecodeChannel(f, c, got) - v) / std::ldexp(1.0, std::ilogb(largest) - 10)
                                                       : 0;
                    if (!(off <= worst)) worst = off;
                }
            }
            const bool pass = worst <= kBlendMargin;
            failed += !pass;
            Pad(f.name, 16);
            std::printf(" |");
            Pad(b.name, 8);
            std::printf("| %26.4f%% | %21.4f | %20.4f%% | %s\n", percent(equal, total), worst, percent(rtx, total), pass ? "PASS" : "FAIL");
        }
    }

    // Un plano sobre otro, con las dos texturas en RGBA8 SRGB: lo que hace un compositor según cómo las lea y
    // cómo guarde. Los tres primeros píxeles son un 188 bajo negro con alfa 0, 128 y 255.
    struct ComposeCase {
        const char*         name;
        DXGI_FORMAT         view;
        const OutputFormat* target;
        bool                encode;     // el shader vuelve a codificar
        int                 points[3];  // lo que deben dar los tres primeros píxeles, con 1 de margen
    };
    const ComposeCase composes[] = {{"leer UNORM, guardar UNORM", DXGI_FORMAT_R8G8B8A8_UNORM, &kRgba8, false, {188, 94, 0}},
                                    {"leer SRGB, guardar UNORM", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, &kRgba8, false, {128, 64, 0}},
                                    {"leer SRGB, guardar SRGB", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, &kRgba8s, false, {188, 137, 0}},
                                    {"leer SRGB, codificar en el shader", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, &kRgba8, true, {188, 94, 0}}};
    std::vector<uint8_t> base(static_cast<size_t>(kOutputPixels) * 4), cover = base;
    for (UINT n = 0; n < kOutputPixels; ++n) {
        const UINT alpha = n < 3 ? n * 128 - n / 2 : Hash(n ^ 0x6a09e667u) & 255;
        for (UINT c = 0; c < 4; ++c) {
            const uint32_t h = Hash(n * 4 + c);
            base[static_cast<size_t>(n) * 4 + c]  = static_cast<uint8_t>(c == 3 ? 255 : n < 3 ? 188 : h & 255);
            cover[static_cast<size_t>(n) * 4 + c] = static_cast<uint8_t>(c == 3 ? alpha : n < 3 ? 0 : (h >> 8 & 255) * alpha / 255);
        }
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS3 options{};
    const bool casts = SUCCEEDED(g.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS3, &options, sizeof(options))) && options.CastingFullyTypedFormatSupported;
    std::printf("\n=== Composición: %u píxeles por fila; pasos máximos en cada etapa, y un 188 bajo negro con alfa 0, 128 y 255 ===\n", kOutputPixels);
    Pad("plano", 34);
    std::printf(" | muestreo | guardado |  mezcla | 188 leído | alfa 0 | 128 | 255 | iguales al modelo RTX | veredicto\n");
    for (const auto& k : composes) {
        Pad(k.name, 34);
        if (k.view != kRgba8s.format && !casts) {
            std::printf(" | OMITIDA: el adaptador no permite leer con otro formato\n");
            continue;
        }
        const OutputFormat& f = *k.target;
        const GpuTexture textures[] = {UploadTexture(g, kRgba8s.format, kOutputSide, {base}, k.view), UploadTexture(g, kRgba8s.format, kOutputSide, {cover}, k.view)};
        D3D12_RENDER_TARGET_BLEND_DESC bd{};
        bd.BlendEnable    = TRUE;
        bd.SrcBlend       = D3D12_BLEND_ONE;
        bd.DestBlend      = D3D12_BLEND_INV_SRC_ALPHA;
        bd.BlendOp        = D3D12_BLEND_OP_ADD;
        bd.SrcBlendAlpha  = D3D12_BLEND_ONE;
        bd.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        bd.BlendOpAlpha   = D3D12_BLEND_OP_ADD;
        auto composePso = [&](const OutputFormat& t, bool blend) {
            return createPso(t.format, blend ? &bd : nullptr, DXGI_FORMAT_UNKNOWN, D3D12_COMPARISON_FUNC_ALWAYS, false, 1, true);
        };
        const auto sampled = composePso(kRgba32f, false), opaque = composePso(f, false), over = composePso(f, true);
        ID3D12DescriptorHeap *below = textures[0].descriptors.Get(), *above = textures[1].descriptors.Get();
        const UINT encode = k.encode ? 1 : 0;
        // Lo leído de cada textura, lo que sale del shader y lo que queda guardado.
        const auto values = RunOutputPasses(g, root.Get(), kRgba32f, DXGI_FORMAT_UNKNOWN, {{sampled.Get(), 0, below}, {sampled.Get(), 0, above}, {sampled.Get(), encode, below}, {sampled.Get(), encode, above}}).color;
        const auto images = RunOutputPasses(g, root.Get(), f, DXGI_FORMAT_UNKNOWN, {{opaque.Get(), encode, below}, {over.Get(), encode, above}}).color;
        size_t total = 0, rtx = 0;
        double worst[3] = {};
        for (UINT n = 0; n < kOutputPixels; ++n) {
            const size_t at = static_cast<size_t>(n) * 4;
            float v[4][4];
            for (int i = 0; i < 4; ++i) std::memcpy(v[i], &values[static_cast<size_t>(i)][at * 4], 16);
            for (UINT c = 0; c < 3; ++c) {
                for (int i = 0; i < 2; ++i) worst[0] = std::max(worst[0], StepsOff(k.view == kRgba8s.format ? kRgba8s : kRgba8, c, v[i][c], (i == 0 ? base : cover)[at + c]));
                const uint32_t before = images[0][at + c], got = images[1][at + c];
                const double d = DecodeChannel(f, c, before), sum = v[3][c] + d * (1 - v[3][3]);
                worst[1] = std::max(worst[1], StepsOff(f, c, v[2][c], before));
                worst[2] = std::max(worst[2], std::abs(DecodeChannel(f, c, got) - sum) * 255);
                ++total;
                rtx += got == NvidiaBlend(f, c, D3D12_BLEND_OP_ADD, D3D12_BLEND_ONE, D3D12_BLEND_INV_SRC_ALPHA, v[3], before, srgb);
            }
        }
        float first;
        std::memcpy(&first, values[0].data(), 4);
        bool pass = worst[0] <= kSampleMargin && worst[1] <= kConvertMargin && worst[2] <= kBlendMargin;
        for (int i = 0; i < 3; ++i) pass = pass && std::abs(images[1][static_cast<size_t>(i) * 4] - k.points[i]) <= 1;
        failed += !pass;
        std::printf(" | %8.4f | %8.4f | %7.4f | %9.5f | %6u | %3u | %3u | %20.4f%% | %s\n", worst[0], worst[1], worst[2], first, images[1][0], images[1][4], images[1][8], percent(rtx, total), pass ? "PASS" : "FAIL");
    }

    struct DepthCase {
        const char* name;
        DXGI_FORMAT format;
        UINT        bytes;
        int         bits;  // 0: flotante
    };
    const DepthCase depths[] = {{"D16 UNORM", DXGI_FORMAT_D16_UNORM, 2, 16}, {"D24 UNORM S8", DXGI_FORMAT_D24_UNORM_S8_UINT, 4, 24}, {"D32 FLOAT", DXGI_FORMAT_D32_FLOAT, 4, 0}};
    const std::pair<D3D12_COMPARISON_FUNC, const char*> funcs[] = {{D3D12_COMPARISON_FUNC_LESS, "menor"}, {D3D12_COMPARISON_FUNC_LESS_EQUAL, "menor o igual"},
                                                                   {D3D12_COMPARISON_FUNC_EQUAL, "igual"}, {D3D12_COMPARISON_FUNC_GREATER, "mayor"}};
    std::printf("\n=== Profundidad: %u píxeles por fila; la segunda pasada repite la profundidad o se aparta muy poco ===\n", kOutputPixels);
    Pad("formato", 16);
    std::printf(" | iguales al ideal redondeado | pasos del ideal, máx. | pruebas mal (<, <=, =, >) | iguales al modelo RTX | veredicto\n");
    for (const auto& d : depths) {
        const auto always = createPso(kR32f.format, nullptr, d.format, D3D12_COMPARISON_FUNC_ALWAYS, true);
        // Los códigos que guarda la GPU para la profundidad de cada pasada.
        std::vector<uint32_t> stored[2];
        size_t equal = 0, rtx = 0;
        double worst = 0;
        for (UINT pass = 0; pass < 2; ++pass) {
            const auto depth = RunOutputPasses(g, root.Get(), kR32f, d.format, {{always.Get(), (3u << 8) | pass}}).depth;
            for (UINT n = 0; n < kOutputPixels; ++n) {
                uint32_t code = 0;
                std::memcpy(&code, &depth[static_cast<size_t>(n) * d.bytes], d.bytes);
                if (d.bits == 24) code &= 0xFFFFFF;
                stored[pass].push_back(code);
                const float z = OutputDepth(n, pass);
                if (d.bits == 0) {
                    float f;
                    std::memcpy(&f, &code, 4);
                    equal += f == z;
                    rtx += f == z;
                    worst = std::max(worst, f == z ? 0.0 : 1e9);
                } else {
                    const double scaled = static_cast<double>(z) * ((1 << d.bits) - 1);
                    equal += code == std::floor(scaled + 0.5);
                    rtx += code == NvidiaDepth(z, d.bits);
                    worst = std::max(worst, std::abs(code - scaled));
                }
            }
        }
        size_t wrong[4] = {}, k = 0;
        for (const auto& func : funcs) {
            const auto test = createPso(kR32f.format, nullptr, d.format, func.first, false);
            const auto image = RunOutputPasses(g, root.Get(), kR32f, d.format, {{always.Get(), 3u << 8}, {test.Get(), (2u << 8) | 1}}).color[1];
            for (UINT n = 0; n < kOutputPixels; ++n) {
                float src[4], color;
                OutputColor(n, (2u << 8) | 1, src);
                if (src[0] == 0) continue;  // no se distingue del fondo
                std::memcpy(&color, &image[static_cast<size_t>(n) * 4], 4);
                const uint32_t a = stored[1][n], b = stored[0][n];  // positivos: los bits de un float se ordenan igual
                const bool expected = func.first == D3D12_COMPARISON_FUNC_LESS         ? a < b
                                      : func.first == D3D12_COMPARISON_FUNC_LESS_EQUAL ? a <= b
                                      : func.first == D3D12_COMPARISON_FUNC_EQUAL      ? a == b
                                                                                       : a > b;
                wrong[k] += (color == src[0]) != expected;
            }
            ++k;
        }
        const bool pass = worst <= (d.bits ? kConvertMargin : 0) && wrong[0] + wrong[1] + wrong[2] + wrong[3] == 0;
        failed += !pass;
        Pad(d.name, 16);
        std::printf(" | %26.4f%% | %21.4f | %5zu %5zu %5zu %5zu    | %20.4f%% | %s\n", percent(equal, 2 * kOutputPixels), worst, wrong[0], wrong[1], wrong[2], wrong[3],
                    percent(rtx, 2 * kOutputPixels), pass ? "PASS" : "FAIL");
    }
    std::printf("\n=== Resolver MSAA: %u píxeles por fila (pasos del formato; en flotante, de 1/1024) ===\n", kOutputPixels);
    Pad("formato", 16);
    std::printf(" | muestras | a medio paso o menos | pasos de la media, máx. | iguales a la media sin pasar a lineal | veredicto\n");
    const std::pair<OutputFormat, UINT> resolves[] = {{kRgba8, 0}, {kRgba8s, 1}, {kRgba16f, 2}};
    for (const auto& r : resolves) {
        const OutputFormat& f = r.first;
        for (const UINT samples : {4u, 8u}) {
            const auto pso   = createPso(f.format, nullptr, DXGI_FORMAT_UNKNOWN, D3D12_COMPARISON_FUNC_ALWAYS, false, samples);
            const auto image = RunResolve(g, root.Get(), pso.Get(), f, samples, r.second << 8);
            size_t total = 0, half = 0, encoded = 0;
            double worst = 0;
            for (UINT n = 0; n < kOutputPixels; ++n)
                for (UINT c = 0; c < 4; ++c) {
                    double mean = 0, codes = 0;
                    for (UINT i = 0; i < samples; ++i) {
                        const uint32_t h = Hash(n * 64 + i * 4 + c);
                        codes += (h & 255) / 255.0 / samples;
                        mean += (r.second == 2 ? (h & 1023) / 1024.0 : r.second == 1 && c < 3 ? SrgbToLinear((h & 255) / 255.0) : (h & 255) / 255.0) / samples;
                    }
                    const uint32_t got = ReadCode(f, &image[static_cast<size_t>(n) * f.bytes], c);
                    ++total;
                    encoded += r.second < 2 && got == static_cast<uint32_t>(std::floor(codes * 255 + 0.5));
                    const double off = r.second == 2 ? std::abs(HalfToFloat(got) - mean) * 1024 : StepsOff(f, c, mean, got);
                    half += off <= 0.5 + 1e-9;
                    if (!(off <= worst)) worst = off;
                }
            const bool pass = worst <= kResolveMargin;
            failed += !pass;
            Pad(f.name, 16);
            std::printf(" | %8u | %19.4f%% | %23.4f |", samples, percent(half, total), worst);
            if (r.second < 2) std::printf(" %35.4f%% |", percent(encoded, total));
            else              std::printf("                                    - |");
            std::printf(" %s\n", pass ? "PASS" : "FAIL");
        }
    }
    std::printf("Salida: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
