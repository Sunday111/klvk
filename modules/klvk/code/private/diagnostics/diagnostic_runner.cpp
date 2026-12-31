#include "diagnostic_runner.hpp"

#include <utility>

namespace klvk
{

DiagnosticRunner::DiagnosticRunner(
    const RunConfig& config,
    size_t frames_in_flight,
    events::EventManager& event_manager,
    Window& window)
    : input_player_(window, config.initial_cursor_position),
      replay_(config, event_manager, [this](const InputEvent& input) { input_player_.Apply(input); }),
      video_(config),
      readback_(frames_in_flight, config.checkpoints)
{
}

DiagnosticRunner::~DiagnosticRunner() = default;

void DiagnosticRunner::Advance(u64 frame, TimerDuration elapsed)
{
    replay_.Advance(frame, elapsed);
}

void DiagnosticRunner::AdvanceInput(u64 frame, TimerDuration elapsed)
{
    if (!input_replay_finished_) replay_.AdvanceInput(frame, elapsed);
}

void DiagnosticRunner::FinishInputReplay()
{
    replay_.EnsureInputComplete();
    RestoreLiveInput();
}

void DiagnosticRunner::RestoreLiveInput()
{
    input_player_.Finish();
    input_replay_finished_ = true;
}

bool DiagnosticRunner::NeedsReadback(bool include_ui) const noexcept
{
    return replay_.HasCaptureDue(include_ui) || video_.NeedsFrame(include_ui);
}

void DiagnosticRunner::RecordRgba(bool include_ui, edt::Vec2<u32> extent, std::vector<std::byte> pixels)
{
    const DiagnosticCaptureBatch captures = replay_.GetCaptureBatch(include_ui);
    readback_.ProcessPixels(
        extent,
        std::move(pixels),
        false,
        captures.outputs,
        captures.checkpoint_frame,
        video_.ReserveFrame(include_ui),
        video_);
    replay_.MarkCaptured(captures);
}

#if KLVK_ENABLE_VULKAN
void DiagnosticRunner::ProcessCompletedFrame(size_t frame_in_flight)
{
    readback_.ProcessCompletedFrame(frame_in_flight, video_);
}

bool DiagnosticRunner::RecordReadback(
    DeviceContext& context,
    vk::CommandBuffer command_buffer,
    size_t frame_in_flight,
    bool include_ui,
    vk::Image image,
    vk::Format format,
    vk::Extent2D extent,
    vk::ImageLayout final_layout)
{
    const DiagnosticCaptureBatch captures = replay_.GetCaptureBatch(include_ui);
    const std::optional<u64> video_frame = video_.ReserveFrame(include_ui);
    const bool recorded = readback_.Record(
        context,
        command_buffer,
        frame_in_flight,
        image,
        format,
        extent,
        final_layout,
        captures.outputs,
        captures.checkpoint_frame,
        video_frame);
    if (recorded) replay_.MarkCaptured(captures);
    return recorded;
}
#endif

const std::vector<Checkpoint>& DiagnosticRunner::GetCheckpoints() const noexcept
{
    return readback_.GetCheckpoints();
}

std::optional<Checkpoint> DiagnosticRunner::GetFirstDivergence() const noexcept
{
    return readback_.GetFirstDivergence();
}

void DiagnosticRunner::ProcessAllCompleted()
{
#if KLVK_ENABLE_VULKAN
    readback_.ProcessAllCompleted(video_);
#endif
    video_.Finish();
}

void DiagnosticRunner::EnsureComplete() const
{
    replay_.EnsureComplete();
    readback_.EnsureComplete();
}

bool DiagnosticRunner::AnswersDialogs() const noexcept
{
    return !input_replay_finished_ && replay_.AnswersDialogs();
}

std::optional<std::filesystem::path> DiagnosticRunner::TakeDialogAnswer()
{
    return replay_.TakeDialogAnswer();
}

}  // namespace klvk
