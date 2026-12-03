#pragma once

// Included by main.cpp after the shared D3D12 standalone harness and NightFrames.
constexpr DXGI_FORMAT kNightTextureFormat = DXGI_FORMAT_R32_UINT;
#include "rdna2_scrapyard_raster.h"

void CreateNightTextureSignature(Gpu& g) {
    D3D12_DESCRIPTOR_RANGE ranges[2]{};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    D3D12_ROOT_PARAMETER params[3]{};
    for (UINT i = 0; i < 2; ++i) {
        ranges[i].NumDescriptors = 1;
        ranges[i].BaseShaderRegister = 0;
        ranges[i].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
        params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[i].DescriptorTable = {1, &ranges[i]};
        params[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[2].Constants = {0, 0, 2}; // b0: width, height.
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 3;
    desc.pParameters = params;
    ComPtr<ID3DBlob> blob;
    Check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr),
          "SerializeRootSignature (night textures)");
    Check(g.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                        IID_PPV_ARGS(&g.rootSignature)),
          "CreateRootSignature (night textures)");
}

NightFrames RenderNightTextures(Gpu& g, UINT width, UINT height, bool threeD = false,
                               bool nativeImage = false, bool outline = false, float travel = 0.0f,
                               MeshRoute route = MeshRoute::NativeLit, bool alternateCamera = false) {
    if (!width || !height || width > 4096 || height > 4096)
        throw std::invalid_argument("invalid demo texture dimensions");

    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
    support.Format = kNightTextureFormat;
    Check(g.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)),
          "CheckFeatureSupport (R32_UINT)");
    const auto needed = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_SHADER_LOAD |
                        D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW |
                        (threeD ? D3D12_FORMAT_SUPPORT1_RENDER_TARGET : 0);
    if ((support.Support1 & needed) != needed || !(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE))
        throw std::runtime_error("WARP no admite el uso SRV/UAV de R32_UINT para esta demo");

    CreateNightTextureSignature(g);
    const auto shaders = ExeDir() / "shaders";
    ComPtr<ID3D12PipelineState> scenePso;
    if (!threeD) {
        const char* sceneShader = outline ? "rdna2_edge_fixture.cso" : "rdna2_night_scene_texture.cso";
        scenePso = CreatePso(g, ReadBinary(shaders / sceneShader), sceneShader);
    }
    const char* grade = outline ? "rdna2_motion_edges.cso" :
                        (nativeImage ? "rdna2_night_grade_image.cso" : "rdna2_night_grade_texture.cso");
    const auto gradePso = CreatePso(g, ReadBinary(shaders / grade), grade);

    D3D12_RESOURCE_DESC texDesc{};
    texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texDesc.Width = width;
    texDesc.Height = height;
    texDesc.DepthOrArraySize = 1;
    texDesc.MipLevels = 1;
    texDesc.Format = kNightTextureFormat;
    texDesc.SampleDesc.Count = 1;
    texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    texDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    const auto makeTexture = [&](D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
        auto actual = texDesc;
        actual.Flags = flags;
        ComPtr<ID3D12Resource> r;
        Check(g.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &actual,
                  state, nullptr, IID_PPV_ARGS(&r)),
              "CreateCommittedResource (night texture)");
        return r;
    };
    const auto sceneState = threeD ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    const auto scene = makeTexture(threeD ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, sceneState);
    const auto filtered = makeTexture(D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ScrapyardRaster raster;
    if (threeD) raster.Init(g, scene.Get(), width, height, travel, route);

    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.NumDescriptors = 4;
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    Check(g.device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&descriptors)), "CreateDescriptorHeap (night textures)");
    const UINT step = g.device->GetDescriptorHandleIncrementSize(heapDesc.Type);
    const auto cpu = [&](UINT slot) {
        auto handle = descriptors->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(step) * slot;
        return handle;
    };
    const auto gpu = [&](UINT slot) {
        auto handle = descriptors->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<UINT64>(step) * slot;
        return handle;
    };
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = kNightTextureFormat;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
    uav.Format = kNightTextureFormat;
    uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    g.device->CreateShaderResourceView(nullptr, &srv, cpu(0));
    if (!threeD) g.device->CreateUnorderedAccessView(scene.Get(), nullptr, &uav, cpu(1));
    g.device->CreateShaderResourceView(scene.Get(), &srv, cpu(2));
    g.device->CreateUnorderedAccessView(filtered.Get(), nullptr, &uav, cpu(3));

    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT rows = 0;
    UINT64 rowBytes = 0, bytes = 0;
    g.device->GetCopyableFootprints(&texDesc, 0, 1, 0, &layout, &rows, &rowBytes, &bytes);
    if (rows != height || rowBytes != static_cast<UINT64>(width) * sizeof(uint32_t)
            || layout.Footprint.RowPitch < rowBytes || bytes > SIZE_MAX)
        throw std::runtime_error("invalid texture readback footprint");
    const auto makeReadback = [&]() {
        return CreateReadback(g.device.Get(), bytes);
    };
    const auto sceneReadback = makeReadback();
    const auto filteredReadback = makeReadback();

    Check(g.allocator->Reset(), "Reset allocator (night textures)");
    Check(g.list->Reset(g.allocator.Get(), scenePso.Get()), "Reset list (night textures)");
    g.list->SetComputeRootSignature(g.rootSignature.Get());
    ID3D12DescriptorHeap* heaps[] = {descriptors.Get()};
    g.list->SetDescriptorHeaps(1, heaps);
    const UINT dims[] = {width, height};
    g.list->SetComputeRoot32BitConstants(2, 2, dims, 0);
    const auto transition = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = resource;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = from;
        b.Transition.StateAfter = to;
        g.list->ResourceBarrier(1, &b);
    };
    const UINT groupsX = (width + 15) / 16, groupsY = (height + 7) / 8;

    // Both passes and both readback copies are submitted together. The
    // render-target/UAV-to-SRV transition separates the scene and filter.
    if (threeD) {
        raster.Draw(g, width, height, alternateCamera);
    } else {
        g.list->SetComputeRootDescriptorTable(0, gpu(0));
        g.list->SetComputeRootDescriptorTable(1, gpu(1));
        g.list->Dispatch(groupsX, groupsY, 1);
    }
    transition(scene.Get(), sceneState, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    g.list->SetPipelineState(gradePso.Get());
    g.list->SetComputeRootDescriptorTable(0, gpu(2));
    g.list->SetComputeRootDescriptorTable(1, gpu(3));
    const UINT extra = nativeImage || outline ? 1u : 0u; // Exercise both out-of-range axes.
    g.list->Dispatch(groupsX + extra, groupsY + extra, 1);
    transition(scene.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(filtered.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);

    const auto copy = [&](ID3D12Resource* src, ID3D12Resource* dst) {
        D3D12_TEXTURE_COPY_LOCATION source{}, destination{};
        source.pResource = src;
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 0;
        destination.pResource = dst;
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint = layout;
        g.list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    };
    copy(scene.Get(), sceneReadback.Get());
    copy(filtered.Get(), filteredReadback.Get());
    Check(g.list->Close(), "Close list (night textures)");
    ID3D12CommandList* lists[] = {g.list.Get()};
    g.queue->ExecuteCommandLists(1, lists);
    WaitForGpu(g);

    const auto read = [&](ID3D12Resource* src) {
        std::vector<uint32_t> result(static_cast<size_t>(width) * height);
        void* mapped = nullptr;
        const D3D12_RANGE requested{static_cast<SIZE_T>(layout.Offset), static_cast<SIZE_T>(bytes)};
        Check(src->Map(0, &requested, &mapped), "Map texture readback");
        const auto* pixels = static_cast<const uint8_t*>(mapped) + layout.Offset;
        for (size_t y = 0; y < height; ++y)
            std::memcpy(result.data() + y * width, pixels + y * layout.Footprint.RowPitch,
                        static_cast<size_t>(rowBytes));
        const D3D12_RANGE noWrite{0, 0};
        src->Unmap(0, &noWrite);
        return result;
    };
    return {read(sceneReadback.Get()), read(filteredReadback.Get())};
}
