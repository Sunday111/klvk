#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <fmt/format.h>
#ifdef KLVK_WAYLAND
#define GLFW_EXPOSE_NATIVE_WAYLAND
#include <GLFW/glfw3native.h>

#include <chrono>
#endif

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "glfw_state.hpp"
#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/events/event_manager.hpp"
#include "klvk/events/keyboard_events.hpp"
#include "klvk/events/mouse_events.hpp"
#include "klvk/events/window_events.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/window.hpp"
#include "platform/input_mapping.hpp"

namespace klvk
{

struct Window::Impl
{
    static Window* GetWindow(GLFWwindow* glfw_window) noexcept
    {
        if (!glfw_window) return nullptr;
        return static_cast<Window*>(glfwGetWindowUserPointer(glfw_window));
    }

    template <auto method, typename... Args>
    static void CallWindowMethod(GLFWwindow* glfw_window, Args&&... args)
    {
        [[likely]] if (Window* window = GetWindow(glfw_window))
        {
            (window->*method)(std::forward<Args>(args)...);
        }
    }

    // As CallWindowMethod, but drops the event while platform input is disabled.
    template <auto method, typename... Args>
    static void CallWindowInputMethod(GLFWwindow* glfw_window, Args&&... args)
    {
        [[likely]] if (Window* window = GetWindow(glfw_window))
        {
            if (!window->IsPlatformInputEnabled()) return;
            (window->*method)(std::forward<Args>(args)...);
        }
    }

    // GLFW reports the cursor in window coordinates, while every size klvk hands
    // out is in framebuffer pixels. The two differ on a scaled display, so the
    // cursor is converted here rather than at each place that reads it. The ratio
    // is read per event, so a window moved to a differently scaled monitor keeps
    // working.
    static Vec2f WindowToFramebuffer(GLFWwindow* glfw_window, Vec2f point)
    {
        int window_width = 0;
        int window_height = 0;
        glfwGetWindowSize(glfw_window, &window_width, &window_height);
        if (window_width <= 0 || window_height <= 0) return point;

        int framebuffer_width = 0;
        int framebuffer_height = 0;
        glfwGetFramebufferSize(glfw_window, &framebuffer_width, &framebuffer_height);
        return {
            point.x() * static_cast<float>(framebuffer_width) / static_cast<float>(window_width),
            point.y() * static_cast<float>(framebuffer_height) / static_cast<float>(window_height),
        };
    }

    static void FramebufferSizeCallback(GLFWwindow* glfw_window, int width, int height)
    {
        CallWindowMethod<&Window::OnResize>(glfw_window, width, height);
    }

    static void FocusCallback(GLFWwindow* glfw_window, int focused)
    {
        if (!focused) CallWindowInputMethod<&Window::OnFocusLost>(glfw_window);
    }

    static void MouseCallback(GLFWwindow* glfw_window, double x, double y)
    {
        CallWindowInputMethod<&Window::OnMouseMove>(
            glfw_window,
            WindowToFramebuffer(glfw_window, Vec2<double>{x, y}.Cast<float>()));
    }

    static void MouseButtonCallback(GLFWwindow* glfw_window, int button, int action, int mods)
    {
        (void)mods;
        const std::optional<MouseButton> mapped = MouseButtonFromGlfw(button);
        if (!mapped.has_value()) return;
        CallWindowInputMethod<&Window::OnMouseButton>(
            glfw_window,
            *mapped,
            action == GLFW_RELEASE ? InputAction::Release : InputAction::Press);
    }

    static void MouseScrollCallback(GLFWwindow* glfw_window, double x_offset, double y_offset)
    {
        CallWindowInputMethod<&Window::OnMouseScroll>(
            glfw_window,
            static_cast<float>(x_offset),
            static_cast<float>(y_offset));
    }

    static void TextInputCallback(GLFWwindow* glfw_window, unsigned int codepoint)
    {
        CallWindowInputMethod<&Window::OnTextInput>(glfw_window, codepoint);
    }

    static void KeyCallback(GLFWwindow* glfw_window, int key, int scancode, int action, int mods)
    {
        (void)scancode;
        (void)mods;
        const std::optional<Key> mapped = KeyFromGlfw(key);
        if (!mapped.has_value()) return;
        const InputAction input = action == GLFW_RELEASE ? InputAction::Release : InputAction::Press;
        Window* window = GetWindow(glfw_window);
        if (!window || window->ConsumeReplayControl(*mapped, input) || !window->IsPlatformInputEnabled()) return;
        window->OnKey(*mapped, input);
    }

