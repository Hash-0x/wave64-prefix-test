#pragma once

// Offscreen D3D12 replay. The camera and textures are a synthetic fixture.
namespace stk_motion {
constexpr UINT width = 320, height = 180, channels = 4;
constexpr size_t pixels = width * height;
constexpr DXGI_FORMAT rgba = DXGI_FORMAT_R32G32B32A32_FLOAT;

D3D12_HEAP_PROPERTIES HeapProps(D3D12_HEAP_TYPE type) {
    D3D12_HEAP_PROPERTIES props{};
    props.Type = type;
    props.CreationNodeMask = props.VisibleNodeMask = 1;
    return props;
}
ComPtr<ID3D12Resource> Resource(Gpu& g, D3D12_HEAP_TYPE heap, const D3D12_RESOURCE_DESC& desc,
                                D3D12_RESOURCE_STATES state) {
    const auto props = HeapProps(heap);
    ComPtr<ID3D12Resource> out;
    Check(g.device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
          IID_PPV_ARGS(&out)), "Create STK resource");
    return out;
}
D3D12_RESOURCE_DESC Texture(DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Flags = flags;
    return desc;
}
void Transition(Gpu& g, ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    g.list->ResourceBarrier(1, &b);
}
struct Footprint {
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 size = 0, rowBytes = 0;
    Footprint(Gpu& g, const D3D12_RESOURCE_DESC& desc) {
        UINT rows = 0;
        g.device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, &rows, &rowBytes, &size);
        if (rows != height) throw std::runtime_error("invalid STK texture footprint");
    }
};
D3D12_TEXTURE_COPY_LOCATION Packed(ID3D12Resource* buffer, const Footprint& fp) {
    D3D12_TEXTURE_COPY_LOCATION loc{};
    loc.pResource = buffer;
    loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    loc.PlacedFootprint = fp.layout;
    return loc;
}
D3D12_TEXTURE_COPY_LOCATION Subresource(ID3D12Resource* texture) {
    D3D12_TEXTURE_COPY_LOCATION loc{};
    loc.pResource = texture;
    loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    return loc;
}
ComPtr<ID3D12Resource> Upload(Gpu& g, ID3D12Resource* tex, const std::vector<float>& data) {
    const Footprint fp(g, tex->GetDesc());
    const size_t row = static_cast<size_t>(fp.rowBytes);
    if (row * height != data.size() * sizeof(float)) throw std::runtime_error("invalid STK upload size");
    D3D12_RESOURCE_DESC buf{};
    buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buf.Width = fp.size;
    buf.Height = buf.DepthOrArraySize = buf.MipLevels = 1;
    buf.SampleDesc.Count = 1;
    buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    auto upload = Resource(g, D3D12_HEAP_TYPE_UPLOAD, buf, D3D12_RESOURCE_STATE_GENERIC_READ);
    void* memory = nullptr;
    const D3D12_RANGE no{0, 0};
    Check(upload->Map(0, &no, &memory), "Map STK upload");
    for (size_t y = 0; y < height; ++y)
        std::memcpy(static_cast<uint8_t*>(memory) + fp.layout.Offset + y * fp.layout.Footprint.RowPitch,
            reinterpret_cast<const uint8_t*>(data.data()) + y * row, row);
    upload->Unmap(0, nullptr);
    const auto dst = Subresource(tex), src = Packed(upload.Get(), fp);
    g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    Transition(g, tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    return upload;
}
ComPtr<ID3D12RootSignature> Signature(Gpu& g) {
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[0].DescriptorTable = {1, &range};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants = {0, 0, 56};
    params[0].ShaderVisibility = params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC samplers[2]{};
    for (UINT i = 0; i < 2; ++i) {
        auto& s = samplers[i];
        s.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.MaxAnisotropy = 1;
        s.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        s.MaxLOD = D3D12_FLOAT32_MAX;
        s.ShaderRegister = i;
        s.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    const D3D12_ROOT_SIGNATURE_DESC desc{2, params, 2, samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob;
    Check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr), "Serialize STK signature");
    ComPtr<ID3D12RootSignature> out;
    Check(g.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&out)),
          "Create STK signature");
    return out;
}
ComPtr<ID3D12PipelineState> Pipeline(Gpu& g, ID3D12RootSignature* root, const char* fragment, DXGI_FORMAT format = rgba) {
    const auto path = ExeDir() / "shaders";
    const auto vs = ReadBinary(path / "rdna2_stk_vs.cso"), ps = ReadBinary(path / fragment);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = root;
    p.VS = {vs.data(), vs.size()};
    p.PS = {ps.data(), ps.size()};
    p.BlendState.RenderTarget[0] = {FALSE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
        D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP, D3D12_COLOR_WRITE_ENABLE_ALL};
    p.SampleMask = UINT_MAX;
    p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable = TRUE;
    p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    p.DepthStencilState.FrontFace = p.DepthStencilState.BackFace = {
        D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.NumRenderTargets = 1;
    p.RTVFormats[0] = format;
    p.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> out;
    Check(g.device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&out)), "Create STK graphics PSO");
    return out;
}
std::vector<float> Readback(ID3D12Resource* rb, const Footprint& fp) {
    const size_t row = width * channels * sizeof(float);
    if (fp.rowBytes != row) throw std::runtime_error("invalid STK readback stride");
    std::vector<float> out(pixels * channels);
    const D3D12_RANGE read{0, static_cast<SIZE_T>(fp.size)};
    void* mem = nullptr;
    Check(rb->Map(0, &read, &mem), "Map STK readback");
    for (size_t y = 0; y < height; ++y)
        std::memcpy(out.data() + y * width * channels,
                    static_cast<const uint8_t*>(mem) + fp.layout.Offset + y * fp.layout.Footprint.RowPitch, row);
    const D3D12_RANGE no{0, 0};
    rb->Unmap(0, &no);
    return out;
}
} // namespace stk_motion

