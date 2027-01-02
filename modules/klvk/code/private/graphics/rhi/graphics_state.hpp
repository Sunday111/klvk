#pragma once

#include "klvk/application.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/graphics.hpp"
#if KLVK_ENABLE_OPENGL
#include "klvk/opengl/loader.hpp"
#endif
#if KLVK_ENABLE_VULKAN
#include "klvk/rhi/vulkan.hpp"
#include "klvk/vulkan/descriptor_sets.hpp"
#include "klvk/vulkan/gpu_buffer.hpp"
#include "klvk/vulkan/offscreen_render_target.hpp"
#include "klvk/vulkan/texture.hpp"
#endif

namespace klvk::rhi
{
#if KLVK_ENABLE_VULKAN
inline vk::Format TargetFormat(Target target)
{
    return target == Target::RGBA32Float ? vk::Format::eR32G32B32A32Sfloat : vk::Format::eR8G8B8A8Unorm;
}
DescriptorSets Samplers(DeviceContext&, u32 count);
#endif

struct Buffer::State
{
    Application* owner{};
    size_t size{};
    BufferUsage usage{};
#if KLVK_ENABLE_VULKAN
    GpuBuffer buffer;
#endif
#if KLVK_ENABLE_OPENGL
    GLuint name{};
    ~State()
    {
        if (name) gl::DeleteBuffers(1, &name);
    }
#endif
};

struct Texture::State
{
    Application* owner{};
    State();
    u64 id;
    edt::Vec2<u32> size{};
#if KLVK_ENABLE_OPENGL
    GLuint name{}, fbo{}, depth{};
#endif
    Target format = Target::Display;
    bool initialized{}, grayscale{};
#if KLVK_ENABLE_VULKAN
    std::unique_ptr<klvk::Texture> texture;
    std::unique_ptr<OffscreenRenderTarget> target;
    vk::UniqueSampler sampler;
    DescriptorSets descriptors;
    [[nodiscard]] vk::ImageView View() const { return target ? target->GetImageView(0) : texture->GetView(); }
    [[nodiscard]] vk::Sampler Sampler() const { return target ? sampler.get() : texture->GetSampler(); }
    void Bind(DeviceContext& device)
    {
        descriptors = Samplers(device, 1);
        descriptors.WriteImage(0, 0, View(), Sampler());
    }
#endif
#if KLVK_ENABLE_OPENGL
    ~State()
    {
        if (depth) gl::DeleteTextures(1, &depth);
        if (fbo) gl::DeleteFramebuffers(1, &fbo);
        if (name) gl::DeleteTextures(1, &name);
    }
#endif
};

struct Pipeline::State
{
    Application* owner{};
    PipelineDesc desc;
    bool has_depth{}, has_stencil{};
#if KLVK_ENABLE_OPENGL
    GLuint program{}, vao{}, constants{};
    GLenum mode{};
#endif
#if KLVK_ENABLE_VULKAN
    PipelineLayout layout;
    vk::UniquePipeline pipeline;
#endif
    std::vector<std::shared_ptr<Texture::State>> textures;
#if KLVK_ENABLE_VULKAN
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
#endif
#if KLVK_ENABLE_OPENGL
    ~State()
    {
        if (constants) gl::DeleteBuffers(1, &constants);
        if (vao) gl::DeleteVertexArrays(1, &vao);
        if (program) gl::DeleteProgram(program);
    }
    void BuildGL();
#endif
#if KLVK_ENABLE_VULKAN
    void BuildVulkan();
#endif
};

struct Graphics::State
{
    explicit State(Application& application) : app(application) {}
    Application& app;
    std::shared_ptr<Pipeline::State> pipeline;
    std::shared_ptr<Texture::State> target;
    Target pass = Target::Display;
#if KLVK_ENABLE_OPENGL
    struct GlPass
    {
        static constexpr std::array<GLenum, 6>
            toggles{GL_SCISSOR_TEST, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_BLEND, GL_PROGRAM_POINT_SIZE};
        std::array<GLint, toggles.size()> enabled{};
        GLint previous_fbo{}, clip_origin{}, clip_depth{}, depth_mask{}, depth_func{}, front_face{}, cull_face{};
        GLint program{}, vao{}, uniform{}, constants{};
        GLint64 offset{}, length{};
        GLint src_rgb{}, dst_rgb{}, src_alpha{}, dst_alpha{}, rgb_op{}, alpha_op{};
        std::array<GLint, 2> polygon{};
        std::array<GLint, 4> scissor{}, color_mask{};
        std::array<float, 4> viewport{}, clear_color{};
        float clear_depth{};
        struct Unit
        {
            GLint texture{}, sampler{};
        };
        std::vector<Unit> units;
        void Save();
        void SaveUnit(u32 index);
        void Restore() const;
    } gl_pass;
#endif
#if KLVK_ENABLE_VULKAN
    // A slot is recycled only after the application's fence for it has signalled.
    struct Frame
    {
        u64 id = ~u64{};
        std::vector<std::shared_ptr<GpuBuffer>> staging;
        size_t next_staging = 0;
    };
    std::array<Frame, Application::kFramesInFlight> frames;
#endif
    void PrepareDraw();
};
}  // namespace klvk::rhi
