#pragma once

// The two decoded LuxCore passes use the same root ABI. The status UAV
// must remain zero; it reports invalid addresses or an exceeded CFG budget.
int VerifyLuxCoreBlur(Gpu& g) {
    D3D12_ROOT_PARAMETER params[4]{};
    for (auto& param : params) param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[2].Descriptor.ShaderRegister = 1;
    params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[3].Constants = {0, 0, 3};
    D3D12_ROOT_SIGNATURE_DESC root{};
    root.NumParameters = 4;
    root.pParameters = params;
    ComPtr<ID3DBlob> blob;
    Check(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr), "Serialize Gaussian signature");
    Check(g.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g.rootSignature)),
          "Create Gaussian signature");
    const auto shaders = ExeDir() / "shaders";
    const auto xPso = CreatePso(g, ReadBinary(shaders / "rdna2_luxcore_blur_x.cso"), "LuxCore Gaussian X");
    const auto yPso = CreatePso(g, ReadBinary(shaders / "rdna2_luxcore_blur_y.cso"), "LuxCore Gaussian Y");

    const auto create = [&](UINT64 bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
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
                    state, nullptr, IID_PPV_ARGS(&buffer)), "Create Gaussian buffer");
        return buffer;
    };

    struct Test { UINT width, height; float weight; };
    const Test tests[] = {{2, 2, .15f}, {17, 11, .45f}, {257, 9, .65f}, {9, 259, 1.0f}};
    constexpr UINT guardWords = 12;
    constexpr uint32_t guard = 0xC0FFEE77u;
    constexpr UINT repetitions = 3;  // LuxCore applies X then Y three times.
    for (const auto& test : tests) {
        const UINT w = test.width, h = test.height, count = w * h, words = count * 3;
        const UINT64 bytes = (words + guardWords) * sizeof(uint32_t);
        const auto init = create(bytes * 2 + 4, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE,
                                 D3D12_RESOURCE_STATE_GENERIC_READ);
        const auto image = create(bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                  D3D12_RESOURCE_STATE_COPY_DEST);
        const auto scratch = create(bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                    D3D12_RESOURCE_STATE_COPY_DEST);
        const auto status = create(4, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                   D3D12_RESOURCE_STATE_COPY_DEST);
        const auto readback = CreateReadback(g.device.Get(), bytes * 2 + 4);

        std::vector<uint32_t> seed(static_cast<size_t>(words + guardWords) * 2 + 1, guard);
        std::vector<double> reference(words);
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) for (UINT c = 0; c < 3; ++c) {
            const UINT i = (y * w + x) * 3 + c;
            const float value = float((x * 19 + y * 41 + c * 53 + (x * y) % 29) % 97) / 32.0f;
            seed[i] = LuxBits(value);
            reference[i] = value;
        }
        seed.back() = 0;
        void* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        Check(init->Map(0, &noRead, &mapped), "Map Gaussian seed");
        std::memcpy(mapped, seed.data(), seed.size() * sizeof(uint32_t));
        const D3D12_RANGE written{0, static_cast<SIZE_T>(bytes * 2 + 4)};
        init->Unmap(0, &written);

        Check(g.allocator->Reset(), "Reset Gaussian allocator");
        Check(g.list->Reset(g.allocator.Get(), xPso.Get()), "Reset Gaussian list");
        g.list->CopyBufferRegion(image.Get(), 0, init.Get(), 0, bytes);
        g.list->CopyBufferRegion(scratch.Get(), 0, init.Get(), bytes, bytes);
        g.list->CopyBufferRegion(status.Get(), 0, init.Get(), bytes * 2, 4);
        const auto transition = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource = resource;
            b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            b.Transition.StateBefore = from;
            b.Transition.StateAfter = to;
            g.list->ResourceBarrier(1, &b);
        };
        transition(image.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transition(scratch.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        transition(status.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        g.list->SetComputeRootSignature(g.rootSignature.Get());
        const UINT paramsData[] = {w, h, LuxBits(test.weight)};
        g.list->SetComputeRoot32BitConstants(3, 3, paramsData, 0);
        g.list->SetComputeRootUnorderedAccessView(2, status->GetGPUVirtualAddress());
        const auto dispatch = [&](ID3D12PipelineState* pso, ID3D12Resource* input, ID3D12Resource* output, UINT linesCount) {
            g.list->SetPipelineState(pso);
            g.list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress());
            g.list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
            g.list->Dispatch((linesCount + 255) / 256, 1, 1);
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            barrier.UAV.pResource = status.Get();
            g.list->ResourceBarrier(1, &barrier);
            transition(output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            transition(input, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        };
        for (UINT i = 0; i < repetitions; ++i) {
            dispatch(xPso.Get(), image.Get(), scratch.Get(), h);
            dispatch(yPso.Get(), scratch.Get(), image.Get(), w);
        }
        transition(scratch.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        transition(image.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
        transition(status.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        g.list->CopyBufferRegion(readback.Get(), 0, scratch.Get(), 0, bytes);
        g.list->CopyBufferRegion(readback.Get(), bytes, image.Get(), 0, bytes);
        g.list->CopyBufferRegion(readback.Get(), bytes * 2, status.Get(), 0, 4);
        Check(g.list->Close(), "Close Gaussian list");
        ID3D12CommandList* lists[] = {g.list.Get()};
        g.queue->ExecuteCommandLists(1, lists);
        WaitForGpu(g);

        const auto cpuPass = [&](const std::vector<double>& src, bool alongX) {
            std::vector<double> dst(words);
            for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) {
                for (UINT c = 0; c < 3; ++c) {
                    const UINT i = (y * w + x) * 3 + c;
                    double sum = src[i], norm = 1.0;
                    for (int delta : {-1, 1}) {
                        const int xx = int(x) + (alongX ? delta : 0), yy = int(y) + (alongX ? 0 : delta);
                        if (xx >= 0 && xx < int(w) && yy >= 0 && yy < int(h)) {
                            sum += static_cast<double>(test.weight) * src[(size_t(yy) * w + size_t(xx)) * 3 + c];
                            norm += test.weight;
                        }
                    }
                    dst[i] = sum / norm;
                }
            }
            return dst;
        };
        std::vector<double> referenceX;
        for (UINT i = 0; i < repetitions; ++i) {
            referenceX = cpuPass(reference, true);
            reference = cpuPass(referenceX, false);
        }
        Check(readback->Map(0, &written, &mapped), "Map Gaussian result");
        const auto* observed = static_cast<const uint32_t*>(mapped);
        UINT correctX = 0, correctY = 0, guards = 0;
        double maxError = 0;
        for (UINT i = 0; i < words; ++i) {
            const double errorX = std::abs(double(LuxFloat(observed[i])) - referenceX[i]);
            const double errorY = std::abs(double(LuxFloat(observed[words + guardWords + i])) - reference[i]);
            correctX += errorX <= 1e-5;
            correctY += errorY <= 1e-5;
            maxError = std::max(maxError, std::max(errorX, errorY));
            if ((correctX != i + 1 || correctY != i + 1) && (i == 0 || correctX == i || correctY == i))
                std::fprintf(stderr, "Gaussian sample %u: X %.7g vs %.7g, Y %.7g vs %.7g\n", i,
                             double(LuxFloat(observed[i])), referenceX[i],
                             double(LuxFloat(observed[words + guardWords + i])), reference[i]);
        }
        for (UINT i = 0; i < guardWords; ++i) {
            guards += observed[words + i] == guard;
            guards += observed[2 * words + guardWords + i] == guard;
        }
        const uint32_t flags = observed[(words + guardWords) * 2];
        readback->Unmap(0, &noRead);
        std::printf("LuxCore Gaussian WARP %ux%u: X %u/%u, Y %u/%u, guards %u/%u, max %.3g, faults 0x%x\n",
                    w, h, correctX, words, correctY, words, guards, 2 * guardWords, maxError, flags);
        if (correctX != words || correctY != words || guards != 2 * guardWords || flags != 0) return 1;
    }
    return 0;
}
