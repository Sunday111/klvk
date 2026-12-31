#pragma once
#if KLVK_ENABLE_OPENGL
#include "klvk/opengl/loader.hpp"
#endif
#include "klvk/rhi/graphics.hpp"
#if KLVK_ENABLE_VULKAN
#include "klvk/vulkan/vulkan.hpp"
#endif
namespace klvk::rhi
{
struct NativeBuffer
{
    static NativeBuffer Storage(Graphics&, const Buffer&);
    std::shared_ptr<void> lifetime;
#if KLVK_ENABLE_VULKAN
    vk::Buffer handle;
#endif
#if KLVK_ENABLE_OPENGL
    GLuint name;
#endif
};
struct NativeTexture
{
    static Application* Owner(const Texture&);
    static bool Initialized(const Texture&);
#if KLVK_ENABLE_VULKAN
    static vk::ImageView View(const Texture&);
    static vk::Sampler Sampler(const Texture&);
#endif
#if KLVK_ENABLE_OPENGL
    static GLuint Name(const Texture&);
#endif
    static std::shared_ptr<const void> KeepAlive(const Texture& texture) { return texture.state_; }
};
}  // namespace klvk::rhi
