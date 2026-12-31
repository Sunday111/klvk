#include "input_recorder.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <edt/functional/on_scope_leave.hpp>
#include <optional>
#include <utility>

#include "diagnostic_output.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/events/event_listener_method.hpp"
#include "klvk/events/event_manager.hpp"
#include "klvk/filesystem/filesystem.hpp"

namespace klvk
{

DiagnosticInputRecorder::DiagnosticInputRecorder(
    std::filesystem::path path,
    events::EventManager& event_manager,
    edt::Vec2f initial_cursor_position)
    : path_(std::move(path)),
      event_manager_(event_manager),
      initial_cursor_position_(initial_cursor_position),
      last_recorded_position_(initial_cursor_position)
{
    ErrorHandling::Ensure(!path_.empty(), "Diagnostic input recording requires a non-empty path");
    event_listener_ = events::EventListenerMethodCallbacks<
        &DiagnosticInputRecorder::OnMouseMove,
        &DiagnosticInputRecorder::OnMouseButton,
        &DiagnosticInputRecorder::OnMouseScroll,
        &DiagnosticInputRecorder::OnKey,
        &DiagnosticInputRecorder::OnTextInput>::CreatePtr(this);
    event_subscription_ = event_manager_.AddEventListener(*event_listener_);
}

DiagnosticInputRecorder::~DiagnosticInputRecorder() = default;

void DiagnosticInputRecorder::BeginFrame(u64 frame) noexcept
{
    current_frame_ = frame;
}

void DiagnosticInputRecorder::Append(InputEvent event)
{
    input_.push_back(InputConfig{.frame = current_frame_, .time_ns = std::nullopt, .event = event});
}

void DiagnosticInputRecorder::OnMouseMove(const events::OnMouseMove& event)
{
    if (last_recorded_position_ == event.current) return;
    last_recorded_position_ = event.current;

    if (!input_.empty() && input_.back().frame == current_frame_ &&
        std::holds_alternative<MouseMoveInput>(input_.back().event))
    {
        input_.back().event = MouseMoveInput{.position = event.current};
        return;
    }
    Append(MouseMoveInput{.position = event.current});
}

void DiagnosticInputRecorder::OnMouseButton(const events::OnMouseButton& event)
{
    Append(MouseButtonInput{.button = event.button, .action = event.action});
}

void DiagnosticInputRecorder::OnMouseScroll(const events::OnMouseScroll& event)
{
    Append(MouseScrollInput{.offset = event.value});
}

void DiagnosticInputRecorder::OnKey(const events::OnKey& event)
{
    Append(KeyInput{.key = event.key, .action = event.action});
}

void DiagnosticInputRecorder::OnTextInput(const events::OnTextInput& event)
{
    Append(TextInput{.codepoint = event.codepoint});
}

void DiagnosticInputRecorder::RecordDialog(
    const std::optional<std::filesystem::path>& answer,
    const std::filesystem::path& executable_directory)
{
    DialogConfig recorded{.frame = current_frame_, .answer = std::nullopt};

    if (answer)
    {
        std::error_code error;
        const auto relative = std::filesystem::relative(*answer, executable_directory, error);
        const bool inside = !error && !relative.empty() && *relative.begin() != "..";
        recorded.answer = inside ? relative : *answer;
    }

    dialogs_.push_back(std::move(recorded));
}

void DiagnosticInputRecorder::RecordFrameDuration(u64 duration_ns, float imgui_duration_seconds)
{
    ErrorHandling::Ensure(duration_ns > 0, "Recorded frame duration must be positive");
    ErrorHandling::Ensure(
        std::isfinite(imgui_duration_seconds) && imgui_duration_seconds > 0.f,
        "Recorded ImGui frame duration must be finite and positive");
    frame_durations_ns_.push_back(duration_ns);
    imgui_frame_durations_seconds_.push_back(imgui_duration_seconds);
}

void DiagnosticInputRecorder::Write(
    edt::Vec2<u32> framebuffer_size,
    std::optional<u64> fixed_step_ns,
    const nlohmann::json& application,
    const std::filesystem::path& executable_directory,
    bool generated_path) const
{
    RunConfig config;
    // Offscreen needs no display server, so a recording replays in CI unchanged.
    config.presentation = Presentation::Offscreen;
    config.framebuffer_size = framebuffer_size;
    config.initial_cursor_position = initial_cursor_position_;
    config.initial_imgui_settings = initial_imgui_settings_;
    config.show_diagnostic_window = show_diagnostic_window_;
    config.clock.fixed_step_ns = fixed_step_ns;
    if (!fixed_step_ns.has_value())
    {
        config.clock.frame_durations_ns = frame_durations_ns_;
        config.clock.imgui_frame_durations_seconds = imgui_frame_durations_seconds_;
    }
    config.input = input_;
    config.dialogs = dialogs_;
    config.application = application;
    // Replay the whole session, not just up to the last event: what a recording
    // is meant to reproduce often appears in the frames after the final input.
    // The floor keeps the last event's effect rendered even if the session ended
    // on the very frame it arrived.
    const u64 last_input_frame = input_.empty() ? 0 : *input_.back().frame;
    config.exit.frame = std::max<u64>(frame_durations_ns_.size(), last_input_frame + 1);

    std::filesystem::path path = path_;
    if (path.is_relative()) path = executable_directory / path;
    path = path.lexically_normal();
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());

    const nlohmann::json document = RunConfigToJson(config);
    const auto contents = document.dump(2) + "\n";
    if (generated_path)
    {
        const auto temporary = diagnostic_output::TemporaryPath(path);
        auto cleanup = edt::OnScopeLeave(
            [&]
            {
                std::error_code ignored;
                std::filesystem::remove(temporary, ignored);
            });
        Filesystem::WriteFile(temporary, klvk::AsBytes(contents));
        diagnostic_output::kRecording.Install(temporary, path);
        fmt::println("klvk: saved recording to {}", path.string());
    }
    else
        Filesystem::WriteFile(path, klvk::AsBytes(contents));
}

}  // namespace klvk
