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
    void ConfigureForOpenGL(bool hidden);
    [[nodiscard]] bool ConfigureForVulkan(bool hidden);
    [[nodiscard]] bool IsVulkanSupported() const;
    [[nodiscard]] edt::Vec2f GetPrimaryMonitorContentScale() const;
    void ShowWindow(Window& window) const;
    void HideWindow(Window& window) const;
    void PollEvents() const;
    void WaitEvents() const;
    void ConfigureUi(Window& window) const;
    static void ConnectClipboard(Window& window);

private:
    bool initialized_ = false;
};

}  // namespace klvk
