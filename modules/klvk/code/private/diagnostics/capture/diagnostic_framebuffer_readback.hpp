#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <vector>

#include "klvk/run_config.hpp"
#if KLVK_ENABLE_VULKAN
#include "klvk/vulkan/gpu_buffer.hpp"
#endif

namespace klvk
{

class DeviceContext;
class DiagnosticFramebufferReadbackTest;
class DiagnosticVideoRecorder;

class DiagnosticFramebufferReadback
{
public:
    DiagnosticFramebufferReadback(size_t frames_in_flight, const std::optional<CheckpointConfig>& checkpoints);

#if KLVK_ENABLE_VULKAN
    void ProcessCompletedFrame(size_t frame_in_flight, DiagnosticVideoRecorder& video);
    void ProcessAllCompleted(DiagnosticVideoRecorder& video);

    bool Record(
        DeviceContext& context,
        vk::CommandBuffer command_buffer,
        size_t frame_in_flight,
        vk::Image image,
        vk::Format format,
        vk::Extent2D extent,
        vk::ImageLayout final_layout,
        const std::vector<CaptureConfig>& outputs,
        std::optional<u64> checkpoint_frame,
        std::optional<u64> video_frame);
#endif

    void ProcessPixels(
        edt::Vec2<u32> extent,
        std::vector<std::byte> pixels,
        bool bgra,
        std::span<const CaptureConfig> outputs,
        std::optional<u64> checkpoint_frame,
        std::optional<u64> video_frame,
        DiagnosticVideoRecorder& video);
    [[nodiscard]] const std::vector<Checkpoint>& GetCheckpoints() const noexcept { return checkpoints_; }
    [[nodiscard]] std::optional<Checkpoint> GetFirstDivergence() const noexcept { return first_divergence_; }
    void EnsureComplete() const;

private:
    friend class DiagnosticFramebufferReadbackTest;

#if KLVK_ENABLE_VULKAN
    struct PendingReadback
    {
        GpuBuffer buffer;
        vk::Format format = vk::Format::eUndefined;
        edt::Vec2<u32> extent{};
        std::vector<CaptureConfig> outputs;
        std::optional<u64> video_frame;
        std::optional<u64> checkpoint_frame;
        u64 submission_sequence = 0;
    };

    [[nodiscard]] static bool IsCaptureFormat(vk::Format format) noexcept;
    void ProcessReadback(PendingReadback& readback, DiagnosticVideoRecorder& video);
    std::vector<std::vector<PendingReadback>> pending_;
    u64 next_submission_sequence_ = 0;
#endif
    [[nodiscard]] static size_t CheckedPixelCount(edt::Vec2<u32> extent);
    [[nodiscard]] static u64 HashPixels(std::span<const std::byte> pixels) noexcept;
    static void
    WriteCapture(const CaptureConfig& capture, edt::Vec2<u32> extent, std::span<const std::byte> pixels, bool bgra);

    void RecordCheckpoint(u64 frame, std::span<const std::byte> pixels);

    std::vector<Checkpoint> checkpoints_;
    std::vector<Checkpoint> expected_checkpoints_;
    std::optional<Checkpoint> first_divergence_;
};

}  // namespace klvk
