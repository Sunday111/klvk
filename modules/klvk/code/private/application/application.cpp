#include "klvk/application.hpp"

#include <fmt/format.h>

#include <array>
#include <klvk/rhi/backends.hpp>
#include <limits>
#include <nlohmann/json.hpp>
#include <span>
#include <utility>
#include <vector>

#include "application_frame_clock.hpp"
#include "diagnostics/diagnostic_runner.hpp"
#include "diagnostics/diagnostic_window.hpp"
#include "diagnostics/replay/input_recorder.hpp"
#include "edt/functional/on_scope_leave.hpp"
#include "native_windows.hpp"
#if KLVK_ENABLE_OPENGL
#include "graphics/opengl/context.hpp"
#endif
#include "klvk/diagnostics/perf_recorder.hpp"
#include "klvk/diagnostics/speedscope_exporter.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/events/application_events.hpp"
#include "klvk/events/event_listener_method.hpp"
#include "klvk/events/event_manager.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/kiki/renderer.hpp"
#include "klvk/kiki/style.hpp"
#include "klvk/platform/os/os.hpp"
#include "klvk/reflection/register_types.hpp"
#include "klvk/timing/timer_manager.hpp"
#if KLVK_ENABLE_VULKAN
#include "klvk/rhi/vulkan.hpp"
#include "klvk/vulkan/depth_stencil_format.hpp"
#include "klvk/vulkan/device_context.hpp"
#include "klvk/vulkan/offscreen_render_target.hpp"
#include "klvk/vulkan/render_target.hpp"
#include "klvk/vulkan/swapchain.hpp"
#include "klvk/vulkan/vulkan_common.hpp"
#endif
#include "klvk/window.hpp"
#include "platform/glfw/glfw_state.hpp"

namespace klvk
{

struct Application::State
{
    struct FrameInFlight
    {
#if KLVK_ENABLE_VULKAN
        vk::UniqueCommandPool command_pool;
        vk::CommandBuffer command_buffer = nullptr;
        vk::UniqueSemaphore image_available;
        vk::UniqueFence in_flight;
#endif
        std::vector<std::shared_ptr<void>> retained;
        std::vector<std::function<void()>> callbacks;
        void Complete()
        {
            for (auto& callback : callbacks) callback();
            callbacks.clear();
            retained.clear();
        }
    };

    GlfwState glfw_;
    std::unique_ptr<Window> window_;
#if KLVK_ENABLE_OPENGL
    std::unique_ptr<gl::Context> gl_;
#endif
    rhi::RenderingSettings settings_;
    rhi::DeviceCapabilities capabilities_;
    rhi::Resolution resolution_;
#if KLVK_ENABLE_VULKAN
    std::unique_ptr<DeviceContext> device_context_;
    std::unique_ptr<RenderTarget> render_target_;
    Swapchain* swapchain_ = nullptr;
#endif
    std::array<FrameInFlight, kFramesInFlight> frames_{};
#if KLVK_ENABLE_VULKAN
    // One per swapchain image: signaled by the last submit that rendered to the image.
    std::vector<vk::UniqueSemaphore> render_finished_;
#endif

    std::filesystem::path executable_dir_;

    edt::Vec4f clear_color_{};
    edt::Vec2<u32> frame_size_{};
    const rhi::Graphics* target_owner{};
    const void* overlay_target{};
    size_t frame_index_ = 0;
#if KLVK_ENABLE_VULKAN
    u32 image_index_ = 0;
#endif
    bool probe_ = false;
    bool configured_ = false;
    bool generated_input_record_path_ = false;
    bool frame_active_ = false;
    bool preparing_targets{};
    bool display_overlay{}, overlay_drawn{};
    bool depth_buffer_enabled_ = false;
    bool stencil_buffer_enabled_ = false;
    bool offscreen_ = false;
    bool exit_requested_ = false;
    bool replaying_ = false;
    bool replay_finished_ = false;
    SwapchainPresentMode present_mode_ = SwapchainPresentMode::PreferLowLatency;
    u64 completed_frames_ = 0;
    events::EventManager event_manager_;
    events::EventSubscription quit_subscription_;
    std::optional<RunConfig> run_config_;
    std::unique_ptr<DiagnosticRunner> diagnostic_runner_;
    std::optional<std::filesystem::path> input_record_path_;
    std::optional<std::filesystem::path> write_checkpoints_path_;
    std::unique_ptr<DiagnosticInputRecorder> input_recorder_;
    std::unique_ptr<PerfRecorder> perf_recorder_;
    std::unique_ptr<SpeedscopeExporter> speedscope_exporter_;
    std::unique_ptr<DiagnosticWindow> diagnostic_window_;
    bool embedded_diagnostics_ = false;

#if KLVK_ENABLE_VULKAN
    // Depth and stencil share one image, so either one being enabled binds it.
    [[nodiscard]] bool DepthStencilAttachmentEnabled() const
    {
        return depth_buffer_enabled_ || stencil_buffer_enabled_;
    }
#endif

    // The fixed step is exact nanoseconds, so logical time is an integer product
    // rather than an accumulated float and a replayed run lands on precisely the
    // deadlines its recording did.
    [[nodiscard]] std::optional<u64> GetFixedStepNanoseconds() const
    {
        if (replay_finished_ || !run_config_.has_value()) return std::nullopt;
        return run_config_->clock.fixed_step_ns;
    }

    [[nodiscard]] TimerDuration GetElapsedTime() const { return frame_clock_.GetElapsedTime(completed_frames_); }

    void InitTime()
    {
        frame_clock_.Initialize(
            GetFixedStepNanoseconds(),
            run_config_ ? std::span<const u64>{run_config_->clock.frame_durations_ns} : std::span<const u64>{});
    }

    void RegisterFrameStartTime()
    {
        if (diagnostic_runner_ && window_->ReplayStopRequested())
        {
#if KLVK_ENABLE_VULKAN
            if (device_context_) device_context_->WaitIdle();
#endif
            diagnostic_runner_->RestoreLiveInput();
            diagnostic_runner_.reset();
            frame_clock_.ResumeLiveTime(completed_frames_);
            replaying_ = false;
            replay_finished_ = true;
        }
        if (!replay_finished_ && run_config_ && run_config_->ResumesLiveAfterReplay() &&
            frame_clock_.HasFinishedRecordedFrames())
        {
            diagnostic_runner_->FinishInputReplay();
            frame_clock_.ResumeLiveTime(completed_frames_);
            replaying_ = false;
            replay_finished_ = true;
        }
        frame_clock_.RegisterFrameStart();
    }

    [[nodiscard]] float GetRelativeTimeSeconds() const
    {
        return frame_clock_.GetRelativeTimeSeconds(completed_frames_);
    }

    [[nodiscard]] float GetCurrentFrameStartTime() const
    {
        return frame_clock_.GetCurrentFrameStartTime(completed_frames_);
    }

    [[nodiscard]] bool ShouldLimitFramerate() const
    {
        return !run_config_ || run_config_->presentation == Presentation::Visible;
    }

