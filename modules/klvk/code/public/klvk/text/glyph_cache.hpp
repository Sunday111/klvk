#pragma once

#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "klvk/text/font_face.hpp"

namespace klvk
{

// Glyphs of one face at one pixel size, packed into a single coverage texture as
// they are first asked for.
//
// A glyph that is not in the atlas yet is rasterized and packed by Add, and the
// copy into the texture is recorded by the backend before the pass that
// samples it. Packing is append-only, which is what makes it safe to write while
// an earlier frame is still sampling: no frame can be reading space that no frame
// before it knew about. Reclaiming space would break that and needs more than a
// barrier.
//
// Rasterizing costs real time, so a caller that knows what it will draw should
// Add it up front rather than discovering it a glyph at a time.
class GlyphCache
{
public:
    struct Glyph
    {
        // Texture coordinates of the glyph's box.
        edt::Vec2f uv_min{};
        edt::Vec2f uv_max{};
        // Size in pixels, and the offset from the pen to the box's top-left, y up.
        edt::Vec2f size{};
        edt::Vec2f bearing{};
        f32 advance = 0.f;
    };

    GlyphCache(const FontFace& face, u32 pixel_size, edt::Vec2<u32> texture_size);
    virtual ~GlyphCache() = default;
    GlyphCache(const GlyphCache&) = delete;
    GlyphCache(GlyphCache&&) = delete;

    // Rasterizes and packs whatever is not packed already. Returns false when the
    // texture had no room left, which is a size to raise rather than a glyph to
    // quietly lose.
    bool Add(std::u32string_view codepoints);

    [[nodiscard]] std::optional<Glyph> Find(char32_t codepoint) const;
    [[nodiscard]] bool Contains(char32_t codepoint) const { return glyphs_.contains(codepoint); }
    [[nodiscard]] f32 GetLineHeight() const noexcept { return line_height_; }
    [[nodiscard]] u32 GetPixelSize() const noexcept { return pixel_size_; }

    // Each row contains size.x() tightly packed coverage samples. The span
    // remains valid only for the duration of the call.
    void UploadPending(auto&& emit)
    {
        for (const auto& glyph : pending_) emit(glyph.offset, glyph.size, std::span<const u8>{glyph.coverage});
        pending_.clear();
    }

    struct PendingGlyph
    {
        edt::Vec2<u32> offset{};
        edt::Vec2<u32> size{};
        std::vector<u8> coverage;
    };

    // The batch is retained until the upload succeeds.
    void UploadPendingBatch(auto&& emit)
    {
        if (pending_.empty()) return;
        emit(std::span<const PendingGlyph>{pending_});
        pending_.clear();
    }

protected:
    std::vector<PendingGlyph> pending_;

private:
    // Shelf packing: a row is filled left to right and the next starts above the
    // tallest glyph of the one below. Glyphs of one size are near enough uniform
    // in height for that to waste little, and it needs no bookkeeping beyond a pen
    // and a shelf height.
    bool Place(edt::Vec2<u32> size, edt::Vec2<u32>& position);
    const FontFace* face_ = nullptr;
    u32 pixel_size_ = 0;
    f32 line_height_ = 0.f;
    edt::Vec2<u32> texture_size_{};
    std::unordered_map<char32_t, Glyph> glyphs_;
    edt::Vec2<u32> pen_{};
    u32 shelf_height_ = 0;
};

}  // namespace klvk
