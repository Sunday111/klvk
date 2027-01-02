#include <algorithm>
#include <stdexcept>

#include "graphics_state.hpp"
#if KLVK_ENABLE_OPENGL
#include "graphics/opengl/context.hpp"
#endif
#if KLVK_ENABLE_VULKAN
#include "klvk/vulkan/depth_stencil_format.hpp"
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
    const bool depth = target == Target::RGBA8Depth;
    if (depth && !app.GetResolution().Enabled(Feature::Depth))
    {
        throw std::invalid_argument("Depth is disabled or unsupported");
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
        if (depth)
        {
            gl::CreateTextures(GL_TEXTURE_2D, 1, &t.depth);
            gl::TextureStorage2D(
                t.depth,
                1,
                GL_DEPTH_COMPONENT32F,
                static_cast<GLsizei>(size.x()),
                static_cast<GLsizei>(size.y()));
            gl::NamedFramebufferTexture(t.fbo, GL_DEPTH_ATTACHMENT, t.depth, 0);
        }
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
        vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferSrc,
        TargetFormat(target),
        depth ? OffscreenRenderTarget::Attachments::ColorDepthStencil : OffscreenRenderTarget::Attachments::ColorOnly);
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
#if KLVK_ENABLE_OPENGL
void Graphics::State::GlPass::SaveUnit(u32 index)
{
    if (index < units.size()) return;
    auto& unit = units.emplace_back();
    gl::GetIntegeri_v(GL_TEXTURE_BINDING_2D, index, &unit.texture);
    gl::GetIntegeri_v(GL_SAMPLER_BINDING, index, &unit.sampler);
}
void Graphics::State::GlPass::Save()
{
    units.clear();
    SaveUnit(0);
    for (size_t i = 0; i < toggles.size(); ++i) gl::GetIntegerv(toggles[i], &enabled[i]);
    gl::GetIntegerv(GL_CURRENT_PROGRAM, &program);
    gl::GetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    gl::GetIntegerv(GL_UNIFORM_BUFFER_BINDING, &uniform);
    gl::GetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 7, &constants);
    gl::GetInteger64i_v(GL_UNIFORM_BUFFER_START, 7, &offset);
    gl::GetInteger64i_v(GL_UNIFORM_BUFFER_SIZE, 7, &length);
    gl::GetIntegerv(GL_DEPTH_FUNC, &depth_func);
    gl::GetIntegerv(GL_FRONT_FACE, &front_face);
    gl::GetIntegerv(GL_CULL_FACE_MODE, &cull_face);
    gl::GetIntegerv(GL_POLYGON_MODE, polygon.data());
    gl::GetIntegerv(GL_BLEND_SRC_RGB, &src_rgb);
    gl::GetIntegerv(GL_BLEND_DST_RGB, &dst_rgb);
    gl::GetIntegerv(GL_BLEND_SRC_ALPHA, &src_alpha);
    gl::GetIntegerv(GL_BLEND_DST_ALPHA, &dst_alpha);
    gl::GetIntegerv(GL_BLEND_EQUATION_RGB, &rgb_op);
    gl::GetIntegerv(GL_BLEND_EQUATION_ALPHA, &alpha_op);
    gl::GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous_fbo);
    gl::GetFloatv(GL_VIEWPORT, viewport.data());
    gl::GetIntegerv(GL_SCISSOR_BOX, scissor.data());

    gl::GetIntegerv(GL_CLIP_ORIGIN, &clip_origin);
    gl::GetIntegerv(GL_CLIP_DEPTH_MODE, &clip_depth);
    gl::GetIntegerv(GL_COLOR_WRITEMASK, color_mask.data());
    gl::GetIntegerv(GL_DEPTH_WRITEMASK, &depth_mask);
    gl::GetFloatv(GL_COLOR_CLEAR_VALUE, clear_color.data());
    gl::GetFloatv(GL_DEPTH_CLEAR_VALUE, &clear_depth);
}
void Graphics::State::GlPass::Restore() const
{
    for (size_t i = 0; i < toggles.size(); ++i)
    {
        if (toggles[i] == GL_BLEND || toggles[i] == GL_SCISSOR_TEST)
        {
            (enabled[i] ? gl::Enablei : gl::Disablei)(toggles[i], 0);
        }
        else
        {
            (enabled[i] ? gl::Enable : gl::Disable)(toggles[i]);
        }
    }
    GLint active{};
    gl::GetIntegerv(GL_ACTIVE_TEXTURE, &active);
    for (u32 i = 0; i < units.size(); ++i)
    {
        gl::ActiveTexture(GL_TEXTURE0 + i);
        gl::BindTexture(GL_TEXTURE_2D, static_cast<GLuint>(units[i].texture));
        gl::BindSampler(i, static_cast<GLuint>(units[i].sampler));
    }
    gl::ActiveTexture(static_cast<GLenum>(active));
    if (constants && length > 0)
    {
        gl::BindBufferRange(
            GL_UNIFORM_BUFFER,
            7,
            static_cast<GLuint>(constants),
            static_cast<GLintptr>(offset),
            static_cast<GLsizeiptr>(length));
    }
    else
    {
        gl::BindBufferBase(GL_UNIFORM_BUFFER, 7, static_cast<GLuint>(constants));
    }
    gl::BindBuffer(GL_UNIFORM_BUFFER, static_cast<GLuint>(uniform));
    gl::BindVertexArray(static_cast<GLuint>(vao));
    gl::UseProgram(static_cast<GLuint>(program));
    gl::DepthFunc(static_cast<GLenum>(depth_func));
    gl::FrontFace(static_cast<GLenum>(front_face));
    gl::CullFace(static_cast<GLenum>(cull_face));
    gl::PolygonMode(GL_FRONT_AND_BACK, static_cast<GLenum>(polygon[0]));
    gl::BlendEquationSeparatei(0, static_cast<GLenum>(rgb_op), static_cast<GLenum>(alpha_op));
    gl::BlendFuncSeparatei(
        0,
        static_cast<GLenum>(src_rgb),
        static_cast<GLenum>(dst_rgb),
        static_cast<GLenum>(src_alpha),
        static_cast<GLenum>(dst_alpha));
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(previous_fbo));
    gl::ClipControl(static_cast<GLenum>(clip_origin), static_cast<GLenum>(clip_depth));

    const auto& v = viewport;
    gl::ViewportIndexedf(0, v[0], v[1], v[2], v[3]);
    const auto& s = scissor;
    gl::ScissorIndexed(0, s[0], s[1], s[2], s[3]);
    const auto& m = color_mask;
    gl::ColorMaski(0, m[0] != 0, m[1] != 0, m[2] != 0, m[3] != 0);
    gl::DepthMask(depth_mask != 0);
    const auto& c = clear_color;
    gl::ClearColor(c[0], c[1], c[2], c[3]);
    gl::ClearDepth(static_cast<double>(clear_depth));
}
#endif
void Graphics::BeginTarget(const Texture& texture, std::array<float, 4> clear, bool preserve)
{
    auto& app = state_->app;
    if (state_->target || !texture.state_ || texture.state_->owner != &app || texture.state_->format == Target::Display)
    {
        throw std::logic_error("Invalid or nested render target");
    }
    app.CheckTargetAccess();
    app.RetainForFrame(texture.state_);
#if KLVK_ENABLE_OPENGL
    if (app.IsOpenGL())
    {
        if (state_->pipeline) app.RetainForFrame(state_->pipeline);
        state_->gl_pass.Save();
    }
#endif
    state_->pipeline.reset();
    state_->target = texture.state_;
    auto& t = *state_->target;
    const auto load = preserve && t.initialized;
    const bool depth = t.format == Target::RGBA8Depth && !load;
    state_->pass = t.format == Target::RGBA8Depth && load ? Target::RGBA8 : t.format;
    app.SetTargetOwner(this, state_->pass == Target::RGBA8 ? &t : nullptr);
#if KLVK_ENABLE_OPENGL
    if (app.IsOpenGL())
    {
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, t.fbo);
        if (depth)
        {
            gl::DepthMask(GL_TRUE);
            gl::ClearDepth(1.0);
        }
        // Match the top-left storage convention of uploaded textures.
        gl::ClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE);
        gl::Disablei(GL_SCISSOR_TEST, 0);
        gl::ColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        if (!load)
        {
            gl::ClearColor(clear[0], clear[1], clear[2], clear[3]);
            gl::Clear(depth ? GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT : GL_COLOR_BUFFER_BIT);
        }
    }