    void AlignWithFramerate() { frame_clock_.AlignWithFramerate(ShouldLimitFramerate()); }

    FrameInFlight& CurrentFrame() { return frames_[frame_index_]; }

#if KLVK_ENABLE_VULKAN
    void CreateFrames()
    {
        vk::Device device = device_context_->GetDevice();
        for (FrameInFlight& frame : frames_)
        {
            const auto pool_info =
                vk::CommandPoolCreateInfo{}.setQueueFamilyIndex(device_context_->GetGraphicsQueueFamily());
            frame.command_pool = device.createCommandPoolUnique(pool_info);

            const auto allocate_info = vk::CommandBufferAllocateInfo{}
                                           .setCommandPool(frame.command_pool.get())
                                           .setLevel(vk::CommandBufferLevel::ePrimary)
                                           .setCommandBufferCount(1);
            frame.command_buffer = device.allocateCommandBuffers(allocate_info).front();

            frame.image_available = device.createSemaphoreUnique(vk::SemaphoreCreateInfo{});

            const auto fence_info = vk::FenceCreateInfo{}.setFlags(vk::FenceCreateFlagBits::eSignaled);
            frame.in_flight = device.createFenceUnique(fence_info);
        }

        CreateRenderFinishedSemaphores();
    }

    void CreateRenderFinishedSemaphores()
    {
        render_finished_.clear();
        if (!swapchain_) return;
        render_finished_.reserve(render_target_->GetImageCount());
        vk::Device device = device_context_->GetDevice();
        for (size_t index = 0; index != render_target_->GetImageCount(); ++index)
        {
            render_finished_.push_back(device.createSemaphoreUnique(vk::SemaphoreCreateInfo{}));
        }
    }

    void DestroyFrames()
    {
        render_finished_.clear();
        for (FrameInFlight& frame : frames_)
        {
            frame = {};
        }
    }

    bool RecreateSwapchain(const Application& application)
    {
        auto framebuffer_size = window_->GetFramebufferSize();
        while (framebuffer_size.x() == 0 || framebuffer_size.y() == 0)
        {
            if (application.WantsToClose()) return false;
            glfw_.WaitEvents();
            framebuffer_size = window_->GetFramebufferSize();
        }

        if (application.WantsToClose()) return false;

        ErrorHandling::Ensure(swapchain_ != nullptr, "Cannot recreate an offscreen render target");
        swapchain_->Recreate(framebuffer_size);
        CreateRenderFinishedSemaphores();
        return true;
    }

    bool auto_clear_ = true;
#endif
    ApplicationFrameClock frame_clock_;
    std::unique_ptr<KikiRenderer> ui_renderer_;
    kiki::Context ui_;
    std::optional<std::filesystem::path> layout_path_;
    TimerManager timer_manager_;
    std::unique_ptr<NativeWindows> windows_;

    State()
    {
        quit_subscription_ = event_manager_.AddEventListener(
            events::EventListenerMethodCallbacks<&State::OnApplicationQuitRequested>::CreatePtr(this));
    }

