#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "edt/math/matrix.hpp"
#include "kiki/ui.hpp"
#include "klvk/platform/file_dialog.hpp"
#include "klvk/rhi/swapchain_present_mode.hpp"
#include "klvk/run_config.hpp"
#include "klvk_rhi/policy.hpp"

namespace klvk::events
{
class EventManager;
}

namespace klvk
{

class Window;
#if KLVK_ENABLE_VULKAN
class VulkanFrame;
#endif
namespace rhi
{
class Graphics;
}
class TimerManager;
class KikiRenderer;

class Application
{
#if KLVK_ENABLE_VULKAN
    friend class VulkanFrame;
#endif
    struct State;

public:
    // Number of frames the CPU can record ahead of the GPU. Per-frame GPU resources
    // (command buffers, dynamic data buffers) exist in this many copies.
    static constexpr size_t kFramesInFlight = 2;

    Application();
    Application(const Application&) = delete;
    Application(Application&&) = delete;
    virtual ~Application();

    void SetRenderingSettings(const rhi::RenderingSettings& settings);
    [[nodiscard]] const rhi::RenderingSettings& GetRenderingSettings() const;
    [[nodiscard]] const rhi::DeviceCapabilities& GetCapabilities() const;
    [[nodiscard]] const rhi::Resolution& GetResolution() const;
    [[nodiscard]] rhi::Backend GetBackend() const;
    [[nodiscard]] bool IsOpenGL() const;
    [[nodiscard]] u64 GetFrameId() const noexcept;
    // Hold backend resources until the submitted frame has finished executing.
    void RetainForFrame(std::shared_ptr<void> resource);

    [[nodiscard]] virtual rhi::Requirements GetGraphicsRequirements() const { return {}; }
    [[nodiscard]] virtual bool AcceptVulkanAdapter(const rhi::DeviceCapabilities&) const { return true; }

    virtual void Initialize();
    virtual void Run();
    void RunWithArguments(int argc, char** argv, VideoEncodingDevice default_video_device = VideoEncodingDevice::Cpu);
    void RunWithArguments(RunArguments arguments);
    // Opt into UI-only windows sharing a renderer. Open and close them during
    // Initialize or BetweenFrames. Build the UIs and shared render targets once
    // in BeforeSwapchainRender. Tick has no implicit display pass in this mode.
    [[nodiscard]] bool CanOpenWindows() const noexcept;
    Window& OpenWindow(std::string_view title, edt::Vec2<u32> size);
    void CloseWindow(Window& window);
    virtual void BetweenFrames() {}
    virtual void PreTick();
    virtual void BeforeSwapchainRender() {}
    virtual void Tick();
    virtual void PostTick();
    virtual void MainLoop();
    virtual void InitializeReflectionTypes();

    [[nodiscard]] virtual bool WantsToClose() const;

    [[nodiscard]] kiki::Context& GetUi();
    [[nodiscard]] const kiki::Context& GetUi() const;
    [[nodiscard]] KikiRenderer& GetUiRenderer();

    // After Initialize, opt out of the floating window and draw its contents in a host panel.
    // Returns false when the run configuration disables diagnostics.
    [[nodiscard]] bool EmbedDiagnostics();
    void DrawDiagnostics();

    Window& GetWindow();
    [[nodiscard]] const Window& GetWindow() const;

    [[nodiscard]] const std::filesystem::path& GetExecutableDir() const;
    [[nodiscard]] virtual std::filesystem::path GetContentDir() const;
    [[nodiscard]] virtual std::filesystem::path GetShaderDir() const;

    // The run configuration's opaque "application" object is available during Initialize().
    [[nodiscard]] const nlohmann::json* GetRunApplicationConfig() const noexcept;
    [[nodiscard]] std::optional<u64> GetRunExitFrame() const noexcept;
    [[nodiscard]] bool CanRestartInteractively() const noexcept;

    // Recording stores dialog answers for replay without prompting the user again.
    [[nodiscard]] std::optional<std::filesystem::path> OpenFileDialog(
        std::string_view title,
        std::span<const FileDialog::Filter> filters = {},
        const std::filesystem::path& default_path = {});

    [[nodiscard]] std::optional<std::filesystem::path> SaveFileDialog(
        std::string_view title,
        std::span<const FileDialog::Filter> filters = {},
        const std::filesystem::path& default_path = {});

private:
    // Both dialogs differ only in which one to put up when the run is an ordinary
    // one, so record and replay are decided in a single place.
    [[nodiscard]] std::optional<std::filesystem::path> AnswerFileDialog(
        const std::function<std::optional<std::filesystem::path>()>& ask);

public:
    events::EventManager& GetEventManager();

    // The application main loop owns Advance; callers schedule and cancel only.
    TimerManager& GetTimerManager();

    // Current time. Relative to app start
    [[nodiscard]] float GetTimeSeconds() const;

    // Time (in seconds) when the current fame started. Relative to app start
    [[nodiscard]] float GetCurrentFrameStartTime() const;

    // How many ticks app does per second (on average among last 128 ticks)
    [[nodiscard]] float GetFramerate() const;

    // Duration of the previous tick (in seconds)
    [[nodiscard]] float GetLastFrameDurationSeconds() const;
    [[nodiscard]] u64 GetLastFrameDurationNanoseconds() const noexcept;

    void SetTargetFramerate(std::optional<float> framerate);
    void SetSwapchainPresentMode(SwapchainPresentMode present_mode);

    void SetClearColor(const edt::Vec4f& color);
    void SetDepthBufferEnabled(bool enabled);
    [[nodiscard]] bool IsDepthBufferEnabled() const noexcept;
    [[nodiscard]] bool IsStencilBufferEnabled() const noexcept;

    // Attaches the stencil plane of the depth-stencil image and clears it to zero
    // every frame. Independent of depth: a stencil-only pass leaves depth testing off.
    void SetStencilBufferEnabled(bool enabled);

#if KLVK_ENABLE_VULKAN
    // Defined by the explicit native extension in klvk/rhi/vulkan.hpp.
    [[nodiscard]] VulkanFrame Vulkan();
#endif
    [[nodiscard]] size_t GetFrameInFlightIndex() const;

private:
    friend class rhi::Graphics;
    friend class KikiRenderer;
    void AfterFrame(std::function<void()> completed);
    void PrepareTargets();
    void CheckTargetAccess() const;
    void SetTargetOwner(const rhi::Graphics* owner, const void* overlay = nullptr);
    void CheckDrawAccess(const rhi::Graphics& graphics) const;
    void CheckDisplayUpload() const;
    void BeginOverlay(const void* destination);
    void RunImpl();
    void InitializeBackend(rhi::Backend backend, bool hidden, bool hardware_only);
    void BeginUi(edt::Vec2<u32> size);
#if KLVK_ENABLE_VULKAN
    void SubmitVulkan(const kiki::DrawList& drawings, bool capture_without_ui);
#endif

    std::unique_ptr<State> state_;
};

}  // namespace klvk
