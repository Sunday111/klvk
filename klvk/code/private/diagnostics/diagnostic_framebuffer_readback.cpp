#include "diagnostic_framebuffer_readback.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <ios>
#include <iterator>
#include <limits>
#include <type_traits>
#include <utility>

#include "diagnostic_output.hpp"
#include "diagnostic_video_recorder.hpp"
#include "edt/functional/on_scope_leave.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/image/image_encoder.hpp"
#include "klvk/vulkan/device_context.hpp"
#include "klvk/vulkan/vulkan_common.hpp"

namespace klvk
{

DiagnosticFramebufferReadback::DiagnosticFramebufferReadback(
    size_t frames_in_flight,
    const std::optional<CheckpointConfig>& checkpoints)
    : pending_(frames_in_flight)
{
    if (checkpoints.has_value()) expected_checkpoints_ = checkpoints->expected;
}

bool DiagnosticFramebufferReadback::IsCaptureFormat(vk::Format format) noexcept
{
    return format == vk::Format::eB8G8R8A8Unorm || format == vk::Format::eB8G8R8A8Srgb ||
           format == vk::Format::eR8G8B8A8Unorm || format == vk::Format::eR8G8B8A8Srgb;
}

size_t DiagnosticFramebufferReadback::CheckedPixelCount(vk::Extent2D extent)
{
    const u64 pixel_count = static_cast<u64>(extent.width) * extent.height;
    ErrorHandling::Ensure(
        pixel_count <= std::numeric_limits<vk::DeviceSize>::max() / 4,
        "Diagnostic framebuffer is too large for a Vulkan readback buffer");
    ErrorHandling::Ensure(
        pixel_count <= std::numeric_limits<size_t>::max() / 4,
        "Diagnostic framebuffer is too large for this process address space");
    ErrorHandling::Ensure(
        pixel_count <= static_cast<u64>(std::numeric_limits<std::streamsize>::max()) / 3,
        "Diagnostic framebuffer is too large for PPM output");
    return static_cast<size_t>(pixel_count);
}

u64 DiagnosticFramebufferReadback::HashPixels(std::span<const std::byte> pixels) noexcept
{
    constexpr u64 kOffsetBasis = 14'695'981'039'346'656'037ULL;
    constexpr u64 kPrime = 1'099'511'628'211ULL;
    u64 hash = kOffsetBasis;
    for (const std::byte value : pixels)
    {
        hash ^= static_cast<u64>(std::to_integer<unsigned char>(value));
        hash *= kPrime;
    }
    return hash;
}

bool DiagnosticFramebufferReadback::Record(
    DeviceContext& context,
    vk::CommandBuffer command_buffer,
    size_t frame_in_flight,
    vk::Image image,
    vk::Format format,
    vk::Extent2D extent,
    vk::ImageLayout final_layout,
    const std::vector<CaptureConfig>& outputs,
    std::optional<u64> checkpoint_frame,
    std::optional<u64> video_frame)
{
    static_assert(std::is_nothrow_move_constructible_v<PendingReadback>);
    if (outputs.empty() && !checkpoint_frame.has_value() && !video_frame.has_value()) return false;

    ErrorHandling::Ensure(frame_in_flight < pending_.size(), "Invalid diagnostic frame-in-flight index");
    ErrorHandling::Ensure(extent.width != 0 && extent.height != 0, "Cannot capture an empty framebuffer");
    ErrorHandling::Ensure(
        IsCaptureFormat(format),
        "Diagnostic readback does not support Vulkan format {}",
        static_cast<int>(format));
    const size_t pixel_count = CheckedPixelCount(extent);
    const vk::DeviceSize byte_size = static_cast<vk::DeviceSize>(pixel_count) * 4;

    vk::PipelineStageFlags2 final_stage_mask{};
    vk::AccessFlags2 final_access_mask{};
    if (final_layout == vk::ImageLayout::eColorAttachmentOptimal)
    {
        final_stage_mask = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
        final_access_mask = vk::AccessFlagBits2::eColorAttachmentRead | vk::AccessFlagBits2::eColorAttachmentWrite;
    }
    else
    {
        ErrorHandling::Ensure(
            final_layout == vk::ImageLayout::ePresentSrcKHR,
            "Unsupported diagnostic capture final image layout");
        final_stage_mask = vk::PipelineStageFlagBits2::eNone;
        final_access_mask = vk::AccessFlagBits2::eNone;
    }

    auto& pending_frame = pending_[frame_in_flight];
    ErrorHandling::Ensure(
        pending_frame.size() < pending_frame.max_size(),
        "Too many pending diagnostic captures for one frame");
    pending_frame.reserve(pending_frame.size() + 1);

    PendingReadback pending{
        .buffer = GpuBuffer(context, vk::BufferUsageFlagBits::eTransferDst, byte_size, GpuBufferHostAccess::Random),
        .format = format,
        .extent = extent,
        .outputs = outputs,
        .video_frame = video_frame,
        .checkpoint_frame = checkpoint_frame,
        .submission_sequence = next_submission_sequence_++};

    const auto range =
        vk::ImageSubresourceRange{}.setAspectMask(vk::ImageAspectFlagBits::eColor).setLevelCount(1).setLayerCount(1);
    auto barrier = vk::ImageMemoryBarrier2{}
                       .setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                       .setSrcAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite)
                       .setDstStageMask(vk::PipelineStageFlagBits2::eCopy)
                       .setDstAccessMask(vk::AccessFlagBits2::eTransferRead)
                       .setOldLayout(vk::ImageLayout::eColorAttachmentOptimal)
                       .setNewLayout(vk::ImageLayout::eTransferSrcOptimal)
                       .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
                       .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
                       .setImage(image)
                       .setSubresourceRange(range);
    const auto dependency = [&]
    {
        return vk::DependencyInfo{}.setImageMemoryBarrierCount(1).setPImageMemoryBarriers(&barrier);
    };
    command_buffer.pipelineBarrier2(dependency());
    const auto layers = vk::ImageSubresourceLayers{}.setAspectMask(vk::ImageAspectFlagBits::eColor).setLayerCount(1);
    const std::array regions{
        vk::BufferImageCopy{}.setImageSubresource(layers).setImageExtent(vk::Extent3D{extent.width, extent.height, 1})};
    command_buffer.copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, pending.buffer.GetHandle(), regions);

    barrier.srcStageMask = vk::PipelineStageFlagBits2::eCopy;
    barrier.srcAccessMask = vk::AccessFlagBits2::eTransferRead;
    barrier.oldLayout = vk::ImageLayout::eTransferSrcOptimal;
    barrier.newLayout = final_layout;
    barrier.dstStageMask = final_stage_mask;
    barrier.dstAccessMask = final_access_mask;
    command_buffer.pipelineBarrier2(dependency());
    pending_frame.push_back(std::move(pending));
    return true;
}