    void OnApplicationQuitRequested(const events::OnApplicationQuitRequested&) { exit_requested_ = true; }
};

Application::Application()
{
    state_ = std::make_unique<State>();
}

Application::~Application()
{
#if KLVK_ENABLE_VULKAN
    if (state_->device_context_)
    {
        state_->device_context_->WaitIdle();
    }
    if (state_->device_context_) state_->DestroyFrames();
#endif
}

void Application::RetainForFrame(std::shared_ptr<void> resource)
{
    ErrorHandling::Ensure(state_->frame_active_, "Resource retention requires an active frame");
    state_->CurrentFrame().retained.emplace_back(std::move(resource));
}

void Application::AfterFrame(std::function<void()> completed)
{
    ErrorHandling::Ensure(state_->frame_active_, "Frame callback requires an active frame");
    state_->CurrentFrame().callbacks.emplace_back(std::move(completed));
}

void Application::SetRenderingSettings(const rhi::RenderingSettings& settings)
{
    ErrorHandling::Ensure(!state_->window_, "Graphics settings must be set before startup");
    state_->settings_ = settings;
    state_->configured_ = true;
}
const rhi::RenderingSettings& Application::GetRenderingSettings() const
{
    return state_->settings_;
}
const rhi::DeviceCapabilities& Application::GetCapabilities() const
{
    return state_->capabilities_;
}
const rhi::Resolution& Application::GetResolution() const
{
    return state_->resolution_;
}
rhi::Backend Application::GetBackend() const
{
    return GetCapabilities().backend;
}
bool Application::IsOpenGL() const
{
    return GetBackend() == rhi::Backend::OpenGL;
}
u64 Application::GetFrameId() const noexcept
{
    return state_->completed_frames_;
}

void Application::InitializeBackend(rhi::Backend backend, bool hidden, bool hardware_only)
{
#if KLVK_ENABLE_VULKAN
    bool realize_hidden_x11 = false;
#endif
    if (!state_->offscreen_)
    {
#if KLVK_ENABLE_OPENGL
        if (backend == rhi::Backend::OpenGL) state_->glfw_.ConfigureForOpenGL(hidden);
#endif
#if KLVK_ENABLE_VULKAN
        if (backend == rhi::Backend::Vulkan)
        {
            realize_hidden_x11 = state_->glfw_.ConfigureForVulkan(hidden);
            ErrorHandling::Ensure(state_->glfw_.IsVulkanSupported(), "GLFW reports no Vulkan support");
        }
#endif
    }

    {
        u32 window_width = 900;
        u32 window_height = 900;
        if (state_->run_config_.has_value() && state_->run_config_->framebuffer_size.has_value())
        {
            window_width = state_->run_config_->framebuffer_size->x();
            window_height = state_->run_config_->framebuffer_size->y();
        }
        else if (!state_->offscreen_)
        {
            const edt::Vec2f scale = state_->glfw_.GetPrimaryMonitorContentScale();
            window_width = static_cast<u32>(static_cast<float>(window_width) * scale.x());
            window_height = static_cast<u32>(static_cast<float>(window_height) * scale.y());
        }

        if (state_->offscreen_)
        {
            state_->window_ = Window::CreateOffscreen(*this, window_width, window_height);
        }
        else
        {
            state_->window_ = std::make_unique<Window>(*this, window_width, window_height);
        }
    }
    if (state_->run_config_ && !state_->input_record_path_)
    {
        const RunConfig& config = *state_->run_config_;
        state_->replaying_ = state_->replaying_ || !config.input.empty() || !config.dialogs.empty() ||
                             !config.clock.frame_durations_ns.empty();
        if (state_->replaying_)
        {
            state_->window_->SetPlatformInputEnabled(false);
            state_->window_->SeedCursor(config.initial_cursor_position);
            if (config.presentation == Presentation::Visible) state_->window_->EnableReplayControls();
        }
    }
    if (state_->run_config_.has_value() && state_->run_config_->framebuffer_size.has_value())
    {
        state_->window_->SetFixedFramebufferSize(*state_->run_config_->framebuffer_size);
    }
#if KLVK_ENABLE_VULKAN
    if (realize_hidden_x11)
    {
        state_->glfw_.ShowWindow(*state_->window_);
        state_->glfw_.PollEvents();
        if (state_->run_config_->framebuffer_size.has_value())
        {
            state_->window_->SetFramebufferSize(*state_->run_config_->framebuffer_size);
        }
    }
#endif

    const auto requirements = GetGraphicsRequirements();
#if KLVK_ENABLE_OPENGL
    if (backend == rhi::Backend::OpenGL)
    {
        state_->gl_ =
            std::make_unique<gl::Context>(*state_->window_, GetRenderingSettings(), requirements, hardware_only);
        state_->capabilities_ = state_->gl_->Capabilities();
        state_->resolution_ = rhi::Resolve(GetCapabilities(), GetRenderingSettings(), requirements);
        if (!GetResolution().accepted) throw std::runtime_error(GetResolution().error);
        if (hardware_only && GetCapabilities().software) throw std::runtime_error("only software OpenGL available");
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    DeviceContext::Settings options;
    options.rendering = GetRenderingSettings();
    options.requirements = requirements;
    options.accept_adapter = [&](const rhi::DeviceCapabilities& caps)
    {
        state_->resolution_ = rhi::Resolve(caps, GetRenderingSettings(), requirements);
        return (!hardware_only || !caps.software) && GetResolution().accepted && AcceptVulkanAdapter(caps);
    };
    state_->device_context_ =
        std::make_unique<DeviceContext>(state_->offscreen_ ? nullptr : state_->window_.get(), options);
    state_->capabilities_ = state_->device_context_->GetCapabilities();
    state_->resolution_ = rhi::Resolve(GetCapabilities(), GetRenderingSettings(), requirements);
    if (!GetResolution().accepted) throw std::runtime_error(GetResolution().error);
    if (state_->probe_) return;
    state_->device_context_->InitializeShaderCache(GetShaderDir());
    if (state_->offscreen_)
    {
        state_->render_target_ = std::make_unique<OffscreenRenderTarget>(
            *state_->device_context_,
            state_->window_->GetFramebufferSize(),
            kFramesInFlight);
    }
    else
    {
        const vk::ImageUsageFlags diagnostic_usage =
            state_->run_config_.has_value() &&
                    (!state_->run_config_->captures.empty() || state_->run_config_->video.has_value() ||
                     state_->run_config_->checkpoints.has_value())
                ? vk::ImageUsageFlagBits::eTransferSrc
                : vk::ImageUsageFlags{};
        auto swapchain = std::make_unique<Swapchain>(
            *state_->device_context_,
            state_->device_context_->GetSurface(),
            state_->window_->GetFramebufferSize(),
            diagnostic_usage,
            state_->present_mode_);
        state_->swapchain_ = swapchain.get();
        state_->render_target_ = std::move(swapchain);
        if (state_->run_config_.has_value() && state_->run_config_->framebuffer_size.has_value())
        {
            const auto requested = *state_->run_config_->framebuffer_size;
            const vk::Extent2D actual = state_->render_target_->GetExtent();
            ErrorHandling::Ensure(
                actual.width == requested.x() && actual.height == requested.y(),
                "Vulkan surface extent is {}x{}, but the run requested {}x{}",
                actual.width,
                actual.height,
                requested.x(),
                requested.y());
        }
    }
    if (realize_hidden_x11) state_->glfw_.HideWindow(*state_->window_);
    state_->CreateFrames();
#endif
}

void Application::Initialize()
{
    const auto executable = os::GetExecutablePath();
    state_->executable_dir_ = executable.parent_path();

    InitializeReflectionTypes();

    state_->offscreen_ =
        state_->run_config_.has_value() && state_->run_config_->presentation == Presentation::Offscreen;
    const bool hidden = state_->run_config_.has_value() && state_->run_config_->presentation == Presentation::Hidden;
    const auto required = GetGraphicsRequirements().backend;
    const auto requested = state_->settings_.backend;
    using enum rhi::Backend;
    const auto preference = requested == Auto ? required : requested;
    if (preference != Auto && !rhi::IsBackendBuilt(preference))
    {
        throw std::runtime_error(
            preference == Vulkan ? "klvk was built without Vulkan support" : "klvk was built without OpenGL support");
    }
    if (required != Auto && requested != Auto && required != requested)
    {
        throw std::runtime_error(
            fmt::format("Application requires {}, requested {}", rhi::Name(required), rhi::Name(requested)));
    }
    if (!state_->offscreen_) state_->glfw_.Initialize();
    std::string failures;
    auto attempt = [&](rhi::Backend api, bool hardware_only)
    {
        if (!rhi::IsBackendBuilt(api)) return false;
        try
        {
            InitializeBackend(api, hidden, hardware_only);
            return true;
        }
        catch (const std::exception& error)
        {
            failures += fmt::format(
                "\n{}{}: {} {}",
                rhi::Name(api),
                hardware_only ? " hardware" : "",
                error.what(),
                api == Vulkan ? state_->resolution_.error : std::string{});
#if KLVK_ENABLE_VULKAN
            state_->DestroyFrames();
            state_->swapchain_ = nullptr;
            state_->render_target_.reset();
            state_->device_context_.reset();
#endif
#if KLVK_ENABLE_OPENGL
            state_->gl_.reset();
#endif
            state_->window_.reset();
            state_->resolution_ = {};
            state_->capabilities_ = {};
            return false;
        }
    };
    const bool ready = preference != Auto ? attempt(preference, false)
                                          : attempt(Vulkan, true) || attempt(OpenGL, true) || attempt(Vulkan, false) ||
                                                attempt(OpenGL, false);
    if (!ready) throw std::runtime_error("Graphics initialisation failed" + failures);
    if (state_->probe_) return;
    if (state_->run_config_)
    {
        state_->run_config_->rendering = state_->settings_;
        state_->run_config_->rendering->backend = GetBackend();
    }

    state_->ui_.SetDefaultStyle(
        KikiStyleSchema{}.Load(GetContentDir() / "kiki" / "style.json", KikiStyleMode::Complete));
    state_->ui_renderer_ = std::make_unique<KikiRenderer>(*this);
    state_->ui_.SetFont(*state_->ui_renderer_);
    if (!state_->run_config_ || (state_->input_record_path_ && state_->run_config_->initial_kiki_settings.empty()))
    {
        state_->layout_path_ = executable;
        *state_->layout_path_ += ".kiki";
        ErrorHandling::InvokeAndCatchAll(
            [&]
            {
                if (std::filesystem::exists(*state_->layout_path_))
                {
                    state_->ui_.LoadSettings(Filesystem::ReadTextFile(*state_->layout_path_));
                }
            });
    }

    if (!state_->offscreen_) state_->glfw_.ConfigureUi(*state_->window_);

    if (!state_->run_config_ || state_->run_config_->show_diagnostic_window)
    {
        const std::filesystem::path output_root = state_->executable_dir_ / "perf-recordings";
        const std::string output_name = fmt::format("klvk-profile-{}", os::GetProcessId());
        std::filesystem::path output_directory = output_root / output_name;
        for (size_t sequence = 2; std::filesystem::exists(output_directory); ++sequence)
        {
            output_directory = output_root / fmt::format("{}-{}", output_name, sequence);
        }
        state_->perf_recorder_ = std::make_unique<PerfRecorder>(PerfRecorder::Config{
            .output_directory = std::move(output_directory),
        });
        state_->speedscope_exporter_ = std::make_unique<SpeedscopeExporter>();
        state_->diagnostic_window_ =
            std::make_unique<DiagnosticWindow>(*state_->perf_recorder_, *state_->speedscope_exporter_);
    }

    state_->InitTime();
}

void Application::Run()
{
    RunImpl();
}

void Application::RunImpl()
{
#if KLVK_ENABLE_VULKAN
    bool device_needs_emergency_wait = true;
    auto wait_for_device_on_failure = edt::OnScopeLeave(
        [this, &device_needs_emergency_wait]
        {
            if (device_needs_emergency_wait && state_->device_context_)
            {
                state_->device_context_->WaitIdleNoexcept();
            }
        });
#endif
    Initialize();
    if (state_->run_config_ && !state_->run_config_->initial_kiki_settings.empty())
    {
        state_->ui_.LoadSettings(state_->run_config_->initial_kiki_settings);
    }
    if (state_->run_config_ && !state_->input_record_path_)
    {
        if (state_->run_config_->framebuffer_size.has_value())
        {
            state_->window_->SetFramebufferSize(*state_->run_config_->framebuffer_size);
#if KLVK_ENABLE_VULKAN
            const auto framebuffer_size = state_->window_->GetFramebufferSize();
            const vk::Extent2D target_extent = state_->swapchain_ ? state_->swapchain_->GetExtent() : vk::Extent2D{};
            if (state_->swapchain_ &&
                (target_extent.width != framebuffer_size.x() || target_extent.height != framebuffer_size.y()))
            {
                state_->RecreateSwapchain(*this);
            }
#endif
        }
        state_->InitTime();
        state_->completed_frames_ = 0;
        state_->diagnostic_runner_ = std::make_unique<DiagnosticRunner>(
            *state_->run_config_,
            kFramesInFlight,
            state_->event_manager_,
            *state_->window_);
    }
    if (state_->input_record_path_.has_value())
    {
        state_->input_recorder_ = std::make_unique<DiagnosticInputRecorder>(
            *state_->input_record_path_,
            state_->event_manager_,
            state_->window_->GetCursorPos());
    }
    MainLoop();
    if (state_->perf_recorder_) state_->perf_recorder_->Finish();

#if KLVK_ENABLE_VULKAN
    // Make the device idle before returning, while the application object - and
    // any Vulkan resources it owns as members - are still alive. This is what
    // lets applications keep pipelines, layouts and descriptor sets as owning members
    // and rely on their destructors instead of writing an
    // explicit teardown that waits and destroys each handle by hand.
    if (state_->device_context_) state_->device_context_->WaitIdle();
    device_needs_emergency_wait = false;
#endif
    for (size_t i = 0; i < kFramesInFlight; ++i)
    {
        state_->frames_[(state_->frame_index_ + i) % kFramesInFlight].Complete();
    }
    if (state_->diagnostic_runner_)
    {
        state_->diagnostic_runner_->ProcessAllCompleted();
        if (state_->write_checkpoints_path_.has_value())
        {
            RunConfig blessed = *state_->run_config_;
            if (blessed.video && blessed.video->generated_path) blessed.video.reset();
            blessed.checkpoints->expected = state_->diagnostic_runner_->GetCheckpoints();
            Filesystem::WriteFile(
                *state_->write_checkpoints_path_,
                klvk::AsBytes(RunConfigToJson(blessed).dump(2) + "\n"));
            fmt::println(
                "klvk: wrote {} checkpoint hash(es) to {}",
                blessed.checkpoints->expected.size(),
                state_->write_checkpoints_path_->string());
        }
        state_->diagnostic_runner_->EnsureComplete();
    }
    if (state_->input_recorder_)
    {
        auto recorded = state_->settings_;
        recorded.backend = GetBackend();
        state_->input_recorder_->RecordRendering(recorded);
        state_->input_recorder_->Write(
            state_->window_->GetFramebufferSize(),
            state_->GetFixedStepNanoseconds(),
            state_->run_config_.has_value() ? state_->run_config_->application : nlohmann::json::object(),
            state_->executable_dir_,
            state_->generated_input_record_path_);
    }
    if (state_->layout_path_)
    {
        ErrorHandling::InvokeAndCatchAll(
            [&]
            {
                auto temporary = *state_->layout_path_;
                temporary += fmt::format(".{}.tmp", os::GetProcessId());
                Filesystem::WriteFile(temporary, AsBytes(state_->ui_.SaveSettings()));
                Filesystem::InstallFileAtomically(temporary, *state_->layout_path_);
            });
    }
}

void Application::RunWithArguments(int argc, char** argv, VideoEncodingDevice default_video_device)
{
    RunWithArguments(ParseRunArguments(argc, argv, nullptr, default_video_device));
}

void Application::RunWithArguments(RunArguments arguments)
{
    if (!arguments.help.empty())
    {
        fmt::print("{}", arguments.help);
        return;
    }
    state_->run_config_ = std::move(arguments.config);
    try
    {
        if (arguments.safe_graphics)
        {
            SetRenderingSettings({});
        }
        else if (state_->run_config_ && state_->run_config_->rendering)
        {
            SetRenderingSettings(*state_->run_config_->rendering);
        }
        else if (arguments.rendering_path)
        {
            SetRenderingSettings(rhi::LoadSettings(*arguments.rendering_path));
        }
        else if (!state_->configured_)
        {
            const auto executable = os::GetExecutablePath();
            state_->executable_dir_ = executable.parent_path();
            const auto file = GetContentDir() / "rendering" / (executable.stem().string() + ".json");
            if (std::filesystem::exists(file)) SetRenderingSettings(rhi::LoadSettings(file));
        }
        if (arguments.api) state_->settings_.backend = *arguments.api;
        for (const auto& [feature, policy] : arguments.feature_overrides) state_->settings_[feature] = policy;
        if (arguments.graphics_probe)
        {
            state_->probe_ = true;
            state_->run_config_.emplace().presentation = Presentation::Offscreen;
            Application::Initialize();
            fmt::println("{}", rhi::DescribeDevice(GetCapabilities(), GetResolution(), arguments.graphics_json));
            return;
        }
    }
    catch (const std::exception& error)
    {
        if (arguments.graphics_json)
        {
            fmt::println("{}", nlohmann::json{{"version", 1}, {"accepted", false}, {"error", error.what()}}.dump());
        }
        throw;
    }
    state_->input_record_path_ = std::move(arguments.input_record_path);
    state_->generated_input_record_path_ = arguments.generated_input_record_path;
    state_->write_checkpoints_path_ = std::move(arguments.write_checkpoints_path);
    state_->replaying_ = arguments.replay;
    Run();
}

void Application::BeginUi(edt::Vec2<u32> size)
{
    state_->frame_size_ = size;
    state_->frame_active_ = true;

    if (state_->input_recorder_)
    {
        if (state_->completed_frames_ == 0)
        {
            state_->input_recorder_->RecordInitialUi(state_->ui_.SaveSettings(), state_->diagnostic_window_ != nullptr);
        }
        state_->input_recorder_->RecordFrameDuration(state_->frame_clock_.GetLastFrameDurationNanoseconds());
    }
    if (state_->diagnostic_runner_)
    {
        state_->diagnostic_runner_->AdvanceInput(state_->completed_frames_ + 1, state_->GetElapsedTime());
    }

    // Recorder finalisation must also progress when an embedded tab is hidden.
    if (state_->perf_recorder_) state_->perf_recorder_->Update();
    if (state_->window_->Drawable()) state_->ui_.BeginFrame(size.Cast<float>(), GetLastFrameDurationSeconds());
}

void Application::PrepareTargets()
{
    state_->preparing_targets = true;
    BeforeSwapchainRender();
    state_->preparing_targets = false;
    if (state_->target_owner) throw std::logic_error("Unfinished target pass");
}

void Application::CheckTargetAccess() const
{
    if (!state_->preparing_targets || state_->target_owner)
    {
        throw std::logic_error("Target operation requires BeforeSwapchainRender outside a pass");
    }
}

void Application::CheckDisplayUpload() const
{
    if (!state_->display_overlay) CheckTargetAccess();
}

void Application::BeginOverlay(const void* destination)
{
    if (destination)
    {
        if (state_->overlay_target != destination)
        {
            throw std::logic_error("Kiki requires a matching RGBA8 overlay pass");
        }
        state_->overlay_drawn = true;
    }
    else if (
        !state_->display_overlay && (!state_->frame_active_ || state_->preparing_targets ||
                                     state_->depth_buffer_enabled_ || state_->stencil_buffer_enabled_))
    {
        throw std::logic_error("Kiki requires a colour-only display pass");
    }
}
void Application::CheckDrawAccess(const rhi::Graphics& graphics) const
{
    if (state_->overlay_drawn) throw std::logic_error("End the Kiki overlay before issuing more graphics draws");
    if (state_->preparing_targets && state_->target_owner != &graphics)
    {
        throw std::logic_error("Draw through the graphics instance that began this target");
    }
}
void Application::SetTargetOwner(const rhi::Graphics* owner, const void* overlay)
{
    state_->overlay_target = overlay;
    state_->overlay_drawn = false;
    state_->target_owner = owner;
}

bool Application::CanOpenWindows() const noexcept
{
    if (!state_->ui_renderer_ || state_->input_record_path_ || state_->offscreen_ || state_->replaying_) return false;
    const auto& run = state_->run_config_;
    return !run ||
           (run->presentation == Presentation::Visible && run->captures.empty() && !run->video && !run->checkpoints);
}

Window& Application::OpenWindow(std::string_view title, edt::Vec2<u32> size)
{
    if (state_->frame_active_ || !CanOpenWindows())
    {
        throw std::logic_error("Window creation requires an interactive frame boundary");
    }
    if (state_->windows_) return state_->windows_->Open(title, size);
    auto windows = std::make_unique<NativeWindows>(*this);
#if KLVK_ENABLE_VULKAN
    if (state_->device_context_)
    {
        state_->device_context_->WaitIdle();
        windows->Attach(*state_->swapchain_);
    }
#endif
#if KLVK_ENABLE_OPENGL
    if (state_->gl_) windows->Attach(*state_->gl_);
#endif
    auto& window = windows->Open(title, size);
    state_->windows_ = std::move(windows);
    return window;
}

void Application::CloseWindow(Window& window)
{
    if (state_->frame_active_ || !state_->windows_) throw std::logic_error("Close secondary windows between frames");
    state_->windows_->Close(window);
}

void Application::PreTick()
{
    if (state_->windows_)
    {
        auto& frame = state_->CurrentFrame();
#if KLVK_ENABLE_VULKAN
        if (state_->device_context_)
        {
            const auto device = state_->device_context_->GetDevice();
            VulkanCheck(device.waitForFences(frame.in_flight.get(), true, std::numeric_limits<u64>::max()));
            device.resetCommandPool(frame.command_pool.get());
            frame.command_buffer.begin(
                vk::CommandBufferBeginInfo{}.setFlags(vk::CommandBufferUsageFlagBits::eOneTimeSubmit));
        }
#endif
        frame.Complete();
        BeginUi(state_->windows_->Begin());
        PrepareTargets();
        return;
    }

    // Recreate the swapchain when the window size changes. Cannot rely on
    // vk::Result::eErrorOutOfDateKHR alone: on Wayland the compositor silently
    // stretches the presented image instead of invalidating the swapchain.
    {
        if (!state_->replay_finished_ && state_->run_config_.has_value() &&
            state_->run_config_->framebuffer_size.has_value())
        {
            state_->window_->SetFramebufferSize(*state_->run_config_->framebuffer_size);
        }
        auto framebuffer_size = state_->window_->GetFramebufferSize();
#if KLVK_ENABLE_OPENGL
        if (state_->gl_)
        {
            while (!framebuffer_size.x() || !framebuffer_size.y())
            {
                if (WantsToClose()) return;
                state_->glfw_.WaitEvents();
                framebuffer_size = state_->window_->GetFramebufferSize();
            }
            state_->CurrentFrame().Complete();
            state_->gl_->BeginFrame(framebuffer_size, state_->clear_color_);
            BeginUi(framebuffer_size);
            PrepareTargets();
            return;
        }
#endif
#if KLVK_ENABLE_VULKAN
        const vk::Extent2D extent = state_->render_target_->GetExtent();
        if (state_->swapchain_ && (framebuffer_size.x() != extent.width || framebuffer_size.y() != extent.height))
        {
            if (!state_->RecreateSwapchain(*this)) return;
        }
#endif
    }

#if KLVK_ENABLE_VULKAN
    auto& frame = state_->CurrentFrame();
    vk::Device device = state_->device_context_->GetDevice();

    const std::array fences{frame.in_flight.get()};
    const vk::Result wait_result = device.waitForFences(fences, true, std::numeric_limits<u64>::max());
    if (wait_result == vk::Result::eTimeout)
    {
        ErrorHandling::Ensure(false, "Timed out waiting for the frame fence");
    }
    VulkanCheck(wait_result);
    frame.Complete();
    if (state_->diagnostic_runner_) state_->diagnostic_runner_->ProcessCompletedFrame(state_->frame_index_);

    // Acquire the next swapchain image. Offscreen images map one-to-one to
    // frame-in-flight slots and therefore need no presentation semaphore.
    if (!state_->swapchain_)
    {
        state_->image_index_ = static_cast<u32>(state_->frame_index_);
    }
    else
    {
        for (;;)
        {
            const auto outcome = device.acquireNextImageKHR(
                state_->swapchain_->GetHandle(),
                std::numeric_limits<u64>::max(),
                frame.image_available.get());
            if (outcome.result == vk::Result::eSuccess || outcome.result == vk::Result::eSuboptimalKHR)
            {
                state_->image_index_ = outcome.value;
                break;
            }
            if (outcome.result == vk::Result::eErrorOutOfDateKHR)
            {
                if (!state_->RecreateSwapchain(*this)) return;
                continue;
            }
            ErrorHandling::Ensure(
                outcome.result != vk::Result::eNotReady,
                "No swapchain image was ready despite an infinite acquisition timeout");
            ErrorHandling::Ensure(
                outcome.result != vk::Result::eTimeout,
                "Timed out acquiring a swapchain image despite an infinite timeout");
            VulkanCheck(outcome.result);
        }
    }

    device.resetFences(fences);
    device.resetCommandPool(frame.command_pool.get());

    const auto begin_info = vk::CommandBufferBeginInfo{}.setFlags(vk::CommandBufferUsageFlagBits::eOneTimeSubmit);
    frame.command_buffer.begin(begin_info);
    const auto extent = state_->render_target_->GetExtent();
    BeginUi({extent.width, extent.height});
    PrepareTargets();

    // undefined -> color attachment
    {
        const auto range = vk::ImageSubresourceRange{}
                               .setAspectMask(vk::ImageAspectFlagBits::eColor)
                               .setLevelCount(1)
                               .setLayerCount(1);
        const std::array barriers{vk::ImageMemoryBarrier2{}
                                      .setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                                      .setSrcAccessMask(vk::AccessFlagBits2::eNone)
                                      .setDstStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                                      .setDstAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite)
                                      .setOldLayout(vk::ImageLayout::eUndefined)
                                      .setNewLayout(vk::ImageLayout::eColorAttachmentOptimal)
                                      .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
                                      .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
                                      .setImage(state_->render_target_->GetImage(state_->image_index_))
                                      .setSubresourceRange(range)};
        frame.command_buffer.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barriers));
    }

    const vk::Format depth_stencil_format = state_->render_target_->GetDepthStencilFormat();
    if (state_->DepthStencilAttachmentEnabled())
    {
        const auto range = vk::ImageSubresourceRange{}
                               .setAspectMask(DepthStencilAspectMask(depth_stencil_format))
                               .setLevelCount(1)
                               .setLayerCount(1);
        const std::array barriers{
            vk::ImageMemoryBarrier2{}
                .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(vk::AccessFlagBits2::eNone)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                    vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
                .setOldLayout(vk::ImageLayout::eUndefined)
                .setNewLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
                .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
                .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
                .setImage(state_->render_target_->GetDepthImage(state_->image_index_))
                .setSubresourceRange(range)};
        frame.command_buffer.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barriers));
    }

    const auto& c = state_->clear_color_;
    const vk::ClearValue color_clear{vk::ClearColorValue{std::array{c.x(), c.y(), c.z(), c.w()}}};
    const std::array color_attachments{
        vk::RenderingAttachmentInfo{}
            .setImageView(state_->render_target_->GetImageView(state_->image_index_))
            .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setLoadOp(state_->auto_clear_ ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eLoad)
            .setStoreOp(vk::AttachmentStoreOp::eStore)
            .setClearValue(color_clear)};
    // Single objects behind pDepthAttachment / pStencilAttachment - no count field,
    // so no arrays. Both name the same view: the planes live in one image.
    const vk::ImageView depth_stencil_view = state_->DepthStencilAttachmentEnabled()
                                                 ? state_->render_target_->GetDepthImageView(state_->image_index_)
                                                 : nullptr;
    const vk::ClearValue depth_clear{vk::ClearDepthStencilValue{1.f, 0}};
    const vk::ClearValue stencil_clear{vk::ClearDepthStencilValue{0.f, 0}};
    const auto depth_attachment = vk::RenderingAttachmentInfo{}
                                      .setImageView(depth_stencil_view)
                                      .setImageLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
                                      .setLoadOp(vk::AttachmentLoadOp::eClear)
                                      .setStoreOp(vk::AttachmentStoreOp::eDontCare)
                                      .setClearValue(depth_clear);
    const auto stencil_attachment = vk::RenderingAttachmentInfo{}
                                        .setImageView(depth_stencil_view)
                                        .setImageLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
                                        .setLoadOp(vk::AttachmentLoadOp::eClear)
                                        .setStoreOp(vk::AttachmentStoreOp::eDontCare)
                                        .setClearValue(stencil_clear);
    const auto rendering_info =
        vk::RenderingInfo{}
            .setRenderArea(vk::Rect2D{{0, 0}, extent})
            .setLayerCount(1)
            .setColorAttachments(color_attachments)
            .setPDepthAttachment(state_->depth_buffer_enabled_ ? &depth_attachment : nullptr)
            .setPStencilAttachment(state_->stencil_buffer_enabled_ ? &stencil_attachment : nullptr);
    frame.command_buffer.beginRendering(rendering_info);

    // GL-style viewport (y up) so view matrices keep working unchanged after the klgl port.
    const std::array viewports{vk::Viewport{
        0.f,
        static_cast<float>(extent.height),
        static_cast<float>(extent.width),
        -static_cast<float>(extent.height),
        0.f,
        1.f}};
    frame.command_buffer.setViewport(0, viewports);
    const std::array scissors{vk::Rect2D{{0, 0}, extent}};
    frame.command_buffer.setScissor(0, scissors);
