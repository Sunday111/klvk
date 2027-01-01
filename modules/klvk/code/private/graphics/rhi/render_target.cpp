#include <algorithm>
#include <stdexcept>

#include "graphics_state.hpp"
#if KLVK_ENABLE_VULKAN
#include "klvk/vulkan/device_context.hpp"
#endif
#include "klvk/window.hpp"

namespace klvk::rhi
{
Texture Graphics::CreateTarget(edt::Vec2<u32> size, Target target)
{
    if (target == Target::Display) throw std::invalid_argument("Cannot allocate a display target");
    const bool float_target = target == Target::RGBA32Float;
    auto& app = state_->app;
    if (!size.x() || !size.y() || std::max(size.x(), size.y()) > app.GetCapabilities().limits.max_texture_size)
    {
        throw std::invalid_argument("Invalid target size");
    }
    if (float_target && !app.GetResolution().Enabled(Feature::FloatAccumulation))
    {
        throw std::invalid_argument("Float accumulation is disabled or unsupported");
    }
    Texture result;
    auto& t = *(result.state_ = std::make_shared<Texture::State>());
    t.owner = &app;
    t.size = size;
    t.format = target;
#if KLVK_ENABLE_OPENGL
    if (app.IsOpenGL())
    {
        gl::CreateTextures(GL_TEXTURE_2D, 1, &t.name);
        gl::TextureStorage2D(
            t.name,
            1,
            float_target ? GL_RGBA32F : GL_RGBA8,
            static_cast<GLsizei>(size.x()),
            static_cast<GLsizei>(size.y()));
        gl::TextureParameteri(t.name, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl::TextureParameteri(t.name, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl::TextureParameteri(t.name, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl::CreateFramebuffers(1, &t.fbo);
        gl::NamedFramebufferTexture(t.fbo, GL_COLOR_ATTACHMENT0, t.name, 0);
        if (gl::CheckNamedFramebufferStatus(t.fbo, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            throw std::runtime_error("Incomplete OpenGL render target");
        }
        return result;
    }
#endif
#if KLVK_ENABLE_VULKAN
    auto& device = app.Vulkan().GetDeviceContext();
    t.target = std::make_unique<OffscreenRenderTarget>(
        device,
        size,
        1,
        vk::ImageUsageFlagBits::eSampled,
        TargetFormat(target),
        OffscreenRenderTarget::Attachments::ColorOnly);
    t.sampler = device.GetDevice().createSamplerUnique(
        vk::SamplerCreateInfo{}
            .setMinFilter(vk::Filter::eLinear)
            .setMagFilter(vk::Filter::eLinear)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge));
    t.Bind(device);
#endif
    return result;
}

#if KLVK_ENABLE_VULKAN
namespace
{
void TransitionTarget(vk::CommandBuffer cmd, vk::Image image, bool writing, bool initialized)
{
    using L = vk::ImageLayout;
    using S = vk::PipelineStageFlagBits2;
    using A = vk::AccessFlagBits2;
    const auto access = A::eColorAttachmentWrite | A::eColorAttachmentRead;
    const auto barrier =
        vk::ImageMemoryBarrier2{}
            .setImage(image)
            .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1})
            .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setOldLayout(
                !initialized ? L::eUndefined
                : writing    ? L::eShaderReadOnlyOptimal
                             : L::eColorAttachmentOptimal)
            .setNewLayout(writing ? L::eColorAttachmentOptimal : L::eShaderReadOnlyOptimal)
            .setSrcStageMask(writing ? S::eFragmentShader | S::eColorAttachmentOutput : S::eColorAttachmentOutput)
            .setSrcAccessMask(
                !initialized ? A::eNone
                : writing    ? A::eShaderSampledRead | A::eColorAttachmentWrite
                             : A::eColorAttachmentWrite)
            .setDstStageMask(writing ? S::eColorAttachmentOutput : S::eFragmentShader)
            .setDstAccessMask(writing ? access : A::eShaderSampledRead);
    cmd.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
}
}  // namespace
#endif
void Graphics::BeginTarget(const Texture& texture, std::array<float, 4> clear, bool preserve)
{
    auto& app = state_->app;
    if (state_->target || !texture.state_ || texture.state_->owner != &app || texture.state_->format == Target::Display)
    {
        throw std::logic_error("Invalid or nested render target");
    }
    state_->pipeline.reset();
    state_->target = texture.state_;
    auto& t = *state_->target;
    const auto load = preserve && t.initialized;
#if KLVK_ENABLE_OPENGL
    if (app.IsOpenGL())
    {
        gl::GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &state_->previous_fbo);
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, t.fbo);
        // Match the top-left storage convention of uploaded textures.
        gl::ClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE);
        gl::Disable(GL_SCISSOR_TEST);
        gl::ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        if (!load)
        {
            gl::ClearColor(clear[0], clear[1], clear[2], clear[3]);
            gl::Clear(GL_COLOR_BUFFER_BIT);
        }
    }
#endif
#if KLVK_ENABLE_VULKAN
    if (!app.IsOpenGL())
    {
        state_->app.RetainForFrame(state_->target);
        auto cmd = app.Vulkan().GetCurrentCommandBuffer();
        TransitionTarget(cmd, t.target->GetImage(0), true, t.initialized);
        auto attachment = vk::RenderingAttachmentInfo{}
                              .setImageView(t.View())
                              .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
                              .setLoadOp(load ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eClear)
                              .setStoreOp(vk::AttachmentStoreOp::eStore)
                              .setClearValue(vk::ClearValue{vk::ClearColorValue{clear}});
        cmd.beginRendering(
            vk::RenderingInfo{}
                .setLayerCount(1)
                .setRenderArea({{0, 0}, t.target->GetExtent()})
                .setColorAttachments(attachment));
    }
#endif
    SetViewport({}, t.size.Cast<float>());
}

void Graphics::EndTarget()
{
    if (!state_->target) throw std::logic_error("EndTarget without BeginTarget");
    auto& t = *state_->target;
    auto& app = state_->app;
#if KLVK_ENABLE_OPENGL
    if (app.IsOpenGL())
    {
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(state_->previous_fbo));
        gl::ClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
        gl::Disable(GL_SCISSOR_TEST);
        const auto size = app.GetWindow().GetFramebufferSize();
        gl::Viewport(0, 0, static_cast<GLsizei>(size.x()), static_cast<GLsizei>(size.y()));
    }
#endif
#if KLVK_ENABLE_VULKAN
    if (!app.IsOpenGL())
    {
        auto cmd = app.Vulkan().GetCurrentCommandBuffer();
        cmd.endRendering();
        TransitionTarget(cmd, t.target->GetImage(0), false, true);
    }
#endif
    t.initialized = true;
    state_->pipeline.reset();
    state_->target.reset();
}

}  // namespace klvk::rhi
