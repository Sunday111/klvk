#pragma once
#include "klvk/opengl/loader.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/vulkan/vulkan.hpp"
namespace klvk::rhi
{
struct NativeBuffer
{
    static NativeBuffer Storage(Graphics&, const Buffer&);
    std::shared_ptr<void> lifetime;
    vk::Buffer handle;
    GLuint name;
};
struct NativeTexture
{
    static Application* Owner(const Texture&);
    static bool Initialized(const Texture&);
    static vk::ImageView View(const Texture&);
    static vk::Sampler Sampler(const Texture&);
    static GLuint Name(const Texture&);
    static std::shared_ptr<const void> KeepAlive(const Texture& texture) { return texture.state_; }
};
}  // namespace klvk::rhi