#endif
}

void Application::Tick() {}

void Application::PostTick()
{
    if (state_->diagnostic_runner_)
    {
        state_->diagnostic_runner_->Advance(state_->completed_frames_ + 1, state_->GetElapsedTime());
    }
    const bool capture_without_ui = state_->diagnostic_runner_ && state_->diagnostic_runner_->NeedsReadback(false);

    if (state_->window_->Drawable() && state_->diagnostic_window_ && !state_->embedded_diagnostics_)
    {
        state_->diagnostic_window_->Draw(state_->ui_, state_->replaying_);
    }
    if (state_->replaying_ && state_->run_config_->presentation == Presentation::Visible)
    {
        state_->ui_.Overlay("REPLAY - Esc to stop");
    }

    if (state_->windows_)
    {
        state_->display_overlay = true;
        state_->windows_->Present(state_->clear_color_);
        state_->display_overlay = false;
#if KLVK_ENABLE_VULKAN
        if (state_->device_context_) state_->windows_->Submit(state_->CurrentFrame().in_flight.get());
#endif
        state_->frame_active_ = false;
    }
    else
    {
        const auto& drawings = state_->ui_.EndFrame();
#if KLVK_ENABLE_OPENGL
        if (state_->gl_)
        {
            // A resize during Tick takes effect at the next BeginFrame.
            const auto size = state_->frame_size_;
            if (capture_without_ui) state_->diagnostic_runner_->RecordRgba(false, size, state_->gl_->Readback());
            state_->display_overlay = true;
            state_->ui_renderer_->Upload(drawings);
            state_->ui_renderer_->Render();
            state_->display_overlay = false;
            if (state_->diagnostic_runner_ && state_->diagnostic_runner_->NeedsReadback(true))
            {
                state_->diagnostic_runner_->RecordRgba(true, size, state_->gl_->Readback());
            }
            state_->gl_->EndFrame();
            state_->frame_active_ = false;
        }
#endif
#if KLVK_ENABLE_VULKAN
        if (state_->device_context_) SubmitVulkan(drawings, capture_without_ui);
#endif
    }
    ++state_->completed_frames_;
    state_->frame_index_ = (state_->frame_index_ + 1) % kFramesInFlight;
    // Events arrive during PollEvents and are first observable by the tick that
    // follows, so they belong to the next frame.
    if (state_->input_recorder_) state_->input_recorder_->BeginFrame(state_->completed_frames_ + 1);
    if (!state_->offscreen_) state_->glfw_.PollEvents();
}

