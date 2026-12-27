#pragma once
#include "graphics/rhi/Device.h"
#include <limits>
#include <unordered_map>
#include <vector>

namespace rhi {
// The simulation still submits render tasks. Retain only the scratch memory the
// CPU writes through mapped resources. Never manufacture a successful readback.
class HeadlessDevice final : public Device {
    struct Memory {
        uint32 stride {};
        uint32 rows {};
        std::vector<uint8> bytes;
    };
    std::unordered_map<uint32, Memory> memory;
    uint32 serial = 1;
    Backend api;
public:
    explicit HeadlessDevice(Backend backend) : api(backend) {}
    bool Init(const WindowHandles&) override { return true; }
    void Shutdown() override { memory.clear(); }
    Backend GetBackend() const override { return api; }
    NativeHandles GetNativeHandles() const override { return {}; }
    Buffer CreateBuffer(const BufferDesc& desc, const void*) override {
        memory.emplace(++serial, Memory{desc.mSize, 1, {}});
        return {serial};
    }
    void* MapBuffer(Buffer buffer, uint32 offset, uint32 size, MapMode) override {
        auto& m = memory.at(buffer.mId);
        if (offset > m.stride || size > m.stride-offset) return nullptr;
        m.bytes.resize(m.stride);
        return m.bytes.data()+offset;
    }
    void UnmapBuffer(Buffer) override {}
    void DestroyBuffer(Buffer buffer) override { memory.erase(buffer.mId); }
    Texture CreateTexture(const TextureDesc& desc) override {
        const auto bytes = FormatBytes(desc.mFormat);
        if (!bytes || desc.mWidth > std::numeric_limits<uint32>::max()/bytes) return {};
        memory.emplace(++serial, Memory{desc.mWidth*bytes,desc.mHeight,{}});
        return {serial};
    }
    bool MapTexture(Texture texture, MappedData* mapped) override {
        auto& m = memory.at(texture.mId);
        if (!m.stride || m.rows > std::numeric_limits<size_t>::max()/m.stride) return false;
        m.bytes.resize(static_cast<size_t>(m.stride)*m.rows);
        *mapped = {m.bytes.data(), m.stride};
        return true;
    }
    void UnmapTexture(Texture) override {}
    void DestroyTexture(Texture texture) override { memory.erase(texture.mId); }
    Sampler CreateSampler(const SamplerDesc&) override { return {++serial}; }
    Program CreateProgram(ProgramId) override { return {++serial}; }
    Program CreateSceneProgram(const SceneShaderKey&) override { return {++serial}; }
    Pipeline CreatePipeline(const PipelineDesc&) override { return {++serial}; }
    Texture CreateSrgbView(Texture) override { return {}; }
    void UpdateTexture(Texture, const void*, uint32) override {}
    void UpdateTextureRegion(Texture, uint32, uint32, uint32, uint32, const void*, uint32) override {}
    void GenerateMips(Texture) override {}
    void CopyTexture(Texture,Texture) override {}
    bool MapReadback(Texture,MappedData*) override { return false; }
    void UnmapReadback(Texture) override {}
    RenderTarget CreateRenderTarget(const RenderTargetDesc&) override { return {++serial}; }
    void DestroyRenderTarget(RenderTarget) override {}
    RenderTarget GetWindowTarget() const override { return {1}; }
    bool ResizeBackBuffer(uint32,uint32) override { return true; }
    void BeginPass(RenderTarget,const PassActions&) override {}
    void EndPass() override {}
    void SetPassStore(StoreAction,StoreAction) override {}
    void ClearColor(const float*) override {}
    void ClearColorTarget(uint32,const float*) override {}
    void ClearDepth(float) override {}
    void SetViewport(const Viewport&) override {}
    void SetPipeline(Pipeline) override {}
    void SetVertexBuffer(Buffer,uint32) override {}
    void SetIndexBuffer(Buffer) override {}
    void SetConstantBuffer(uint32,uint32,Buffer,uint32,uint32) override {}
    void SetTextures(uint32,uint32,const Texture*) override {}
    void SetSamplers(uint32,uint32,const Sampler*) override {}
    void Draw(uint32,uint32) override {}
    void DrawIndexed(uint32,uint32,int32,uint32) override {}
    void Present(bool) override {}
    void InvalidateState() override {}
};
} // namespace rhi
