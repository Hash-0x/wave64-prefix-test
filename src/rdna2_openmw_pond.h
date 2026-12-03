#pragma once

// Offscreen scene compositor. The state texture never leaves the GPU between the two passes.
struct OpenMWPond {
    ComPtr<ID3D12PipelineState> ref, lift;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12Resource> target, buffers[3];
    stk_motion::Footprint fp;

    OpenMWPond(Gpu& g, ID3D12RootSignature* root)
        : fp(g, stk_motion::Texture(stk_motion::rgba, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
        namespace u = stk_motion;
        ref = u::Pipeline(g, root, "rdna2_pond_ref_ps.cso");
        lift = u::Pipeline(g, root, "rdna2_pond_ps.cso");
        const auto desc = u::Texture(u::rgba, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        target = u::Resource(g, D3D12_HEAP_TYPE_DEFAULT, desc, D3D12_RESOURCE_STATE_RENDER_TARGET);
        heap = ScrapyardRaster::Heap(g, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        g.device->CreateRenderTargetView(target.Get(), nullptr, heap->GetCPUDescriptorHandleForHeapStart());
        for (auto& b : buffers) b = CreateReadback(g.device.Get(), fp.size);
    }
    void Draw(Gpu& g, D3D12_GPU_DESCRIPTOR_HANDLE waves, UINT step, UINT route) {
        namespace u = stk_motion;
        const auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
        const float clear[4]{0,0,0,-1};
        g.list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        g.list->ClearRenderTargetView(rtv, clear, 0, nullptr);
        const D3D12_VIEWPORT vp{0,0,float(u::width),float(u::height),0,1};
        const D3D12_RECT rect{0,0,u::width,u::height};
        g.list->RSSetViewports(1,&vp);
        g.list->RSSetScissorRects(1,&rect);
        g.list->SetGraphicsRootDescriptorTable(0,waves);
        float data[56]{float(step),route==2?1.f:0.f};
        g.list->SetGraphicsRoot32BitConstants(1,56,data,0);
        g.list->SetPipelineState(route==0?ref.Get():lift.Get());
        g.list->DrawInstanced(3,1,0,0);
        u::Transition(g,target.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        const auto src=u::Subresource(target.Get()), dst=u::Packed(buffers[route].Get(),fp);
        g.list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        u::Transition(g,target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    void Verify(UINT step, const fs::path& out) {
        namespace u = stk_motion;
        const auto a=u::Readback(buffers[0].Get(),fp), b=u::Readback(buffers[1].Get(),fp);
        const auto flat=u::Readback(buffers[2].Get(),fp);
        size_t visible=0, changed=0, over=0;
        float maxDiff=0;
        for(size_t i=0;i<u::pixels;++i){
            if(!(a[i*4+3]>=0 && b[i*4+3]>=0 && flat[i*4+3]>=0))
                throw std::runtime_error("pond raster coverage failed");
            visible+=b[i*4+3]<.99f;
            float diff=0, effect=0;
            for (UINT j=0;j<4;++j){
                const size_t k=i*4+j;
                if(!std::isfinite(a[k])||!std::isfinite(b[k])||!std::isfinite(flat[k]))
                    throw std::runtime_error("nonfinite pond color");
                diff=std::max(diff,std::abs(a[k]-b[k]));
                if(j<3) effect=std::max(effect,std::abs(b[k]-flat[k]));
            }
            changed+=effect>.006f;
            over+=diff>.012f;
            maxDiff=std::max(maxDiff,diff);
        }
        std::printf("OpenMW pond DXIL on D3D12 WARP frame %u: %zu pixels, water %zu, wave-visible %zu, max %.8f, over .012: %zu\n",
                    step,u::pixels,visible,changed,maxDiff,over);
        if(visible<5000 || maxDiff>.040f || over>80 || (step<2?changed!=0:changed<12))
            throw std::runtime_error("pond scene disagrees with reference or no-wave control");
        const auto rgb=[](const std::vector<float>& src){
            std::vector<uint32_t> v(u::pixels,0xff000000u);
            for(size_t i=0;i<u::pixels;++i) for(UINT j=0;j<3;++j)
                v[i] |= static_cast<uint32_t>(std::lround(255*std::clamp(src[4*i+j],0.f,1.f))) << (j*8);
            return v;
        };
        char name[16]{};
        std::snprintf(name,sizeof(name),"frame-%02u",step);
        const auto where=out/name;
        fs::create_directories(where);
        WritePpm(where/"antes.ppm",u::width,u::height,rgb(flat));
        WritePpm(where/"despues.ppm",u::width,u::height,rgb(b));
        if(step==2 || step==11) WritePpm(where/"reference.ppm",u::width,u::height,rgb(a));
    }
};
