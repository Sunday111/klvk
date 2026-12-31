#include "klvk/rhi/vertex_stream.hpp"

#include <algorithm>
#include <bit>

#include "klvk/error_handling.hpp"

namespace klvk::rhi
{
const Buffer& VertexStream::Upload(std::span<const std::byte> bytes)
{
    ErrorHandling::Ensure(
        !bytes.empty() && bytes.size() <= std::bit_floor(std::numeric_limits<size_t>::max()),
        "Invalid vertex stream size");
    auto& app = gpu_.GetApplication();
    auto& slot = slots_.at(app.GetFrameInFlightIndex());
    if (slot.frame != app.GetFrameId())
    {
        // Reclaim surplus buffers after two consecutive uses of the slot at lower demand.
        const auto keep = std::max(slot.previous, slot.next);
        while (slot.buffers.size() > keep) slot.buffers.pop_back();
        slot.previous = slot.next;
        slot.next = 0;
        slot.frame = app.GetFrameId();
    }
    if (slot.next == slot.buffers.size()) slot.buffers.emplace_back();
    auto& buffer = slot.buffers[slot.next];
    if (buffer.Size() < bytes.size())
    {
        const auto capacity = std::bit_ceil(std::max<size_t>(1024, bytes.size()));
        buffer = gpu_.CreateBuffer(BufferUsage::Vertex, capacity);
    }
    buffer.Write(bytes);
    ++slot.next;
    return buffer;
}
}  // namespace klvk::rhi
