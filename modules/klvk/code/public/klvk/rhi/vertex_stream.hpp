#pragma once

#include <array>
#include <deque>
#include <limits>
#include <span>

#include "klvk/application.hpp"
#include "klvk/rhi/graphics.hpp"

namespace klvk::rhi
{
class VertexStream
{
public:
    explicit VertexStream(Graphics& gpu) : gpu_(gpu) {}
    VertexStream(const VertexStream&) = delete;
    VertexStream& operator=(const VertexStream&) = delete;

    // The reference remains valid for all later draws and uploads in this frame.
    [[nodiscard]] const Buffer& Upload(std::span<const std::byte> bytes);
    void UploadAndBind(u32 binding, std::span<const std::byte> bytes) { gpu_.SetVertexBuffer(binding, Upload(bytes)); }

private:
    struct Slot
    {
        std::deque<Buffer> buffers;
        u64 frame = std::numeric_limits<u64>::max();
        size_t next{};
        size_t previous{};
    };

    Graphics& gpu_;
    std::array<Slot, Application::kFramesInFlight> slots_;
};
}  // namespace klvk::rhi