#if KLVK_ENABLE_VULKAN
void Application::SubmitVulkan(const kiki::DrawList& drawings, bool capture_without_ui)
{
    auto& frame = state_->CurrentFrame();
    frame.command_buffer.endRendering();
    if (capture_without_ui)
    {
        const bool recorded = state_->diagnostic_runner_->RecordReadback(
            *state_->device_context_,
            frame.command_buffer,
            state_->frame_index_,
            false,
            state_->render_target_->GetImage(state_->image_index_),
            state_->render_target_->GetFormat(),
            state_->render_target_->GetExtent(),
            vk::ImageLayout::eColorAttachmentOptimal);
        ErrorHandling::Ensure(recorded, "A due pre-UI diagnostic capture was not recorded");
    }
    state_->display_overlay = true;
    state_->ui_renderer_->Upload(drawings);
    if (capture_without_ui || state_->ui_renderer_->GetDrawCallCount() != 0)
    {
        if (!capture_without_ui)
        {
            const auto dependency =
                vk::MemoryBarrier2{}
                    .setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                    .setSrcAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite)
                    .setDstStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                    .setDstAccessMask(
                        vk::AccessFlagBits2::eColorAttachmentRead | vk::AccessFlagBits2::eColorAttachmentWrite);
            frame.command_buffer.pipelineBarrier2(vk::DependencyInfo{}.setMemoryBarriers(dependency));
        }
        const std::array color_attachments{vk::RenderingAttachmentInfo{}
                                               .setImageView(state_->render_target_->GetImageView(state_->image_index_))
                                               .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
                                               .setLoadOp(vk::AttachmentLoadOp::eLoad)
                                               .setStoreOp(vk::AttachmentStoreOp::eStore)};
        const auto rendering_info = vk::RenderingInfo{}
                                        .setRenderArea(vk::Rect2D{{0, 0}, state_->render_target_->GetExtent()})
                                        .setLayerCount(1)
                                        .setColorAttachments(color_attachments);
        frame.command_buffer.beginRendering(rendering_info);
        state_->ui_renderer_->Render();

        frame.command_buffer.endRendering();
    }

    state_->display_overlay = false;
    const bool captured_with_ui =
        state_->diagnostic_runner_ &&
        state_->diagnostic_runner_->RecordReadback(
            *state_->device_context_,
            frame.command_buffer,
            state_->frame_index_,
            true,
            state_->render_target_->GetImage(state_->image_index_),
            state_->render_target_->GetFormat(),
            state_->render_target_->GetExtent(),
            state_->swapchain_ ? vk::ImageLayout::ePresentSrcKHR : vk::ImageLayout::eColorAttachmentOptimal);

    // color attachment -> present when capture did not already perform that transition.
    if (state_->swapchain_ && !captured_with_ui)
    {
        const auto range = vk::ImageSubresourceRange{}
                               .setAspectMask(vk::ImageAspectFlagBits::eColor)
                               .setLevelCount(1)
                               .setLayerCount(1);
        const std::array barriers{vk::ImageMemoryBarrier2{}
                                      .setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                                      .setSrcAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite)
                                      .setDstStageMask(vk::PipelineStageFlagBits2::eNone)
                                      .setDstAccessMask(vk::AccessFlagBits2::eNone)
                                      .setOldLayout(vk::ImageLayout::eColorAttachmentOptimal)
                                      .setNewLayout(vk::ImageLayout::ePresentSrcKHR)
                                      .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
                                      .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
                                      .setImage(state_->render_target_->GetImage(state_->image_index_))
                                      .setSubresourceRange(range)};
        frame.command_buffer.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barriers));
    }

    frame.command_buffer.end();
    state_->frame_active_ = false;

    const std::array command_buffer_infos{vk::CommandBufferSubmitInfo{}.setCommandBuffer(frame.command_buffer)};
    vk::Semaphore render_finished = nullptr;
    if (state_->swapchain_)
    {
        render_finished = state_->render_finished_[state_->image_index_].get();
        const std::array wait_infos{vk::SemaphoreSubmitInfo{}
                                        .setSemaphore(frame.image_available.get())
                                        .setStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)};
        const std::array signal_infos{vk::SemaphoreSubmitInfo{}
                                          .setSemaphore(render_finished)
                                          .setStageMask(vk::PipelineStageFlagBits2::eAllCommands)};
        const std::array submit_infos{vk::SubmitInfo2{}
                                          .setWaitSemaphoreInfos(wait_infos)
                                          .setCommandBufferInfos(command_buffer_infos)
                                          .setSignalSemaphoreInfos(signal_infos)};
        state_->device_context_->GetGraphicsQueue().submit2(submit_infos, frame.in_flight.get());
    }
    else
    {
        const std::array submit_infos{vk::SubmitInfo2{}.setCommandBufferInfos(command_buffer_infos)};
        state_->device_context_->GetGraphicsQueue().submit2(submit_infos, frame.in_flight.get());
    }

    if (state_->swapchain_)
    {
        const std::array wait_semaphores{render_finished};
        const std::array swapchains{state_->swapchain_->GetHandle()};
        // pImageIndices has no count of its own - it is parallel to pSwapchains.
        const std::array image_indices{state_->image_index_};
        const auto present_info = vk::PresentInfoKHR{}
                                      .setWaitSemaphores(wait_semaphores)
                                      .setSwapchains(swapchains)
                                      .setPImageIndices(image_indices.data());
        const vk::Result result = state_->device_context_->GetGraphicsQueue().presentKHR(present_info);
        if (result == vk::Result::eErrorOutOfDateKHR || result == vk::Result::eSuboptimalKHR)
        {
            state_->RecreateSwapchain(*this);
        }
        else
        {
            VulkanCheck(result);
        }
    }
}
#endif

