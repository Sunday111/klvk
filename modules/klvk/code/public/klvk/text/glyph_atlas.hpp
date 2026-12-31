#pragma once

#include "klvk/text/glyph_cache.hpp"
#if KLVK_ENABLE_VULKAN
#include "klvk/vulkan/gpu_buffer.hpp"
#include "klvk/vulkan/texture.hpp"

namespace klvk
{

class DeviceContext;

class GlyphAtlas : public GlyphCache
{
public:
    GlyphAtlas(
        DeviceContext& context,
        const FontFace& face,
        u32 pixel_size,
        edt::Vec2<u32> texture_size,
        size_t frames_in_flight);
    GlyphAtlas(const GlyphAtlas&) = delete;
    GlyphAtlas(GlyphAtlas&&) = delete;
    ~GlyphAtlas() override;

    // Records the copies for everything added since the last call, and the barrier
    // that makes them visible to sampling. Call before beginning the pass that
    // draws the text, with the frame slot being recorded.
    void RecordPendingUploads(vk::CommandBuffer command_buffer, size_t frame_index);

    [[nodiscard]] const Texture& GetTexture() const noexcept { return *texture_; }

private:
    void EnsureStagingCapacity(size_t frame_index, size_t bytes);

    DeviceContext* context_ = nullptr;
    std::unique_ptr<Texture> texture_;
    std::vector<GpuBuffer> staging_buffers_;
};
}  // namespace klvk
#endif
