#pragma once

// A WARP replay of the captured Fresnel subroutine, not the OpenMW renderer.
void VerifyOpenMWFresnel(Gpu& g, const fs::path& output) {
    namespace util = stk_motion;
    constexpr UINT width = 256, height = 128;
    const auto root = util::Signature(g);
    const auto rtvHeap = ScrapyardRaster::Heap(g, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    const auto rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
    const auto desc = util::Texture(util::rgba, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    const util::Footprint fp(g, desc);
    const auto target = util::Resource(g, D3D12_HEAP_TYPE_DEFAULT, desc, D3D12_RESOURCE_STATE_RENDER_TARGET);
    g.device->CreateRenderTargetView(target.Get(), nullptr, rtv);
    const auto render = [&](const char* fragment) {
        const auto pso = util::Pipeline(g, root.Get(), fragment);
        const auto rb = CreateReadback(g.device.Get(), fp.size);
        Check(g.allocator->Reset(), "Reset OpenMW allocator");
        Check(g.list->Reset(g.allocator.Get(), pso.Get()), "Reset OpenMW list");
        g.list->SetGraphicsRootSignature(root.Get());
        const float clear[4]{0, 0, 0, -1};
        g.list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        g.list->ClearRenderTargetView(rtv, clear, 0, nullptr);
        const D3D12_VIEWPORT vp{0, 0, float(width), float(height), 0, 1};
        const D3D12_RECT rect{0, 0, width, height};
        g.list->RSSetViewports(1, &vp);
        g.list->RSSetScissorRects(1, &rect);
        g.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g.list->DrawInstanced(3, 1, 0, 0);
        util::Transition(g, target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        const auto src = util::Subresource(target.Get()), dst = util::Packed(rb.Get(), fp);
        g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        util::Transition(g, target.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        Check(g.list->Close(), "Close OpenMW list");
        ID3D12CommandList* lists[] = {g.list.Get()};
        g.queue->ExecuteCommandLists(1, lists);
        WaitForGpu(g);
        return util::Readback(rb.Get(), fp);
    };
    const auto a = render("rdna2_openmw_ref_ps.cso"), b = render("rdna2_openmw_ps.cso");
    size_t total = 0, low = 0;
    float maxError = 0;
    std::vector<uint32_t> ref, translated;
    const auto rgb = [](const float* c) {
        uint32_t v = 0xff000000u;
        for (UINT j = 0; j < 3; ++j)
            v |= static_cast<uint32_t>(std::lround(255 * std::clamp(c[j], 0.f, 1.f))) << (8*j);
        return v;
    };
    for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) {
            const size_t idx = (size_t(y)*util::width + x)*4;
            if (!(a[idx+3] >= 0 && b[idx+3] >= 0)) throw std::runtime_error("OpenMW coverage failed");
            total += a[idx+3] == 1;
            low += a[idx+3] < .1f;
            for (UINT j = 0; j < 4; ++j) {
                const float d = std::abs(a[idx+j]-b[idx+j]);
                if (!std::isfinite(d)) throw std::runtime_error("OpenMW nonfinite result");
                maxError = std::max(maxError,d);
            }
            ref.push_back(rgb(a.data()+idx));
            translated.push_back(rgb(b.data()+idx));
        }
    }
    std::printf("OpenMW Fresnel on D3D12 WARP: %zu pixels, max %.8f, total/low reflection %zu/%zu\n",
                ref.size(), maxError, total, low);
    if (maxError > .0015f || total < 1000 || low < 1000)
        throw std::runtime_error("OpenMW Fresnel differs from independent reference/control");
    fs::create_directories(output);
    WritePpm(output / "antes.ppm", width, height, ref);
    WritePpm(output / "despues.ppm", width, height, translated);
}
