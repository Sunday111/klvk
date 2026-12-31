#pragma once

#include "klvk/application.hpp"
#include "klvk/opengl/loader.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/rhi/vulkan.hpp"
#include "klvk/vulkan/descriptor_sets.hpp"
#include "klvk/vulkan/gpu_buffer.hpp"
#include "klvk/vulkan/offscreen_render_target.hpp"
#include "klvk/vulkan/texture.hpp"

namespace klvk::rhi
{
inline vk::Format TargetFormat(Target target)
{
    return target == Target::RGBA32Float ? vk::Format::eR32G32B32A32Sfloat : vk::Format::eR8G8B8A8Unorm;
}
DescriptorSets Samplers(DeviceContext&, u32 count);

struct Buffer::State
{
    Application* owner{};
    size_t size{};
    BufferUsage usage{};
    GpuBuffer buffer;
    GLuint name{};
    ~State()
    {
        if (name) gl::DeleteBuffers(1, &name);
    }
};

struct Texture::State
{
    Application* owner{};
    State();
    u64 id;
    edt::Vec2<u32> size{};
    GLuint name{}, fbo{};
    Target format = Target::Display;
    bool initialized{}, grayscale{};
    std::unique_ptr<klvk::Texture> texture;
    std::unique_ptr<OffscreenRenderTarget> target;
    vk::UniqueSampler sampler;
    DescriptorSets descriptors;
    vk::ImageView View() const { return target ? target->GetImageView(0) : texture->GetView(); }
    vk::Sampler Sampler() const { return target ? sampler.get() : texture->GetSampler(); }
    void Bind(DeviceContext& device)
    {
        descriptors = Samplers(device, 1);
        descriptors.WriteImage(0, 0, View(), Sampler());
    }
    ~State()
    {
        if (fbo) gl::DeleteFramebuffers(1, &fbo);
        if (name) gl::DeleteTextures(1, &name);
    }
};

struct Pipeline::State
{
    Application* owner{};
    PipelineDesc desc;
    bool has_depth{}, has_stencil{};
    GLuint program{}, vao{}, constants{};
    GLenum mode{};
    PipelineLayout layout;
    vk::UniquePipeline pipeline;
    std::vector<std::shared_ptr<Texture::State>> textures;
    // Cache immutable sets using IDs, so recycling a texture address cannot select a stale binding.
    struct TextureGroup
    {
        std::vector<u64> ids;
        std::shared_ptr<DescriptorSets> descriptors;
    };
    std::vector<TextureGroup> groups;
    size_t next_group{};
    std::shared_ptr<DescriptorSets> group;
    std::shared_ptr<DescriptorSets> ResolveGroup();
    ~State()
    {
        if (constants) gl::DeleteBuffers(1, &constants);
        if (vao) gl::DeleteVertexArrays(1, &vao);
        if (program) gl::DeleteProgram(program);
    }
    void BuildGL();
    void BuildVulkan();
};

struct Graphics::State
{
    explicit State(Application& application) : app(application) {}
    Application& app;
    std::shared_ptr<Pipeline::State> pipeline;
    std::shared_ptr<Texture::State> target;
    GLint previous_fbo{};
    // A slot is recycled only after the application's fence for it has signalled.
    struct Frame
    {
        u64 id = ~u64{};
        std::vector<std::shared_ptr<GpuBuffer>> staging;
        size_t next_staging = 0;
    };
    std::array<Frame, Application::kFramesInFlight> frames;
    void PrepareDraw();
};
}  // namespace klvk::rhi
