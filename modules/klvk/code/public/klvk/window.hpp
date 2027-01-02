#pragma once

#include <bitset>
#include <memory>
#include <optional>

#include "edt/math/matrix.hpp"
#include "klvk/input.hpp"
#include "klvk/integral_aliases.hpp"

namespace kiki
{
class Context;
}
namespace klvk
{
namespace events
{
class EventManager;
}

using namespace edt::lazy_matrix_aliases;  // NOLINT

class Application;
class DiagnosticInputPlayer;
class DiagnosticInputPlayerTest;
class GlfwState;

class Window
{
public:
    Window(Application& app, u32 width, u32 height);
    ~Window();

    [[nodiscard]] kiki::Context& GetUi();
    [[nodiscard]] events::EventManager& GetEventManager();
    [[nodiscard]] bool Drawable() const noexcept { return drawable_; }
    [[nodiscard]] bool Minimized() const noexcept;
    // Unminimise and request focus without changing a maximised window.
    void Restore();
    [[nodiscard]] bool ShouldClose() const noexcept;
    void CancelClose() noexcept;
    [[nodiscard]] u32 GetWidth() const noexcept { return width_; }
    [[nodiscard]] u32 GetHeight() const noexcept { return height_; }
    [[nodiscard]] bool IsFocused() const noexcept;
    [[nodiscard]] bool HasInputFocus() const noexcept;
    [[nodiscard]] bool IsHovered() const noexcept;
    [[nodiscard]] Vec2f GetCursorPos() const noexcept { return cursor_; }
    [[nodiscard]] bool IsInInputMode() const noexcept { return input_mode_; }

    // Last known framebuffer size, in pixels. SetSize sizes the framebuffer too,
    // and the cursor is reported in the same pixels, so screen-space arithmetic
    // can mix the two freely.
    [[nodiscard]] Vec2<u32> GetSize() const { return {width_, height_}; }
    [[nodiscard]] Vec2f GetSize2f() const { return GetSize().Cast<float>(); }

    // The same size read back from the platform rather than from the last resize
    // event, for the frame where the two could still disagree.
    [[nodiscard]] Vec2<u32> GetFramebufferSize() const noexcept;
    [[nodiscard]] float GetAspect() const noexcept
    {
        return static_cast<float>(GetWidth()) / static_cast<float>(GetHeight());
    }

    void SetSize(size_t width, size_t height);
    // Adjusts the logical window size until the framebuffer has this exact pixel size.
    // Intended for deterministic diagnostic runs on scaled displays.
    void SetFramebufferSize(Vec2<u32> size);
    void SetTitle(const char* title);

    [[nodiscard]] bool IsKeyPressed(int key) const;
    [[nodiscard]] bool IsKeyPressed(Key key) const;
    [[nodiscard]] bool IsMouseButtonPressed(MouseButton button) const;

private:
    friend class Application;
    friend class NativeWindows;
    friend class DiagnosticInputPlayer;
    friend class DiagnosticInputPlayerTest;
    friend class GlfwState;

    enum class Backend : u8
    {
        Glfw,
        Offscreen,
        Secondary,
    };

    Window(Application& app, u32 width, u32 height, Backend backend);
    [[nodiscard]] static std::unique_ptr<Window> CreateOffscreen(Application& app, u32 width, u32 height);
    void SetFixedFramebufferSize(Vec2<u32> size);
    // While a recorded run is replaying, real cursor and key events must not
    // reach the application: they would change the very run being reproduced.
    // Only events delivered by the platform are dropped; the replay injects
    // through OnMouseMove/OnMouseButton/OnMouseScroll/OnKey/OnTextInput directly.
    void SetPlatformInputEnabled(bool enabled) noexcept;
    void ResumeLiveInput();
    void EnableReplayControls() noexcept { replay_controls_enabled_ = true; }
    [[nodiscard]] bool ReplayStopRequested() const noexcept { return replay_stop_requested_; }
    [[nodiscard]] bool ConsumeReplayControl(Key key, InputAction action);
    void SeedCursor(std::optional<Vec2f> position);
    void RefreshCursorPosition();
    [[nodiscard]] bool IsPlatformInputEnabled() const noexcept;
    static u32 MakeWindowId();

    [[nodiscard]] bool WaitingForFrame() const noexcept;
    void RequestFrame();
    void CancelFrame();
    void Create();
    void Destroy();
    void OnResize(int width, int height);
    void OnFocusLost();
    void OnMouseMove(Vec2f new_cursor);
    void OnMouseButton(MouseButton button, InputAction action);
    void OnMouseScroll([[maybe_unused]] float dx, float dy);
    void OnKey(Key key, InputAction action);
    void OnTextInput(u32 codepoint);

    struct Impl;
    Application* app_ = nullptr;
    std::unique_ptr<Impl> impl_;
    Vec2f cursor_;
    u32 id_;
    u32 width_;
    u32 height_;
    std::optional<Vec2<u32>> fixed_framebuffer_size_;
    std::bitset<static_cast<size_t>(Key::Count)> keys_;
    std::bitset<static_cast<size_t>(MouseButton::Count)> mouse_buttons_;
    bool drawable_ = true;
    bool input_mode_ = false;
    bool platform_input_enabled_ = true;
    bool replay_controls_enabled_ = false;
    bool replay_stop_requested_ = false;
    bool replay_escape_held_ = false;
};

}  // namespace klvk
