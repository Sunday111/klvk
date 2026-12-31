#pragma once

#include "klvk/rhi/graphics.hpp"

namespace klvk::rhi
{
// One read/write StorageVertex buffer at binding 0. Dispatch outside a render
// pass in BeforeSwapchainRender. Later dispatches and vertex fetches see writes.
class ComputePipeline
{
public:
    ComputePipeline(
        Graphics& graphics,
        const std::filesystem::path& shader,
        const Buffer& storage,
        uint32_t constant_bytes = 0);
    void Dispatch(Graphics& graphics, std::array<uint32_t, 3> groups, std::span<const std::byte> constants = {}) const;

private:
    struct State;
    std::shared_ptr<State> state_;
};
}  // namespace klvk::rhi