    std::unique_ptr<kiki::Context> ui;
    std::unique_ptr<events::EventManager> events;
#ifdef KLVK_WAYLAND
    wl_callback* pending{};
    std::chrono::steady_clock::time_point requested{};
#endif
    GLFWwindow* window = nullptr;
    Backend backend = Backend::Glfw;
};

Window::Window(Application& app, u32 width, u32 height) : Window(app, width, height, Backend::Glfw) {}

Window::Window(Application& app, u32 width, u32 height, Backend backend)
    : app_(&app),
      impl_(std::make_unique<Impl>()),
      id_(MakeWindowId()),
      width_(width),
      height_(height)
{
    if (backend == Backend::Secondary)
    {
        impl_->ui = std::make_unique<kiki::Context>();
        impl_->events = std::make_unique<events::EventManager>();
    }
    impl_->backend = backend;
    Create();
}

std::unique_ptr<Window> Window::CreateOffscreen(Application& app, u32 width, u32 height)
{
    return std::unique_ptr<Window>(new Window(app, width, height, Backend::Offscreen));
}

Window::~Window()
{
    Destroy();
}

kiki::Context& Window::GetUi()
{
    return impl_->ui ? *impl_->ui : app_->GetUi();
}
events::EventManager& Window::GetEventManager()
{
    return impl_->events ? *impl_->events : app_->GetEventManager();
}
bool Window::WaitingForFrame() const noexcept
{
#ifdef KLVK_WAYLAND
    return impl_->pending != nullptr;
#else
    return false;
#endif
}
void Window::CancelFrame()
{
#ifdef KLVK_WAYLAND
    if (impl_->pending) wl_callback_destroy(std::exchange(impl_->pending, nullptr));
#endif
}
void Window::RequestFrame()
{
#ifdef KLVK_WAYLAND
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND) return;
    static constexpr wl_callback_listener listener{
        .done = [](void* data, wl_callback*, u32) { static_cast<Window*>(data)->CancelFrame(); }};
    impl_->pending = wl_surface_frame(glfwGetWaylandWindow(impl_->window));
    wl_callback_add_listener(impl_->pending, &listener, this);
    impl_->requested = std::chrono::steady_clock::now();
#endif
}
bool Window::Minimized() const noexcept
{
#ifdef KLVK_WAYLAND
    // Allow normal refresh jitter without tearing down UI focus. A hidden
    // Wayland surface stops receiving callbacks until it becomes visible.
    if (WaitingForFrame() && std::chrono::steady_clock::now() - impl_->requested > std::chrono::milliseconds(250))
    {
        return true;
    }
#endif
    return impl_->window && glfwGetWindowAttrib(impl_->window, GLFW_ICONIFIED);
}
void Window::Restore()
{
    if (!impl_->window) return;
    if (glfwGetWindowAttrib(impl_->window, GLFW_ICONIFIED)) glfwRestoreWindow(impl_->window);
    glfwFocusWindow(impl_->window);
}
void Window::CancelClose() noexcept
{
    if (impl_->window) glfwSetWindowShouldClose(impl_->window, GLFW_FALSE);
}

bool Window::ShouldClose() const noexcept
{
    return impl_->window && glfwWindowShouldClose(impl_->window);
}

void Window::SetSize(size_t width, size_t height)
{
    if (fixed_framebuffer_size_.has_value()) return;
    if (impl_->window)
    {
        glfwSetWindowSize(impl_->window, static_cast<int>(width), static_cast<int>(height));
    }
    else
    {
        OnResize(static_cast<int>(width), static_cast<int>(height));
    }
}