void DiagnosticFramebufferReadback::WriteCapture(
    const CaptureConfig& capture,
    vk::Extent2D extent,
    std::span<const std::byte> pixels,
    bool bgra)
{
    const size_t pixel_count = CheckedPixelCount(extent);
    ErrorHandling::Ensure(pixels.size() == pixel_count * 4, "Unexpected screenshot buffer size");
    auto path = capture.path;
    const bool ppm = path.extension() == ".ppm";
    ErrorHandling::Ensure(ppm || path.extension() == ".png", "Unsupported screenshot path '{}'", path.string());
    const auto header = ppm ? fmt::format("P6\n{} {}\n255\n", extent.width, extent.height) : std::string{};
    std::vector<u8> bytes(header.size() + pixel_count * 3);
    std::ranges::copy(header, bytes.begin());
    for (size_t pixel = 0; pixel != pixel_count; ++pixel)
    {
        auto* rgb = bytes.data() + header.size() + pixel * 3;
        rgb[0] = std::to_integer<u8>(pixels[pixel * 4 + (bgra ? 2 : 0)]);
        rgb[1] = std::to_integer<u8>(pixels[pixel * 4 + 1]);
        rgb[2] = std::to_integer<u8>(pixels[pixel * 4 + (bgra ? 0 : 2)]);
    }
    if (!ppm)
    {
        auto encoded = EncodePng({{extent.width, extent.height}, PixelFormat::RGB8}, bytes);
        ErrorHandling::Ensure(encoded.has_value(), "Failed to encode screenshot '{}'", path.string());
        bytes = std::move(*encoded);
    }

    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    const auto temporary = diagnostic_output::TemporaryPath(path);
    auto cleanup = edt::OnScopeLeave(
        [&]
        {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
        });
    Filesystem::WriteFile(temporary, bytes);
    if (capture.generated_path)
        diagnostic_output::kScreenshot.Install(temporary, path);
    else
        Filesystem::InstallFileAtomically(temporary, path);
    fmt::println("klvk: captured {}x{} framebuffer to {}", extent.width, extent.height, path.string());
}

