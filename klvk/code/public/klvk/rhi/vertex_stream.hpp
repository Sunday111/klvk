#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <span>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/rhi/graphics.hpp"

namespace klvk::rhi
{
class VertexStream
{
public:
    explicit VertexStream(Graphics& gpu) : gpu_(gpu) {}

    void UploadAndBind(u32 binding, std::span<const std::byte> bytes)
    {
        ErrorHandling::Ensure(
            !bytes.empty() && bytes.size() <= std::bit_floor(std::numeric_limits<size_t>::max()),
            "Invalid vertex stream size");
        auto& app = gpu_.GetApplication();
        auto& slot = slots_[app.GetFrameInFlightIndex()];
        // An earlier draw in the current frame still references the previous contents.
        if (slot.frame == app.GetFrameId() || slot.buffer.Size() < bytes.size())
        {
            const auto capacity = std::bit_ceil(std::max<size_t>(1024, bytes.size()));
            slot.buffer = gpu_.CreateBuffer(BufferUsage::Vertex, capacity);
        }
        slot.frame = app.GetFrameId();
        slot.buffer.Write(bytes);
        gpu_.SetVertexBuffer(binding, slot.buffer);
    }

private:
    struct Slot
    {
        Buffer buffer;
        u64 frame = std::numeric_limits<u64>::max();
    };

    Graphics& gpu_;
    std::array<Slot, Application::kFramesInFlight> slots_;
};
}  // namespace klvk::rhi