void Application::MainLoop()
{
    while (!WantsToClose())
    {
        BetweenFrames();
        state_->RegisterFrameStartTime();
        PreTick();
        if (!state_->frame_active_ && WantsToClose()) break;
        [[maybe_unused]] const u64 timer_callback_count =
            state_->timer_manager_.Advance(state_->GetElapsedTime(), state_->completed_frames_ + 1);
        Tick();
        PostTick();
        state_->AlignWithFramerate();
    }
}

void Application::InitializeReflectionTypes()
{
    RegisterReflectionTypes();
}

bool Application::WantsToClose() const
{
    return state_->exit_requested_ || state_->window_->ShouldClose();
}

bool Application::EmbedDiagnostics()
{
    state_->embedded_diagnostics_ = state_->diagnostic_window_ != nullptr;
    return state_->embedded_diagnostics_;
}

void Application::DrawDiagnostics()
{
    if (state_->embedded_diagnostics_) state_->diagnostic_window_->DrawContents(state_->ui_, state_->replaying_);
}

kiki::Context& Application::GetUi()
{
    return state_->ui_;
}

const kiki::Context& Application::GetUi() const
{
    return state_->ui_;
}

KikiRenderer& Application::GetUiRenderer()
{
    return *state_->ui_renderer_;
}