void VerifyStkMotion(Gpu& g, const fs::path& output) {
    using namespace stk_motion;
    const auto root = Signature(g);
    const auto translated = Pipeline(g, root.Get(), "rdna2_stk_ps.cso");
    const auto reference = Pipeline(g, root.Get(), "rdna2_stk_ref_ps.cso");
    const auto rtDesc = Texture(rgba, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    const Footprint fp(g, rtDesc);

    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = 2;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> shaderHeap;
    Check(g.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&shaderHeap)), "Create STK SRV heap");
    const auto targetHeap = ScrapyardRaster::Heap(g, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    const auto rtv = targetHeap->GetCPUDescriptorHandleForHeapStart();
    const auto rbA = CreateReadback(g.device.Get(), fp.size), rbB = CreateReadback(g.device.Get(), fp.size);
    for (int frame = 0; frame < 8; ++frame) {
        const float f = static_cast<float>(frame), cx = .42f + .025f * f, cy = .76f;
        std::vector<float> color(pixels * channels), depth(pixels);
        for (UINT y = 0; y < height; ++y) {
            for (UINT x = 0; x < width; ++x) {
                const float u = (float(x) + .5f) / width, v = (float(y) + .5f) / height;
                const bool checker = (int((u + f * .023f) * 39) + int((v + f * .007f) * 31)) % 2 != 0;
                const bool road = std::abs(u - (.5f + .012f * f)) < .05f + (1 - v) * .24f;
                const float kx = (u - cx) / .10f, ky = (v - cy) / .075f;
                const bool kart = kx * kx + ky * ky < 1;
                const size_t at = size_t(y) * width + x;
                float* c = color.data() + at * channels;
                c[0] = checker ? .67f : .12f; c[1] = checker ? .53f : .22f;
                c[2] = checker ? .69f : .28f; c[3] = 1;
                if (road) for (UINT j = 0; j < 3; ++j) c[j] *= .6f;
                if (v < .4f) { c[0] = .26f + u * .4f; c[1] = .76f - v * .5f; c[2] = .68f + u * .2f; }
                if (kart) { c[0] = .95f; c[1] = .18f; c[2] = .12f; }
                depth[at] = kart ? .18f : v < .4f ? .97f : .8f - .4f * v;
            }
        }
        float constants[56]{};
        for (UINT i = 0; i < 3; ++i)
            for (UINT j = 0; j < 4; ++j) constants[i * 16 + j * 5] = 1.0f;
        constants[11] = -.34f;     // previousViewProjection[3,2]
        constants[12] = .025f * f;
        constants[13] = -.008f * f;
        constants[16 + 11] = .34f; // inverseProjection[3,2]
        constants[32 + 12] = .015f * f;
        constants[48] = float(width); constants[49] = float(height);
        constants[50] = cx; constants[51] = cy;
        constants[52] = frame == 0 ? 0.0f : .95f; constants[53] = .09f;

        const auto colorTex = Resource(g, D3D12_HEAP_TYPE_DEFAULT, Texture(rgba, D3D12_RESOURCE_FLAG_NONE),
                                       D3D12_RESOURCE_STATE_COPY_DEST);
        const auto depthTex = Resource(g, D3D12_HEAP_TYPE_DEFAULT,
                                      Texture(DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_FLAG_NONE),
                                      D3D12_RESOURCE_STATE_COPY_DEST);
        const auto target = Resource(g, D3D12_HEAP_TYPE_DEFAULT, rtDesc, D3D12_RESOURCE_STATE_RENDER_TARGET);
        const auto srv = shaderHeap->GetCPUDescriptorHandleForHeapStart();
        auto srvDepth = srv;
        srvDepth.ptr += g.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        g.device->CreateShaderResourceView(colorTex.Get(), nullptr, srv);
        g.device->CreateShaderResourceView(depthTex.Get(), nullptr, srvDepth);
        g.device->CreateRenderTargetView(target.Get(), nullptr, rtv);

        Check(g.allocator->Reset(), "Reset STK allocator");
        Check(g.list->Reset(g.allocator.Get(), nullptr), "Reset STK list");
        const auto cUpload = Upload(g, colorTex.Get(), color), dUpload = Upload(g, depthTex.Get(), depth);
        ID3D12DescriptorHeap* heaps[] = {shaderHeap.Get()};
        g.list->SetDescriptorHeaps(1, heaps);
        g.list->SetGraphicsRootSignature(root.Get());
        g.list->SetGraphicsRootDescriptorTable(0, shaderHeap->GetGPUDescriptorHandleForHeapStart());
        g.list->SetGraphicsRoot32BitConstants(1, 56, constants, 0);
        const D3D12_VIEWPORT vp{0, 0, float(width), float(height), 0, 1};
        const D3D12_RECT rect{0, 0, width, height};
        g.list->RSSetViewports(1, &vp);
        g.list->RSSetScissorRects(1, &rect);
        g.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const auto draw = [&](ID3D12PipelineState* pso, ID3D12Resource* rb) {
            const float clear[4]{0, 0, 0, 0};
            g.list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
            g.list->ClearRenderTargetView(rtv, clear, 0, nullptr);
            g.list->SetPipelineState(pso);
            g.list->DrawInstanced(3, 1, 0, 0);
            Transition(g, target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            const auto src = Subresource(target.Get()), dst = Packed(rb, fp);
            g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        };
        draw(reference.Get(), rbA.Get());
        Transition(g, target.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        draw(translated.Get(), rbB.Get());
        Check(g.list->Close(), "Close STK list");
        ID3D12CommandList* lists[] = {g.list.Get()};
        g.queue->ExecuteCommandLists(1, lists);
        WaitForGpu(g);
        const auto a = Readback(rbA.Get(), fp), b = Readback(rbB.Get(), fp);
        float worst = 0;
        size_t changed = 0;
        for (size_t i = 0; i < pixels; ++i) {
            float effect = 0;
            for (UINT j = 0; j < channels; ++j) {
                const size_t at = i * channels + j;
                if (!std::isfinite(a[at]) || !std::isfinite(b[at]))
                    throw std::runtime_error("nonfinite STK output");
                worst = std::max(worst, std::abs(a[at] - b[at]));
                effect = std::max(effect, std::abs(color[at] - b[at]));
            }
            if (a[i * channels + 3] != 1 || b[i * channels + 3] != 1)
                throw std::runtime_error("STK raster coverage failed");
            changed += effect > .025f;
        }
        std::printf("STK RDNA2 DXIL on D3D12 WARP frame %d: %zu pixels, max error %.8f, %zu affected\n",
                    frame, pixels, worst, changed);
        if (worst > .0015f || (frame == 0 ? changed != 0 : changed < 4000))
            throw std::runtime_error("STK motion differs from independent reference/control");
        if (frame == 7) {
            const auto rgb = [](const std::vector<float>& values) {
                std::vector<uint32_t> out(pixels, 0xff000000u);
                for (size_t i = 0; i < pixels; ++i)
                    for (UINT j = 0; j < 3; ++j)
                        out[i] |= static_cast<uint32_t>(std::lround(255 * std::clamp(values[i * channels + j], 0.f, 1.f)))
                                  << (j * 8);
                return out;
            };
            fs::create_directories(output);
            WritePpm(output / "antes.ppm", width, height, rgb(color));
            WritePpm(output / "despues.ppm", width, height, rgb(b));
            WritePpm(output / "referencia.ppm", width, height, rgb(a));
        }
    }
}
