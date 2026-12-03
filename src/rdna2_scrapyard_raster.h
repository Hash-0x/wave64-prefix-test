#pragma once
#include "rdna2_scrapyard_mesh.h"

// Native 3D raster pass. The translated RDNA 2 shader runs after this pass.
struct ScrapyardRaster {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> sky, mesh;
    ComPtr<ID3D12DescriptorHeap> rtvHeap, dsvHeap;
    ComPtr<ID3D12Resource> depth, vertices;
    D3D12_VERTEX_BUFFER_VIEW view{};
    UINT vertexCount = 0;

    static ComPtr<ID3D12DescriptorHeap> Heap(Gpu& g, D3D12_DESCRIPTOR_HEAP_TYPE type) {
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = type;
        desc.NumDescriptors = 1;
        ComPtr<ID3D12DescriptorHeap> result;
        Check(g.device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&result)), "CreateDescriptorHeap (3D)");
        return result;
    }

    void Init(Gpu& g, ID3D12Resource* target, UINT width, UINT height, float travel = 0.0f) {
        D3D12_ROOT_PARAMETER param{};
        param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param.Constants = {0, 0, 2};
        param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 1;
        rootDesc.pParameters = &param;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        ComPtr<ID3DBlob> blob;
        Check(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr),
              "SerializeRasterRootSignature (3D)");
        Check(g.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)),
              "CreateRasterRootSignature (3D)");

        const D3D12_INPUT_ELEMENT_DESC attributes[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"COLOR",    0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        };
        static_assert(sizeof(MeshVertex) == 36, "3D input layout");
        const auto makePso = [&](const char* vsName, const char* psName, bool depthEnabled) {
            const auto shaderPath = ExeDir() / "shaders";
            const auto vs = ReadBinary(shaderPath / vsName), ps = ReadBinary(shaderPath / psName);
            D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
            pso.pRootSignature = root.Get();
            pso.VS = {vs.data(), vs.size()};
            pso.PS = {ps.data(), ps.size()};
            pso.BlendState.RenderTarget[0] = {
                FALSE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
                D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP,
                static_cast<UINT8>(D3D12_COLOR_WRITE_ENABLE_RED)
            };
            pso.SampleMask = UINT_MAX;
            pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            pso.RasterizerState.DepthClipEnable = TRUE;
            pso.DepthStencilState.DepthEnable = depthEnabled;
            pso.DepthStencilState.DepthWriteMask = depthEnabled ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
            pso.DepthStencilState.DepthFunc = depthEnabled ? D3D12_COMPARISON_FUNC_LESS : D3D12_COMPARISON_FUNC_ALWAYS;
            const D3D12_DEPTH_STENCILOP_DESC noStencil = {
                D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS
            };
            pso.DepthStencilState.FrontFace = pso.DepthStencilState.BackFace = noStencil;
            if (depthEnabled) pso.InputLayout = {attributes, static_cast<UINT>(sizeof(attributes) / sizeof(*attributes))};
            pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            pso.NumRenderTargets = 1;
            pso.RTVFormats[0] = kNightTextureFormat;
            pso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
            pso.SampleDesc.Count = 1;
            ComPtr<ID3D12PipelineState> result;
            Check(g.device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&result)), "CreateGraphicsPipelineState (3D)");
            return result;
        };
        sky = makePso("rdna2_3d_sky_vs.cso", "rdna2_3d_sky_ps.cso", false);
        mesh = makePso("rdna2_3d_mesh_vs.cso", "rdna2_3d_mesh_ps.cso", true);

        rtvHeap = Heap(g, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        dsvHeap = Heap(g, D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        g.device->CreateRenderTargetView(target, nullptr, rtvHeap->GetCPUDescriptorHandleForHeapStart());

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = desc.Format;
        clear.DepthStencil.Depth = 1.0f;
        Check(g.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                  D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, IID_PPV_ARGS(&depth)), "CreateDepthTexture (3D)");
        g.device->CreateDepthStencilView(depth.Get(), nullptr, dsvHeap->GetCPUDescriptorHandleForHeapStart());

        const auto data = MakeScrapyard(travel);
        vertexCount = static_cast<UINT>(data.vertices.size());
        const UINT bytes = vertexCount * static_cast<UINT>(sizeof(MeshVertex));
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Check(g.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                  D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&vertices)), "CreateVertexBuffer (3D)");
        void* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        Check(vertices->Map(0, &noRead, &mapped), "MapVertexBuffer (3D)");
        std::memcpy(mapped, data.vertices.data(), bytes);
        const D3D12_RANGE written{0, bytes};
        vertices->Unmap(0, &written);
        view = {vertices->GetGPUVirtualAddress(), bytes, static_cast<UINT>(sizeof(MeshVertex))};
    }

    void Draw(Gpu& g, UINT width, UINT height) const {
        const D3D12_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
        const D3D12_RECT rect{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        g.list->RSSetViewports(1, &viewport);
        g.list->RSSetScissorRects(1, &rect);
        const auto rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
        const auto dsv = dsvHeap->GetCPUDescriptorHandleForHeapStart();
        g.list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
        g.list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        g.list->SetGraphicsRootSignature(root.Get());
        const UINT dims[] = {width, height};
        g.list->SetGraphicsRoot32BitConstants(0, 2, dims, 0);
        g.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g.list->SetPipelineState(sky.Get());
        g.list->DrawInstanced(3, 1, 0, 0);
        g.list->SetPipelineState(mesh.Get());
        g.list->IASetVertexBuffers(0, 1, &view);
        g.list->DrawInstanced(vertexCount, 1, 0, 0);
        g.list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    }
};