Window& Application::GetWindow()
{
    return *state_->window_;
}

const Window& Application::GetWindow() const
{
    return *state_->window_;
}

const std::filesystem::path& Application::GetExecutableDir() const
{
    return state_->executable_dir_;
}

std::filesystem::path Application::GetContentDir() const
{
    return GetExecutableDir() / "content";
}

std::filesystem::path Application::GetShaderDir() const
{
    return GetContentDir() / "shaders";
}

const nlohmann::json* Application::GetRunApplicationConfig() const noexcept
{
    return state_->run_config_.has_value() ? &state_->run_config_->application : nullptr;
}

bool Application::CanRestartInteractively() const noexcept
{
    if (state_->input_record_path_ || state_->replaying_ || state_->replay_finished_) return false;
    if (!state_->run_config_) return true;
    const auto& run = *state_->run_config_;
    return run.presentation == Presentation::Visible && !run.HasExitCondition() && run.input.empty() &&
           run.dialogs.empty() && run.clock.frame_durations_ns.empty() && run.captures.empty() && !run.checkpoints &&
           !run.video;
}

std::optional<u64> Application::GetRunExitFrame() const noexcept
{
    if (state_->replay_finished_ || !state_->run_config_.has_value()) return std::nullopt;
    return state_->run_config_->exit.frame;
}