#endif
#if KLVK_ENABLE_VULKAN
    if (!app.IsOpenGL())
    {
        auto cmd = app.Vulkan().GetCurrentCommandBuffer();
        TransitionTarget(cmd, t.target->GetImage(0), true, t.initialized);
        auto attachment = vk::RenderingAttachmentInfo{}
                              .setImageView(t.View())
                              .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
                              .setLoadOp(load ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eClear)
                              .setStoreOp(vk::AttachmentStoreOp::eStore)
                              .setClearValue(vk::ClearValue{vk::ClearColorValue{clear}});
        vk::RenderingAttachmentInfo depth_attachment;
        if (depth)
        {
            using S = vk::PipelineStageFlagBits2;
            using A = vk::AccessFlagBits2;
            const auto stages = S::eEarlyFragmentTests | S::eLateFragmentTests;
            const auto barrier =
                vk::ImageMemoryBarrier2{}
                    .setImage(t.target->GetDepthImage(0))
                    .setSubresourceRange({DepthStencilAspectMask(t.target->GetDepthStencilFormat()), 0, 1, 0, 1})
                    .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
                    .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
                    .setOldLayout(vk::ImageLayout::eUndefined)
                    .setNewLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
                    .setSrcStageMask(stages)
                    .setDstStageMask(stages)
                    .setSrcAccessMask(A::eDepthStencilAttachmentWrite)
                    .setDstAccessMask(A::eDepthStencilAttachmentRead | A::eDepthStencilAttachmentWrite);
            cmd.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
            depth_attachment.setImageView(t.target->GetDepthImageView(0))
                .setImageLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
                .setLoadOp(vk::AttachmentLoadOp::eClear)
                .setStoreOp(vk::AttachmentStoreOp::eDontCare)
                .setClearValue(vk::ClearValue{vk::ClearDepthStencilValue{1.f, 0}});
        }
        cmd.beginRendering(
            vk::RenderingInfo{}
                .setPDepthAttachment(depth ? &depth_attachment : nullptr)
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
        state_->gl_pass.Restore();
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
    app.SetTargetOwner(nullptr);
    t.initialized = true;
    state_->pipeline.reset();
    state_->target.reset();
    state_->pass = Target::Display;
}

void Graphics::CaptureTarget(const Texture& texture, std::function<void(Capture)> receive)
{
    auto& app = state_->app;
    app.CheckTargetAccess();
    const auto& t = texture.state_;
    if (!receive || state_->target || !t || t->owner != &app || !t->initialized ||
        (t->format != Target::RGBA8 && t->format != Target::RGBA8Depth))
    {
        throw std::invalid_argument("Capture requires a finished RGBA8 target");
    }
    const size_t bytes = static_cast<size_t>(t->size.x()) * t->size.y() * 4;
    Capture output{.frame = app.GetFrameId() + 1, .size = t->size, .rgba = std::vector<u8>(bytes)};
    app.RetainForFrame(t);
#if KLVK_ENABLE_OPENGL
    if (app.IsOpenGL())
    {
        gl::ReadRgba(t->fbo, t->size, std::as_writable_bytes(std::span{output.rgba}));
        app.AfterFrame([receive = std::move(receive), output = std::move(output)]() mutable
                       { receive(std::move(output)); });
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    auto cmd = app.Vulkan().GetCurrentCommandBuffer();
    auto buffer = std::make_shared<GpuBuffer>(
        app.Vulkan().GetDeviceContext(),
        vk::BufferUsageFlagBits::eTransferDst,
        bytes,
        GpuBufferHostAccess::Random);
    const auto image = t->target->GetImage(0);
    using S = vk::PipelineStageFlagBits2;
    using A = vk::AccessFlagBits2;
    using L = vk::ImageLayout;
    auto barrier = vk::ImageMemoryBarrier2{}
                       .setImage(image)
                       .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1})
                       .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
                       .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
                       .setOldLayout(L::eShaderReadOnlyOptimal)
                       .setNewLayout(L::eTransferSrcOptimal)
                       .setSrcStageMask(S::eFragmentShader | S::eColorAttachmentOutput)
                       .setSrcAccessMask(A::eShaderSampledRead | A::eColorAttachmentWrite)
                       .setDstStageMask(S::eCopy)
                       .setDstAccessMask(A::eTransferRead);
    cmd.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
    const auto copy = vk::BufferImageCopy{}
                          .setImageSubresource({vk::ImageAspectFlagBits::eColor, 0, 0, 1})
                          .setImageExtent({t->size.x(), t->size.y(), 1});
    cmd.copyImageToBuffer(image, L::eTransferSrcOptimal, buffer->GetHandle(), copy);
    barrier.setOldLayout(L::eTransferSrcOptimal)
        .setNewLayout(L::eShaderReadOnlyOptimal)
        .setSrcStageMask(S::eCopy)
        .setSrcAccessMask(A::eTransferRead)
        .setDstStageMask(S::eFragmentShader | S::eColorAttachmentOutput)
        .setDstAccessMask(A::eShaderSampledRead | A::eColorAttachmentWrite);
    cmd.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
    const auto host = vk::MemoryBarrier2{}
                          .setSrcStageMask(S::eCopy)
                          .setSrcAccessMask(A::eTransferWrite)
                          .setDstStageMask(S::eHost)
                          .setDstAccessMask(A::eHostRead);
    cmd.pipelineBarrier2(vk::DependencyInfo{}.setMemoryBarriers(host));
    app.AfterFrame(
        [buffer, receive = std::move(receive), output = std::move(output)]() mutable
        {
            buffer->Read(std::as_writable_bytes(std::span{output.rgba}));
            receive(std::move(output));
        });
#endif
}
}  // namespace klvk::rhi