void DiagnosticFramebufferReadback::ProcessReadback(PendingReadback& readback, DiagnosticVideoRecorder& video)
{
    const bool bgra = readback.format == vk::Format::eB8G8R8A8Unorm || readback.format == vk::Format::eB8G8R8A8Srgb;
    ErrorHandling::Ensure(IsCaptureFormat(readback.format), "Pending diagnostic capture has an invalid format");
    const size_t pixel_count = CheckedPixelCount(readback.extent);
    std::vector<std::byte> pixels(pixel_count * 4);
    readback.buffer.Read(pixels);
    ProcessPixels(
        {readback.extent.width, readback.extent.height},
        std::move(pixels),
        bgra,
        readback.outputs,
        readback.checkpoint_frame,
        readback.video_frame,
        video);
}

void DiagnosticFramebufferReadback::ProcessPixels(
    edt::Vec2<u32> size,
    std::vector<std::byte> pixels,
    bool bgra,
    std::span<const CaptureConfig> outputs,
    std::optional<u64> checkpoint_frame,
    std::optional<u64> video_frame,
    DiagnosticVideoRecorder& video)
{
    const vk::Extent2D extent{size.x(), size.y()};
    ErrorHandling::Ensure(pixels.size() == CheckedPixelCount(extent) * 4, "Unexpected readback buffer size");
    if (checkpoint_frame) RecordCheckpoint(*checkpoint_frame, pixels);
    for (const auto& capture : outputs) WriteCapture(capture, extent, pixels, bgra);
    if (video_frame) video.WriteFrame(std::move(pixels), bgra, *video_frame);
}

void DiagnosticFramebufferReadback::ProcessCompletedFrame(size_t frame_in_flight, DiagnosticVideoRecorder& video)
{
    ErrorHandling::Ensure(frame_in_flight < pending_.size(), "Invalid diagnostic frame-in-flight index");
    for (PendingReadback& readback : pending_[frame_in_flight]) ProcessReadback(readback, video);
    pending_[frame_in_flight].clear();
}

void DiagnosticFramebufferReadback::ProcessAllCompleted(DiagnosticVideoRecorder& video)
{
    std::vector<PendingReadback> remaining;
    for (auto& pending_frame : pending_)
    {
        std::ranges::move(pending_frame, std::back_inserter(remaining));
        pending_frame.clear();
    }
    std::ranges::sort(remaining, {}, &PendingReadback::submission_sequence);
    for (PendingReadback& readback : remaining) ProcessReadback(readback, video);
}

void DiagnosticFramebufferReadback::RecordCheckpoint(u64 frame, std::span<const std::byte> pixels)
{
    const Checkpoint checkpoint{.frame = frame, .hash = HashPixels(pixels)};
    checkpoints_.push_back(checkpoint);

    const auto expected = std::ranges::find(expected_checkpoints_, frame, &Checkpoint::frame);
    if (expected == std::ranges::end(expected_checkpoints_) || expected->hash == checkpoint.hash) return;
    if (first_divergence_.has_value() && first_divergence_->frame <= frame) return;
    first_divergence_ = checkpoint;
}

void DiagnosticFramebufferReadback::EnsureComplete() const
{
    if (!first_divergence_.has_value()) return;
    const auto expected = std::ranges::find(expected_checkpoints_, first_divergence_->frame, &Checkpoint::frame);
    ErrorHandling::ThrowWithMessage(
        "Diagnostic replay diverged at frame {}: expected checkpoint hash {}, got {}",
        first_divergence_->frame,
        expected == std::ranges::end(expected_checkpoints_) ? 0 : expected->hash,
        first_divergence_->hash);
}

}  // namespace klvk
