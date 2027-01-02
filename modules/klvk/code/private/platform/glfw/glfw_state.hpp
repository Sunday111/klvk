#pragma once

#include "edt/math/matrix.hpp"

struct GLFWwindow;

namespace klvk
{

class Window;

class GlfwState
{
public:
    ~GlfwState();

    [[nodiscard]] static GLFWwindow* Handle(const Window& window) noexcept;
    void Initialize();
    void Uninitialize();
#if KLVK_ENABLE_OPENGL
    void ConfigureForOpenGL(bool hidden);
#endif
#if KLVK_ENABLE_VULKAN
    [[nodiscard]] bool ConfigureForVulkan(bool hidden);
    [[nodiscard]] bool IsVulkanSupported() const;
#endif
    [[nodiscard]] edt::Vec2f GetPrimaryMonitorContentScale() const;
    void ShowWindow(Window& window) const;
    void HideWindow(Window& window) const;
    void PollEvents() const;
    void WaitEvents() const;
    void ConfigureUi(Window& window) const;
    static void UpdateScale(Window& window);
    static void ConnectClipboard(Window& window);

private:
    bool initialized_ = false;
};

}  // namespace klvk
