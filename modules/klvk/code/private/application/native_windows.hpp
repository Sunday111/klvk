#pragma once
#include <list>

#include "klvk/application.hpp"
#include "klvk/window.hpp"
#if KLVK_ENABLE_OPENGL
#include "graphics/opengl/context.hpp"
#endif
#if KLVK_ENABLE_VULKAN
#include "klvk/vulkan/swapchain.hpp"
#endif

namespace klvk
{
class NativeWindows
{
public:
    explicit NativeWindows(Application& app);
    Window& Open(std::string_view title, edt::Vec2<u32> size);
    void Close(Window& window);
    edt::Vec2<u32> Begin();
    void Present(edt::Vec4f clear);
#if KLVK_ENABLE_OPENGL
    void Attach(gl::Context& context);
#endif
#if KLVK_ENABLE_VULKAN
    void Attach(Swapchain& chain);
    void Submit(vk::Fence fence);
#endif
private:
    struct View
    {
        std::unique_ptr<Window> secondary;
        Window* window{};
        bool ready{};
#if KLVK_ENABLE_OPENGL
        std::unique_ptr<gl::Context> shared;
        gl::Context* gl{};
#endif
#if KLVK_ENABLE_VULKAN
        vk::UniqueSurfaceKHR surface;
        std::unique_ptr<Swapchain> owned;
        Swapchain* chain{};
        std::array<vk::UniqueSemaphore, Application::kFramesInFlight> available;
        std::vector<vk::UniqueSemaphore> finished;
        u32 index{};
        bool outdated{};
        void Initialize(DeviceContext& device);
        bool Acquire(DeviceContext& device, size_t slot, edt::Vec2<u32> size);
        void Record(vk::CommandBuffer command, KikiRenderer& renderer, edt::Vec4f clear);
#endif
    };
    Application& app_;
    std::list<View> views_;
};
}  // namespace klvk