void Window::SetFramebufferSize(Vec2<u32> size)
{
    if (fixed_framebuffer_size_.has_value()) size = *fixed_framebuffer_size_;
    if (!impl_->window)
    {
        OnResize(static_cast<int>(size.x()), static_cast<int>(size.y()));
        return;
    }
    constexpr size_t max_attempts = 20;
    for (size_t attempt = 0; attempt != max_attempts; ++attempt)
    {
        int framebuffer_width = 0;
        int framebuffer_height = 0;
        glfwGetFramebufferSize(impl_->window, &framebuffer_width, &framebuffer_height);
        if (std::cmp_equal(framebuffer_width, size.x()) && std::cmp_equal(framebuffer_height, size.y())) return;

        int window_width = 0;
        int window_height = 0;
        glfwGetWindowSize(impl_->window, &window_width, &window_height);
        const int new_width =
            framebuffer_width > 0
                ? static_cast<int>(std::lround(static_cast<double>(window_width) * size.x() / framebuffer_width))
                : static_cast<int>(size.x());
        const int new_height =
            framebuffer_height > 0
                ? static_cast<int>(std::lround(static_cast<double>(window_height) * size.y() / framebuffer_height))
                : static_cast<int>(size.y());
        glfwSetWindowSize(impl_->window, std::max(new_width, 1), std::max(new_height, 1));
        // X11 window-manager resizes are asynchronous. Give the corresponding
        // configure event time to arrive before calculating the next correction.
        glfwWaitEventsTimeout(0.05);
    }
    const Vec2<u32> actual = GetFramebufferSize();
    ErrorHandling::Ensure(
        actual == size,
        "Could not set framebuffer size to {}x{}; GLFW reports {}x{}",
        size.x(),
        size.y(),
        actual.x(),
        actual.y());
}

void Window::SetFixedFramebufferSize(Vec2<u32> size)
{
    fixed_framebuffer_size_ = size;
    SetFramebufferSize(size);
}

void Window::SetTitle(const char* title)
{
    if (impl_->window) glfwSetWindowTitle(impl_->window, title);
}

bool Window::IsKeyPressed(int key) const
{
    const std::optional<Key> mapped = KeyFromGlfw(key);
    if (mapped == Key::Escape && replay_escape_held_) return false;
    return (mapped.has_value() && IsKeyPressed(*mapped)) ||
           (platform_input_enabled_ && impl_->window && glfwGetKey(impl_->window, key) == GLFW_PRESS);
}

bool Window::IsKeyPressed(Key key) const
{
    return keys_.test(static_cast<size_t>(key));
}

bool Window::IsMouseButtonPressed(MouseButton button) const
{
    return mouse_buttons_.test(static_cast<size_t>(button));
}

u32 Window::MakeWindowId()
{
    static u32 next_id = 0;
    return next_id++;
}