std::optional<std::filesystem::path> Application::OpenFileDialog(
    std::string_view title,
    std::span<const FileDialog::Filter> filters,
    const std::filesystem::path& default_path)
{
    return AnswerFileDialog([&] { return FileDialog::Open(title, filters, default_path); });
}

std::optional<std::filesystem::path> Application::SaveFileDialog(
    std::string_view title,
    std::span<const FileDialog::Filter> filters,
    const std::filesystem::path& default_path)
{
    return AnswerFileDialog([&] { return FileDialog::Save(title, filters, default_path); });
}

std::optional<std::filesystem::path> Application::AnswerFileDialog(
    const std::function<std::optional<std::filesystem::path>()>& ask)
{
    // A replay must not put a dialog on screen: it may have no display at all,
    // and an answer that came from a person is not reproducible anyway.
    if (state_->diagnostic_runner_ && (state_->replaying_ || state_->diagnostic_runner_->AnswersDialogs()))
    {
        return state_->diagnostic_runner_->TakeDialogAnswer();
    }

    auto answer = ask();
    if (state_->input_recorder_) state_->input_recorder_->RecordDialog(answer, GetExecutableDir());

    return answer;
}

float Application::GetTimeSeconds() const
{
    return state_->GetRelativeTimeSeconds();
}

float Application::GetCurrentFrameStartTime() const
{
    return state_->GetCurrentFrameStartTime();
}

float Application::GetFramerate() const
{
    return state_->frame_clock_.GetFramerate();
}

u64 Application::GetLastFrameDurationNanoseconds() const noexcept
{
    return state_->frame_clock_.GetLastFrameDurationNanoseconds();
}

float Application::GetLastFrameDurationSeconds() const
{
    return state_->frame_clock_.GetLastFrameDurationSeconds();
}

void Application::SetTargetFramerate(std::optional<float> framerate)
{
    state_->frame_clock_.SetTargetFramerate(framerate);
}

void Application::SetSwapchainPresentMode(SwapchainPresentMode present_mode)
{
    ErrorHandling::Ensure(!state_->window_, "Swapchain present mode must be selected before initialization");
    state_->present_mode_ = present_mode;
}

void Application::SetClearColor(const edt::Vec4f& color)
{
    state_->clear_color_ = color;
}

bool Application::IsDepthBufferEnabled() const noexcept
{
    return state_->depth_buffer_enabled_;
}
bool Application::IsStencilBufferEnabled() const noexcept
{
    return state_->stencil_buffer_enabled_;
}

void Application::SetDepthBufferEnabled(bool enabled)
{
    ErrorHandling::Ensure(!enabled || GetResolution().Enabled(rhi::Feature::Depth), "Depth unavailable or disabled");
    state_->depth_buffer_enabled_ = enabled;
}

void Application::SetStencilBufferEnabled(bool enabled)
{
    ErrorHandling::Ensure(
        !enabled || GetResolution().Enabled(rhi::Feature::Stencil),
        "The selected depth-stencil format has no stencil plane");
    state_->stencil_buffer_enabled_ = enabled;
}

#if KLVK_ENABLE_VULKAN
VulkanFrame Application::Vulkan()
{
    ErrorHandling::Ensure(state_->device_context_ != nullptr, "Vulkan backend required");
    return VulkanFrame{*this};
}

DeviceContext& VulkanFrame::GetDeviceContext()
{
    return *app_.state_->device_context_;
}

vk::Format VulkanFrame::GetSwapchainFormat() const
{
    return app_.state_->render_target_->GetFormat();
}

vk::Format VulkanFrame::GetDepthFormat() const
{
    return app_.state_->render_target_->GetDepthStencilFormat();
}

vk::CommandBuffer VulkanFrame::GetCurrentCommandBuffer() const
{
    ErrorHandling::Ensure(
        app_.state_->frame_active_,
        "No frame is being recorded (must be between PreTick and PostTick)");
    return app_.state_->frames_[app_.state_->frame_index_].command_buffer;
}
#endif

size_t Application::GetFrameInFlightIndex() const
{
    return state_->frame_index_;
}

events::EventManager& Application::GetEventManager()
{
    return state_->event_manager_;
}

TimerManager& Application::GetTimerManager()
{
    return state_->timer_manager_;
}

}  // namespace klvk
