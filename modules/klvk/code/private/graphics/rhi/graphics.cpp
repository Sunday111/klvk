#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "graphics_state.hpp"
#if KLVK_ENABLE_VULKAN
#include "klvk/vulkan/device_context.hpp"
#endif
#include "klvk/window.hpp"

namespace klvk::rhi
{
Graphics::Graphics(Application& app) : state_(std::make_unique<State>(app)) {}
Graphics::~Graphics() = default;
void Graphics::WaitIdle() noexcept
{
#if KLVK_ENABLE_OPENGL
    if (state_->app.IsOpenGL())
    {
        gl::Finish();
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    state_->app.Vulkan().GetDeviceContext().WaitIdleNoexcept();
#endif
}

Application& Graphics::GetApplication() const
{
    return state_->app;
}

void Graphics::SetViewport(edt::Vec2f origin, edt::Vec2f extent)
{
    state_->app.CheckDrawAccess(*this);
    auto& app = state_->app;
    // Validate before conversion. Non-finite or out-of-range values have no
    // defined floating-to-integer conversion, and negative offsets are invalid in Vulkan.
    constexpr auto max_coordinate = static_cast<float>(INT32_MAX);
    if (!(origin.x() >= 0 && origin.y() >= 0 && extent.x() > 0 && extent.y() > 0 &&
          origin.x() + extent.x() < max_coordinate && origin.y() + extent.y() < max_coordinate))
    {
        throw std::invalid_argument("Invalid viewport rectangle");
    }
    // Include only pixel centres in the half-open viewport. Round both edges independently.
    const auto edge = [](float coordinate)
    {
        return static_cast<i32>(std::ceil(coordinate - .5f));
    };
    const auto x = edge(origin.x()), y = edge(origin.y());
    const auto w = static_cast<u32>(edge(origin.x() + extent.x()) - x);
    const auto h = static_cast<u32>(edge(origin.y() + extent.y()) - y);
#if KLVK_ENABLE_OPENGL
    if (app.IsOpenGL())
    {
        const auto height = static_cast<i32>(app.GetWindow().GetHeight());
        const auto bottom = state_->target ? y : height - static_cast<i32>(h) - y;
        const float gl_y = state_->target ? origin.y() : static_cast<float>(height) - (origin.y() + extent.y());
        gl::ViewportIndexedf(0, origin.x(), gl_y, extent.x(), extent.y());
        gl::Enablei(GL_SCISSOR_TEST, 0);
        gl::ScissorIndexed(0, x, bottom, static_cast<GLsizei>(w), static_cast<GLsizei>(h));
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    auto cmd = app.Vulkan().GetCurrentCommandBuffer();
    cmd.setViewport(0, std::array{vk::Viewport{origin.x(), origin.y() + extent.y(), extent.x(), -extent.y(), 0, 1}});
    cmd.setScissor(0, std::array{vk::Rect2D{{x, y}, {w, h}}});
#endif
}

void Graphics::SetTexture(u32 binding, const Texture& texture)
{
    state_->app.CheckDrawAccess(*this);
    if (!state_->pipeline || !texture.state_ || texture.state_->owner != &state_->app ||
        texture.state_ == state_->target || !texture.state_->initialized)
    {
        throw std::invalid_argument("Invalid sampled texture");
    }
    auto& p = *state_->pipeline;
    auto& slot = p.textures.at(binding);
    if (slot != texture.state_)
    {
        slot = texture.state_;
#if KLVK_ENABLE_VULKAN
        p.group.reset();
#endif
    }
}
#if KLVK_ENABLE_VULKAN
void SetVulkanVertexBuffer(Graphics& gpu, u32 binding, vk::Buffer handle)
{
    auto& app = gpu.GetApplication();
    if (app.IsOpenGL() || !handle) throw std::invalid_argument("Expected a Vulkan vertex buffer");
    app.Vulkan().GetCurrentCommandBuffer().bindVertexBuffers(
        binding,
        std::array{handle},
        std::array<vk::DeviceSize, 1>{});
}
#endif
void Graphics::SetVertexBuffer(u32 binding, const Buffer& buffer)
{
    state_->app.CheckDrawAccess(*this);
    if (!buffer.state_ || buffer.state_->owner != &state_->app || buffer.state_->usage == BufferUsage::Index)
    {
        throw std::invalid_argument("Invalid vertex buffer");
    }
    if (!state_->pipeline) throw std::logic_error("Set pipeline before vertex buffer");
    auto& p = *state_->pipeline;
    auto it = std::ranges::find(p.desc.bindings, binding, &VertexBinding::binding);
    if (it == p.desc.bindings.end()) throw std::invalid_argument("Unknown vertex buffer binding");
    state_->app.RetainForFrame(buffer.state_);
#if KLVK_ENABLE_OPENGL
    if (state_->app.IsOpenGL())
    {
        gl::VertexArrayVertexBuffer(p.vao, binding, buffer.state_->name, 0, static_cast<GLsizei>(it->stride));
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    SetVulkanVertexBuffer(*this, binding, buffer.state_->buffer.GetHandle());
#endif
}
void Graphics::SetIndexBuffer(const Buffer& buffer)
{
    state_->app.CheckDrawAccess(*this);
    if (!buffer.state_ || buffer.state_->owner != &state_->app || buffer.state_->usage != BufferUsage::Index)
    {
        throw std::invalid_argument("Invalid index buffer");
    }
    if (!state_->pipeline) throw std::logic_error("Set pipeline before index buffer");
    state_->app.RetainForFrame(buffer.state_);
#if KLVK_ENABLE_OPENGL
    if (state_->app.IsOpenGL())
    {
        gl::VertexArrayElementBuffer(state_->pipeline->vao, buffer.state_->name);
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    state_->app.Vulkan().GetCurrentCommandBuffer().bindIndexBuffer(
        buffer.state_->buffer.GetHandle(),
        0,
        vk::IndexType::eUint32);
#endif
}

#if KLVK_ENABLE_VULKAN
std::shared_ptr<DescriptorSets> Pipeline::State::ResolveGroup()
{
    for (const auto& cached : groups)
    {
        if (std::ranges::equal(cached.ids, textures, {}, std::identity{}, &Texture::State::id))
        {
            return cached.descriptors;
        }
    }
    auto sets = std::make_shared<DescriptorSets>(Samplers(owner->Vulkan().GetDeviceContext(), desc.textures));
    for (u32 i = 0; i < desc.textures; ++i) sets->WriteImage(0, i, textures[i]->View(), textures[i]->Sampler());
    constexpr size_t capacity = 8;
    if (groups.size() < capacity) groups.emplace_back();
    auto& entry = groups[next_group];
    next_group = (next_group + 1) % capacity;
    entry.ids.resize(desc.textures);
    std::ranges::transform(textures, entry.ids.begin(), &Texture::State::id);
    entry.descriptors = sets;
    return sets;
}
#endif

void Graphics::State::PrepareDraw()
{
    if (!pipeline) throw std::logic_error("No pipeline bound");
    auto& p = *pipeline;
    if (!p.desc.textures) return;
    for (u32 i = 0; i < p.desc.textures; ++i)
    {
        auto& t = p.textures[i];
        if (!t || t == target) throw std::logic_error("Missing texture or render target feedback");
        app.RetainForFrame(t);
#if KLVK_ENABLE_OPENGL
        if (app.IsOpenGL())
        {
            if (target) gl_pass.SaveUnit(i);
            gl::BindTextureUnit(i, t->name);
            gl::BindSampler(i, 0);
            continue;
        }
#endif
    }
#if KLVK_ENABLE_VULKAN
    if (app.IsOpenGL()) return;
    if (p.desc.textures > 1)
    {
        if (!p.group) p.group = p.ResolveGroup();
        app.RetainForFrame(p.group);
    }
    auto descriptor = p.group ? p.group->Get(0) : p.textures.front()->descriptors.Get(0);
    app.Vulkan().GetCurrentCommandBuffer().bindDescriptorSets(
        vk::PipelineBindPoint::eGraphics,
        p.layout.GetHandle(),
        0,
        std::array{descriptor},
        {});
#endif
}
void Graphics::Draw(u32 vertices, u32 instances, u32 first_instance)
{
    state_->app.CheckDrawAccess(*this);
    state_->PrepareDraw();
#if KLVK_ENABLE_OPENGL
    if (state_->app.IsOpenGL())
    {
        gl::DrawArraysInstancedBaseInstance(
            state_->pipeline->mode,
            0,
            static_cast<GLsizei>(vertices),
            static_cast<GLsizei>(instances),
            first_instance);
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    state_->app.Vulkan().GetCurrentCommandBuffer().draw(vertices, instances, 0, first_instance);
#endif
}
void Graphics::DrawIndexed(u32 indices, u32 instances, u32 first_instance)
{
    state_->app.CheckDrawAccess(*this);
    state_->PrepareDraw();
#if KLVK_ENABLE_OPENGL
    if (state_->app.IsOpenGL())
    {
        gl::DrawElementsInstancedBaseInstance(
            state_->pipeline->mode,
            static_cast<GLsizei>(indices),
            GL_UNSIGNED_INT,
            nullptr,
            static_cast<GLsizei>(instances),
            first_instance);
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    state_->app.Vulkan().GetCurrentCommandBuffer().drawIndexed(indices, instances, 0, 0, first_instance);
#endif
}

}  // namespace klvk::rhi