void Window::Create()
{
    if (impl_->backend == Backend::Offscreen)
    {
        SeedCursor(std::nullopt);
        return;
    }

    auto* share =
        impl_->backend == Backend::Secondary && app_->IsOpenGL() ? GlfwState::Handle(app_->GetWindow()) : nullptr;
    impl_->window = glfwCreateWindow(static_cast<int>(width_), static_cast<int>(height_), "klvk", nullptr, share);

    if (!impl_->window) throw std::runtime_error(fmt::format("Failed to create window"));

    if (impl_->backend == Backend::Secondary)
    {
        const auto pixels = GetFramebufferSize();
        width_ = pixels.x();
        height_ = pixels.y();
    }
    glfwSetInputMode(impl_->window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    glfwSetWindowUserPointer(impl_->window, this);
    glfwSetFramebufferSizeCallback(impl_->window, Impl::FramebufferSizeCallback);
    glfwSetCursorPosCallback(impl_->window, Impl::MouseCallback);
    glfwSetMouseButtonCallback(impl_->window, Impl::MouseButtonCallback);
    glfwSetScrollCallback(impl_->window, Impl::MouseScrollCallback);
    glfwSetKeyCallback(impl_->window, Impl::KeyCallback);
    glfwSetWindowFocusCallback(impl_->window, Impl::FocusCallback);
    glfwSetCharCallback(impl_->window, Impl::TextInputCallback);

    RefreshCursorPosition();
}

void Window::SeedCursor(std::optional<Vec2f> position)
{
    // Runs without a recorded or native pointer must not hover a widget at the origin.
    cursor_ = position.value_or(Vec2f{-1'000'000.f, -1'000'000.f});
    GetUi().SeedCursor(cursor_);
}

void Window::RefreshCursorPosition()
{
    if (!impl_->window) return;
    double cursor_x{};
    double cursor_y{};
    glfwGetCursorPos(impl_->window, &cursor_x, &cursor_y);
    SeedCursor(Impl::WindowToFramebuffer(impl_->window, Vec2<double>{cursor_x, cursor_y}.Cast<float>()));
}

void Window::Destroy()
{
    if (impl_->window)
    {
        CancelFrame();
        glfwDestroyWindow(impl_->window);
        impl_->window = nullptr;
    }
}

void Window::OnResize(int width, int height)
{
    Vec2i prev_size = {static_cast<int>(width_), static_cast<int>(height_)};
    width_ = static_cast<u32>(width);
    height_ = static_cast<u32>(height);

    GetEventManager().Emit(events::OnWindowResize{.previous = prev_size, .current{width, height}});
}

void Window::SetPlatformInputEnabled(bool enabled) noexcept
{
    if (!enabled && platform_input_enabled_)
    {
        auto& ui = GetUi();
        ui.SetClipboardHandlers({}, {});
        ui.SetClipboard({});
    }
    platform_input_enabled_ = enabled;
}

void Window::ResumeLiveInput()
{
    RefreshCursorPosition();
    fixed_framebuffer_size_.reset();
    replay_controls_enabled_ = false;
    replay_stop_requested_ = false;
    SetPlatformInputEnabled(true);
    if (impl_->window) GlfwState::ConnectClipboard(*this);
}

bool Window::ConsumeReplayControl(Key key, InputAction action)
{
    if (key != Key::Escape) return false;
    if (!replay_controls_enabled_ && !replay_escape_held_) return false;
    replay_escape_held_ = action == InputAction::Press;
    if (replay_controls_enabled_ && replay_escape_held_) replay_stop_requested_ = true;
    return true;
}

bool Window::IsPlatformInputEnabled() const noexcept
{
    return platform_input_enabled_;
}

void Window::OnFocusLost()
{
    keys_.reset();
    mouse_buttons_.reset();
    if (input_mode_ && impl_->window && platform_input_enabled_)
    {
        glfwSetInputMode(impl_->window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
    input_mode_ = false;
    GetUi().LoseFocus();
    GetEventManager().Emit(events::OnFocusLost{});
}

void Window::OnMouseMove(Vec2f new_cursor)
{
    auto prev = cursor_;
    cursor_ = new_cursor;
    GetUi().Move(cursor_);
    GetEventManager().Emit(events::OnMouseMove{.previous = prev, .current = cursor_});
}

void Window::OnMouseButton(MouseButton button, InputAction action)
{
    mouse_buttons_.set(static_cast<size_t>(button), action == InputAction::Press);
    GetUi().Mouse(button, action == InputAction::Press);
    GetEventManager().Emit(events::OnMouseButton{.button = button, .action = action});

    if (button != MouseButton::Right) return;
    if (action == InputAction::Press)
    {
        if (GetUi().WantsMouse()) return;
        if (impl_->window && platform_input_enabled_)
        {
            glfwSetInputMode(impl_->window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        }
        input_mode_ = true;
    }
    else
    {
        if (impl_->window && platform_input_enabled_) glfwSetInputMode(impl_->window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        input_mode_ = false;
    }
}

void Window::OnMouseScroll(float dx, float dy)
{
    GetUi().Wheel({dx, dy});
    GetEventManager().Emit(events::OnMouseScroll{.value = {dx, dy}});
}

void Window::OnKey(Key key, InputAction action)
{
    keys_.set(static_cast<size_t>(key), action == InputAction::Press);
    GetUi().Keyboard(key, action == InputAction::Press);
    GetEventManager().Emit(events::OnKey{.key = key, .action = action});
}

void Window::OnTextInput(u32 codepoint)
{
    GetUi().Character(static_cast<char32_t>(codepoint));
    GetEventManager().Emit(events::OnTextInput{.codepoint = codepoint});
}

bool Window::IsFocused() const noexcept
{
    return impl_->window && glfwGetWindowAttrib(impl_->window, GLFW_FOCUSED);
}

bool Window::HasInputFocus() const noexcept
{
    return !platform_input_enabled_ || IsFocused();
}

Vec2<u32> Window::GetFramebufferSize() const noexcept
{
    if (!impl_->window) return {width_, height_};
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(impl_->window, &width, &height);
    return Vec2<int>{width, height}.Cast<u32>();
}

bool Window::IsHovered() const noexcept
{
    return impl_->window && glfwGetWindowAttrib(impl_->window, GLFW_HOVERED);
}

GLFWwindow* GlfwState::Handle(const Window& window) noexcept
{
    return window.impl_->window;
}

}  // namespace klvk
