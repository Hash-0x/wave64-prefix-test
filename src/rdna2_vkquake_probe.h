#pragma once

// A WARP replay of the captured fragment stage, not a vkQuake runtime.
std::vector<uint32_t> RenderQuakeFog(Gpu& g, UINT width, UINT height, bool translated, float density) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    ComPtr<ID3D12Resource> target;
    Check(g.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
              D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&target)), "Create vkQuake probe target");
    ScrapyardRaster raster;
    raster.Init(g, target.Get(), width, height, 0.0f, translated ? MeshRoute::QuakeFog : MeshRoute::QuakeReference);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 bytes = 0, rowBytes = 0;
    UINT rows = 0;
    g.device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, &rows, &rowBytes, &bytes);
    if (rows != height || rowBytes != static_cast<UINT64>(width) * 4)
        throw std::runtime_error("invalid vkQuake readback dimensions");
    const auto readback = CreateReadback(g.device.Get(), bytes);

    Check(g.allocator->Reset(), "Reset vkQuake probe allocator");
    Check(g.list->Reset(g.allocator.Get(), nullptr), "Reset vkQuake probe list");
    raster.Draw(g, width, height, false, density);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = target.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    g.list->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    src.pResource = target.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource = readback.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint = layout;
    g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    Check(g.list->Close(), "Close vkQuake probe list");
    ID3D12CommandList* lists[] = {g.list.Get()};
    g.queue->ExecuteCommandLists(1, lists);
    WaitForGpu(g);

    std::vector<uint32_t> result(static_cast<size_t>(width) * height);
    void* memory = nullptr;
    const D3D12_RANGE read{static_cast<SIZE_T>(layout.Offset), static_cast<SIZE_T>(bytes)};
    Check(readback->Map(0, &read, &memory), "Map vkQuake probe");
    const auto* data = static_cast<const uint8_t*>(memory) + layout.Offset;
    for (size_t y = 0; y < height; ++y)
        std::memcpy(result.data() + y * width, data + y * layout.Footprint.RowPitch, static_cast<size_t>(rowBytes));
    const D3D12_RANGE noWrite{0, 0};
    readback->Unmap(0, &noWrite);
    return result;
}

void VerifyQuakeFog(Gpu& g, const fs::path& output) {
    constexpr UINT width = 640, height = 360, pixels = width * height;
    std::vector<uint32_t> noFog, fullFog;
    for (const float density : {0.0f, .045f, .085f}) {
        const auto reference = RenderQuakeFog(g, width, height, false, density);
        auto translated = RenderQuakeFog(g, width, height, true, density);
        UINT correct = 0;
        int worst = 0;
        for (UINT i = 0; i < pixels; ++i) {
            int error = 0;
            for (const unsigned shift : {0u, 8u, 16u, 24u}) {
                const int a = int((reference[i] >> shift) & 255u), b = int((translated[i] >> shift) & 255u);
                error = std::max(error, std::abs(a - b));
            }
            correct += error <= 1;
            worst = std::max(worst, error);
        }
        std::printf("vkQuake basic_notex RADV -> WARP fog %.3f: %u/%u pixeles, error maximo %d/255\n",
                    density, correct, pixels, worst);
        if (correct != pixels) throw std::runtime_error("vkQuake fog differs from GLSL-equivalent reference");
        if (density == 0.0f) noFog = std::move(translated);
        else if (density > .08f) fullFog = std::move(translated);
    }
    UINT changed = 0;
    for (UINT i = 0; i < pixels; ++i) changed += noFog[i] != fullFog[i];
    if (changed < pixels / 10) throw std::runtime_error("fog did not visibly change the scene");
    fs::create_directories(output);
    WritePpm(output / "antes.ppm", width, height, noFog);
    WritePpm(output / "despues.ppm", width, height, fullFog);
}
