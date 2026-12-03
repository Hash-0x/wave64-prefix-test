#pragma once
#include <memory>
#include "rdna2_openmw_pond.h"

ComPtr<ID3D12RootSignature> OpenMWComputeSignature(Gpu& g) {
    const D3D12_DESCRIPTOR_RANGE ranges[]={
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,0},
    };
    // Two tables let any state or impact texture feed either ping-pong destination.
    D3D12_ROOT_PARAMETER params[2]{};
    for (UINT i=0;i<2;++i){
        params[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[i].DescriptorTable={1,&ranges[i]};
        params[i].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
    }
    const D3D12_ROOT_SIGNATURE_DESC d{2,params,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob;
    Check(D3D12SerializeRootSignature(&d,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr),"Serialize ripple compute root");
    ComPtr<ID3D12RootSignature> root;
    Check(g.device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)),
          "Create ripple compute root");
    return root;
}

// Two independent 12-step RGBA16F ping-pong replays on the software adapter.
void VerifyOpenMWRipples(Gpu& g, const fs::path& output, bool combined = false, bool compute = false) {
    namespace util = stk_motion;
    constexpr UINT n = 128, pixelCount = n*n, channels = 4;
    constexpr DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    const auto graphicsRoot = (!compute || combined) ? util::Signature(g) : ComPtr<ID3D12RootSignature>{};
    const auto computeRoot = compute ? OpenMWComputeSignature(g) : ComPtr<ID3D12RootSignature>{};
    ComPtr<ID3D12PipelineState> ref,lift;
    if(compute){
        g.rootSignature=computeRoot;
        const auto dir=ExeDir()/"shaders";
        ref=CreatePso(g,ReadBinary(dir/"rdna2_openmw_compute_ref.cso"),"Create reference OpenMW compute PSO");
        lift=CreatePso(g,ReadBinary(dir/"rdna2_openmw_compute.cso"),"Create translated OpenMW compute PSO");
    } else {
        ref=util::Pipeline(g,graphicsRoot.Get(),"rdna2_ripples_ref_ps.cso",format);
        lift=util::Pipeline(g,graphicsRoot.Get(),"rdna2_ripples_ps.cso",format);
    }
    const auto readable=compute ? (combined ?
        static_cast<D3D12_RESOURCE_STATES>(
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) :
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    const auto writable=compute?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_RENDER_TARGET;
    auto td=util::Texture(format,compute?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    td.Width = td.Height = n;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT64 size = 0, rowBytes = 0;
    UINT rows = 0;
    g.device->GetCopyableFootprints(&td, 0, 1, 0, &fp, &rows, &rowBytes, &size);
    if (rows != n || rowBytes != n*8) throw std::runtime_error("invalid ripples footprint");
    auto bufferDesc = D3D12_RESOURCE_DESC{};
    bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bufferDesc.Width = size;
    bufferDesc.Height = bufferDesc.DepthOrArraySize = bufferDesc.MipLevels = 1;
    bufferDesc.SampleDesc.Count = 1;
    bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const auto seed = util::Resource(g, D3D12_HEAP_TYPE_UPLOAD, bufferDesc, D3D12_RESOURCE_STATE_GENERIC_READ);
    std::vector<uint16_t> init(pixelCount*channels);
    for (UINT y=0;y<n;++y) for (UINT x=0;x<n;++x) {
        const int ax=int(x)-(compute?15:54), ay=int(y)-(compute?16:61), bx=int(x)-1, by=int(y)-95;
        auto& v=init[(y*n+x)*channels];
        if (ax*ax+ay*ay<19) v=0x3400; // 0.25
        if (bx*bx+by*by<7) v=0x3000;   // 0.125, near the boundary
    }
    if(combined) std::fill(init.begin(),init.end(),uint16_t{0});
    const D3D12_RANGE no{0,0};
    const auto writeSeed=[&](ID3D12Resource* b,const std::vector<uint16_t>& data){
        void* memory=nullptr;
        Check(b->Map(0,&no,&memory),"Map ripples seed");
        for (UINT y=0;y<n;++y)
            std::memcpy(static_cast<uint8_t*>(memory)+fp.Offset+y*fp.Footprint.RowPitch,data.data()+y*n*channels,
                        static_cast<size_t>(rowBytes));
        b->Unmap(0,nullptr);
    };
    writeSeed(seed.Get(),init);
    std::unique_ptr<OpenMWPond> scene;
    ComPtr<ID3D12PipelineState> impactRef, impactLift;
    if(combined){
        scene=std::make_unique<OpenMWPond>(g,graphicsRoot.Get());
        impactRef=util::Pipeline(g,graphicsRoot.Get(),"rdna2_impact_dynamic_ref_ps.cso",format);
        impactLift=util::Pipeline(g,graphicsRoot.Get(),"rdna2_impact_dynamic_ps.cso",format);
    }

    const UINT textureCount=combined?6u:4u;
    D3D12_DESCRIPTOR_HEAP_DESC sd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,textureCount*2+(compute?4u:0u),D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
    D3D12_DESCRIPTOR_HEAP_DESC rd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,textureCount,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
    ComPtr<ID3D12DescriptorHeap> shaderHeap, targetHeap;
    Check(g.device->CreateDescriptorHeap(&sd,IID_PPV_ARGS(&shaderHeap)),"Create ripple SRV heap");
    if(graphicsRoot) Check(g.device->CreateDescriptorHeap(&rd,IID_PPV_ARGS(&targetHeap)),"Create ripple RTV heap");
    const auto si=g.device->GetDescriptorHandleIncrementSize(sd.Type);
    const auto ri=g.device->GetDescriptorHandleIncrementSize(rd.Type);
    ComPtr<ID3D12Resource> t[6];
    D3D12_CPU_DESCRIPTOR_HANDLE rtv[6]{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpuSrv[6]{}, gpuUav[4]{};
    for(UINT i=0;i<textureCount;++i){
        auto desc=td;
        if(i>=4) desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        t[i]=util::Resource(g,D3D12_HEAP_TYPE_DEFAULT,desc,(i<4 && i%2==0)?D3D12_RESOURCE_STATE_COPY_DEST:readable);
    }
    for(UINT i=0;i<textureCount;++i){
        auto h=shaderHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr+=SIZE_T(i*2*si);
        g.device->CreateShaderResourceView(t[i].Get(),nullptr,h);
        h.ptr+=si;
        g.device->CreateShaderResourceView(t[i].Get(),nullptr,h);
        gpuSrv[i]=shaderHeap->GetGPUDescriptorHandleForHeapStart(); gpuSrv[i].ptr+=UINT64(i*2*si);
        if(!compute || i>=4){
            rtv[i]=targetHeap->GetCPUDescriptorHandleForHeapStart(); rtv[i].ptr+=SIZE_T(i*ri);
            g.device->CreateRenderTargetView(t[i].Get(),nullptr,rtv[i]);
        }
    }
    if(compute) for(UINT i=0;i<4;++i){
        const UINT slot=2*textureCount+i;
        auto h=shaderHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr+=SIZE_T(slot)*si;
        g.device->CreateUnorderedAccessView(t[i].Get(),nullptr,nullptr,h);
        gpuUav[i]=shaderHeap->GetGPUDescriptorHandleForHeapStart(); gpuUav[i].ptr+=UINT64(slot)*si;
    }
    const auto rbA=CreateReadback(g.device.Get(),size),rbB=CreateReadback(g.device.Get(),size);
    ComPtr<ID3D12Resource> impactReadA,impactReadB,preImpact;
    if(combined){
        impactReadA=CreateReadback(g.device.Get(),size);
        impactReadB=CreateReadback(g.device.Get(),size);
        preImpact=CreateReadback(g.device.Get(),size);
    }
    const auto packed=[&](ID3D12Resource* b){
        D3D12_TEXTURE_COPY_LOCATION loc{};
        loc.pResource=b; loc.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; loc.PlacedFootprint=fp;
        return loc;
    };
    const auto read=[&](ID3D12Resource* b){
        const D3D12_RANGE span{0,static_cast<SIZE_T>(size)};
        void* mem=nullptr;
        Check(b->Map(0,&span,&mem),"Map ripple readback");
        std::vector<uint16_t> out(pixelCount*channels);
        for(UINT y=0;y<n;++y)
            std::memcpy(out.data()+y*n*channels,static_cast<const uint8_t*>(mem)+fp.Offset+y*fp.Footprint.RowPitch,
                        static_cast<size_t>(rowBytes));
        b->Unmap(0,&no);
        return out;
    };
    const auto half=[](uint16_t bits) {
        const int exponent=int((bits>>10)&31);
        if(exponent==31) throw std::runtime_error("nonfinite ripple output");
        const int mantissa=bits&1023;
        const float v=std::ldexp(float(exponent?mantissa+1024:mantissa),exponent?exponent-25:-24);
        return bits&0x8000?-v:v;
    };
    std::vector<uint16_t> previous=init;
    for(UINT step=0;step<12;++step){
        const bool hit=combined && (step==2 || step==6);
        float inputs[56]{};
        if(hit){
            const int count=step==2?2:1;
            const float pair[]{54.f,72.f,5.f,0.f,61.f,74.f,4.5f,0.f};
            const float nearShore[]{2.f,66.f,5.f,0.f};
            if(step==2) std::memcpy(inputs,pair,sizeof(pair));
            else std::memcpy(inputs,nearShore,sizeof(nearShore));
            std::memcpy(inputs+12,&count,sizeof(count));
            inputs[13]=float(step)*.083f;
        }
        Check(g.allocator->Reset(),"Reset ripple allocator");
        Check(g.list->Reset(g.allocator.Get(),nullptr),"Reset ripple list");
        if(step==0) for(UINT i:{0u,2u}){
            const auto src=packed(seed.Get()),dst=util::Subresource(t[i].Get());
            g.list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            util::Transition(g,t[i].Get(),D3D12_RESOURCE_STATE_COPY_DEST,readable);
        }
        ID3D12DescriptorHeap* heaps[]={shaderHeap.Get()};
        g.list->SetDescriptorHeaps(1,heaps);
        if(computeRoot) g.list->SetComputeRootSignature(computeRoot.Get());
        if(graphicsRoot) g.list->SetGraphicsRootSignature(graphicsRoot.Get());
        const D3D12_VIEWPORT vp{0,0,float(n),float(n),0,1};
        const D3D12_RECT rect{0,0,n,n};
        g.list->RSSetViewports(1,&vp);
        g.list->RSSetScissorRects(1,&rect);
        g.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for(UINT base:{0u,2u}){
            const UINT i=base+(step%2), j=base+1-(step%2);
            UINT input=i;
            if(hit){
                if(base==2){
                    util::Transition(g,t[i].Get(),readable,D3D12_RESOURCE_STATE_COPY_SOURCE);
                    const auto src=util::Subresource(t[i].Get()), dst=packed(preImpact.Get());
                    g.list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
                    util::Transition(g,t[i].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,readable);
                }
                input=4+base/2;
                util::Transition(g,t[input].Get(),readable,D3D12_RESOURCE_STATE_RENDER_TARGET);
                g.list->OMSetRenderTargets(1,&rtv[input],FALSE,nullptr);
                g.list->SetGraphicsRootDescriptorTable(0,gpuSrv[i]);
                g.list->SetGraphicsRoot32BitConstants(1,56,inputs,0);
                g.list->SetPipelineState(base==0?impactRef.Get():impactLift.Get());
                g.list->DrawInstanced(3,1,0,0);
                util::Transition(g,t[input].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
                const auto src=util::Subresource(t[input].Get()),dst=packed(base==0?impactReadA.Get():impactReadB.Get());
                g.list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
                util::Transition(g,t[input].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,readable);
            }
            util::Transition(g,t[j].Get(),readable,writable);
            g.list->SetPipelineState(base==0?ref.Get():lift.Get());
            if(compute){
                g.list->SetComputeRootDescriptorTable(0,gpuSrv[input]);
                g.list->SetComputeRootDescriptorTable(1,gpuUav[j]);
                g.list->Dispatch(n/16,n/16,1);
            } else {
                g.list->OMSetRenderTargets(1,&rtv[j],FALSE,nullptr);
                g.list->SetGraphicsRootDescriptorTable(0,gpuSrv[input]);
                g.list->DrawInstanced(3,1,0,0);
            }
            util::Transition(g,t[j].Get(),writable,D3D12_RESOURCE_STATE_COPY_SOURCE);
            const auto src=util::Subresource(t[j].Get()), dst=packed(base==0?rbA.Get():rbB.Get());
            g.list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            util::Transition(g,t[j].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,readable);
        }
        if(scene){
            const UINT next=1-(step%2);
            scene->Draw(g,gpuSrv[next],step,0);
            scene->Draw(g,gpuSrv[2+next],step,1);
            scene->Draw(g,gpuSrv[2+next],step,2);
        }
        Check(g.list->Close(),"Close ripple list");
        ID3D12CommandList* lists[]={g.list.Get()};
        g.queue->ExecuteCommandLists(1,lists);
        WaitForGpu(g);
        if(hit){
            const auto imA=read(impactReadA.Get()),imB=read(impactReadB.Get()),before=read(preImpact.Get());
            size_t touched=0, edge=0, overlap=0;
            float maxImpact=0;
            for(UINT k=0;k<pixelCount*channels;++k){
                const float v=half(imB[k]);
                if(k%channels==0 && std::abs(half(before[k])-v)>.02f){
                    ++touched;
                    const UINT x=k/channels%n, y=k/channels/n;
                    edge+=x<4;
                    overlap+=x>=56 && x<=59 && y>=70 && y<=76 && v<-.21f;
                }
                maxImpact=std::max(maxImpact,std::abs(half(imA[k])-v));
            }
            std::printf("OpenMW GPU dynamic impacts at step %u: %u pixels, %zu touched (%zu edge / %zu overlap), max error %.8f\n",
                        step,pixelCount,touched,edge,overlap,maxImpact);
            if(touched<65 || touched>650 || maxImpact>.004f || (step==2?overlap<4:edge<12))
                throw std::runtime_error("translated dynamic impacts failed reference or footprint control");
        }
        const auto a=read(rbA.Get()), b=read(rbB.Get());
        float maxError=0;
        bool neg=false,pos=false;
        float edgeMax=0;
        for(UINT k=0;k<pixelCount*channels;++k){
            const float q=half(b[k]);
            maxError=std::max(maxError,std::abs(half(a[k])-q));
            if(k%channels>=2){neg|=q<-.01f; pos|=q>.01f;}
            if((k%(n*channels))==0) edgeMax=std::max(edgeMax,std::abs(q));
        }
        std::printf("OpenMW %s ripple DXIL on D3D12 WARP step %u: %u pixels, max deviation %.8f\n",
                    compute?"compute":"fragment",step+1,pixelCount,maxError);
        const bool still=combined&&step<2;
        if(maxError>(compute?.005f:.02f) || (compute&&(!combined||step>=6)&&edgeMax<.005f) || (still ? neg||pos : !neg||!pos||b==previous))
            throw std::runtime_error("ripple replay failed comparison or motion control");
        previous=b;
        if(scene) scene->Verify(step,output);
        else if(step==0||step==5||step==11){
            const auto rgb=[&](const std::vector<uint16_t>& data){
                std::vector<uint32_t> out(pixelCount,0xff000000u);
                for(UINT k=0;k<pixelCount;++k){
                    const float z=half(data[k*channels]);
                    const float color[]={.15f+z*1.1f,.25f+z*1.1f,.39f+z*.9f};
                    for(UINT j=0;j<3;++j) out[k]|=static_cast<uint32_t>(std::lround(255*std::clamp(color[j],0.f,1.f)))<<(8*j);
                }
                return out;
            };
            const auto where=output/("step-"+std::to_string(step+1));
            fs::create_directories(where);
            WritePpm(where/"antes.ppm",n,n,rgb(a));
            WritePpm(where/"despues.ppm",n,n,rgb(b));
        }
    }
}
