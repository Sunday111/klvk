#include "glfw_state.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <stdexcept>

#include "klvk/application.hpp"
#include "klvk/window.hpp"

namespace klvk
{

GlfwState::~GlfwState()
{
    Uninitialize();
}

void GlfwState::Initialize()
{
    [[unlikely]] if (!glfwInit())
    {
        throw std::runtime_error("failed to initialize glfw");
    }
    initialized_ = true;
}

void GlfwState::Uninitialize()
{
    if (!initialized_) return;
    glfwTerminate();
    initialized_ = false;
}

#if KLVK_ENABLE_OPENGL
void GlfwState::ConfigureForOpenGL(bool hidden)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_API);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    if (hidden)
    {
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    }
}
#endif

#if KLVK_ENABLE_VULKAN
bool GlfwState::ConfigureForVulkan(bool hidden)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    if (!hidden) return false;

    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
    glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
    const bool realize_hidden_x11 = glfwGetPlatform() == GLFW_PLATFORM_X11;
    if (realize_hidden_x11)
    {
        // Some Vulkan X11 drivers report a fixed fallback surface extent until
        // the native window has been mapped at least once.
        glfwWindowHint(GLFW_POSITION_X, -32000);
        glfwWindowHint(GLFW_POSITION_Y, -32000);
    }
    return realize_hidden_x11;
}

bool GlfwState::IsVulkanSupported() const
{
    return glfwVulkanSupported() == GLFW_TRUE;
}
#endif

edt::Vec2f GlfwState::GetPrimaryMonitorContentScale() const
{
    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    if (!monitor) return {1.f, 1.f};
    edt::Vec2f scale{};
    glfwGetMonitorContentScale(monitor, &scale.x(), &scale.y());
    return scale;
}

void GlfwState::ShowWindow(Window& window) const
{
    glfwShowWindow(Handle(window));
}

void GlfwState::HideWindow(Window& window) const
{
    glfwHideWindow(Handle(window));
}

void GlfwState::PollEvents() const
{
    glfwPollEvents();
}

void GlfwState::WaitEvents() const
{
    glfwWaitEvents();
}

void GlfwState::UpdateScale(Window& window)
{
    auto* handle = Handle(window);
    auto& ui = window.GetUi();
    float scale = 1.f;
    glfwGetWindowContentScale(handle, &scale, nullptr);
    if (scale > 0.f) ui.SetScale(scale);
}
void GlfwState::ConfigureUi(Window& window) const
{
    UpdateScale(window);
    if (window.IsPlatformInputEnabled()) ConnectClipboard(window);
}

void GlfwState::ConnectClipboard(Window& window)
{
    auto* handle = Handle(window);
    window.GetUi().SetClipboardHandlers(
        [handle](std::string_view text) { glfwSetClipboardString(handle, std::string(text).c_str()); },
        [handle]
        {
            const char* text = glfwGetClipboardString(handle);
            return std::string(text ? text : "");
        });
}

}  // namespace klvk
