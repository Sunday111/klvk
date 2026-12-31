#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <vector>

#include "diagnostics/capture/diagnostic_framebuffer_readback.hpp"
#include "diagnostics/capture/diagnostic_video_recorder.hpp"
#include "diagnostics/replay/diagnostic_input_player.hpp"
#include "diagnostics/replay/diagnostic_replay_scheduler.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/run_config.hpp"
#include "klvk/timing/timer_manager.hpp"

namespace klvk
{

class DeviceContext;
class Window;

class DiagnosticRunner
{
public:
    DiagnosticRunner(
        const RunConfig& config,
        size_t frames_in_flight,
        events::EventManager& event_manager,
        Window& window);
    ~DiagnosticRunner();

    void Advance(u64 frame, TimerDuration elapsed);
    void AdvanceInput(u64 frame, TimerDuration elapsed);
    void FinishInputReplay();
    void RestoreLiveInput();
    [[nodiscard]] bool NeedsReadback(bool include_ui) const noexcept;

    // Packed RGBA8, first row at the top. Captures are consumed before returning.
    void RecordRgba(bool include_ui, edt::Vec2<u32> extent, std::vector<std::byte> pixels);
#if KLVK_ENABLE_VULKAN
    void ProcessCompletedFrame(size_t frame_in_flight);
    bool RecordReadback(
        DeviceContext& context,
        vk::CommandBuffer command_buffer,
        size_t frame_in_flight,
        bool include_ui,
        vk::Image image,
        vk::Format format,
        vk::Extent2D extent,
        vk::ImageLayout final_layout);
#endif

    [[nodiscard]] const std::vector<Checkpoint>& GetCheckpoints() const noexcept;
    [[nodiscard]] std::optional<Checkpoint> GetFirstDivergence() const noexcept;

    void ProcessAllCompleted();
    void EnsureComplete() const;

    [[nodiscard]] bool AnswersDialogs() const noexcept;
    [[nodiscard]] std::optional<std::filesystem::path> TakeDialogAnswer();

private:
    bool input_replay_finished_ = false;
    DiagnosticInputPlayer input_player_;
    DiagnosticReplayScheduler replay_;
    DiagnosticVideoRecorder video_;
    DiagnosticFramebufferReadback readback_;
};

}  // namespace klvk
