#pragma once

// WARP fixture for the actual LuxCore OpenCL kernel translated to DXIL.
// The RGB32F buffer is updated in place; a padded tail catches bad limits.
uint32_t LuxBits(float x) { uint32_t bits; std::memcpy(&bits, &x, sizeof(bits)); return bits; }
float LuxFloat(uint32_t bits) { float x; std::memcpy(&x, &bits, sizeof(x)); return x; }

int VerifyLuxCoreLinear(Gpu& g) {
    constexpr UINT width = 13, height = 15, count = width * height, groups = 2, padded = groups * 128;
    constexpr uint32_t guard = 0xC0FFEE77u;
    std::vector<uint32_t> seed(padded * 3, guard);
    for (UINT i = 0; i < count; ++i) {
        seed[i * 3] = i % 13 == 0 ? 0x7f800000u : i % 17 == 0 ? 0xff800000u :
                      i % 23 == 0 ? 0x7fc00035u : LuxBits(float(int(i % 64) - 25) / 8.0f);
        seed[i * 3 + 1] = i % 11 == 0 ? 0x80000000u : LuxBits(float(i % 32) / 4.0f);
        seed[i * 3 + 2] = LuxBits(float(int(i % 47) - 12) / 16.0f);
    }

    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[1].Constants = {0, 0, 3};
    D3D12_ROOT_SIGNATURE_DESC root{};
    root.NumParameters = 2;
    root.pParameters = params;
    ComPtr<ID3DBlob> blob;
    Check(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr), "Serialize LuxCore signature");
    Check(g.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g.rootSignature)),
          "Create LuxCore signature");
    const auto pso = CreatePso(g, ReadBinary(ExeDir() / "shaders" / "rdna2_luxcore_linear.cso"), "LuxCore LinearToneMap_Apply");

    const UINT64 bytes = seed.size() * sizeof(uint32_t);
    const auto create = [&](D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = type;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        desc.Flags = flags;
        ComPtr<ID3D12Resource> buffer;
        Check(g.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                    state, nullptr, IID_PPV_ARGS(&buffer)), "Create LuxCore buffer");
        return buffer;
    };
    const auto upload = create(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    const auto readback = CreateReadback(g.device.Get(), bytes);
    void* mapped = nullptr;
    const D3D12_RANGE noRead{0, 0};
    Check(upload->Map(0, &noRead, &mapped), "Map LuxCore seed");
    std::memcpy(mapped, seed.data(), static_cast<size_t>(bytes));
    const D3D12_RANGE written{0, static_cast<SIZE_T>(bytes)};
    upload->Unmap(0, &written);
    for (const float scale : {0.5f, 1.75f}) {
        const auto image = create(D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                  D3D12_RESOURCE_STATE_COPY_DEST);
        Check(g.allocator->Reset(), "Reset LuxCore allocator");
        Check(g.list->Reset(g.allocator.Get(), pso.Get()), "Reset LuxCore commands");
        const auto transition = [&](D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource = image.Get();
            b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            b.Transition.StateBefore = from;
            b.Transition.StateAfter = to;
            g.list->ResourceBarrier(1, &b);
        };
        g.list->CopyBufferRegion(image.Get(), 0, upload.Get(), 0, bytes);
        transition(D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        g.list->SetComputeRootSignature(g.rootSignature.Get());
        g.list->SetComputeRootUnorderedAccessView(0, image->GetGPUVirtualAddress());
        const UINT constants[] = {width, height, LuxBits(scale)};
        g.list->SetComputeRoot32BitConstants(1, 3, constants, 0);
        g.list->Dispatch(groups, 1, 1);
        transition(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        g.list->CopyBufferRegion(readback.Get(), 0, image.Get(), 0, bytes);
        Check(g.list->Close(), "Close LuxCore commands");
        ID3D12CommandList* lists[] = {g.list.Get()};
        g.queue->ExecuteCommandLists(1, lists);
        WaitForGpu(g);

        Check(readback->Map(0, &written, &mapped), "Map LuxCore result");
        const auto* result = static_cast<const uint32_t*>(mapped);
        UINT correct = 0, untouched = 0;
        for (UINT i = 0; i < padded; ++i) {
            bool equal = true;
            const bool inactive = i >= count || std::isinf(LuxFloat(seed[i * 3]));
            for (UINT c = 0; c < 3; ++c) {
                const UINT j = i * 3 + c;
                if (inactive) equal &= result[j] == seed[j];
                else {
                    const float expected = LuxFloat(seed[j]) * scale;
                    equal &= std::isnan(expected) ? std::isnan(LuxFloat(result[j])) : result[j] == LuxBits(expected);
                }
            }
            if (i < count) correct += equal;
            else untouched += equal;
        }
        readback->Unmap(0, &noRead);
        std::printf("LuxCore LinearToneMap_Apply WARP x%.2f: %u/%u RGB, %u/%u guardias\n",
                    scale, correct, count, untouched, padded - count);
        if (correct != count || untouched != padded - count) return 1;
    }
    return 0;
}
