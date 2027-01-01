#include <fmt/format.h>

#include <algorithm>
#include <edt/math/matrix.hpp>
#include <optional>
#include <random>
#include <vector>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/events/event_listener_method.hpp"
#include "klvk/events/event_manager.hpp"
#include "klvk/events/keyboard_events.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/text/glyph_cache.hpp"
#include "klvk/ui/texture_viewer.hpp"
#include "klvk/window.hpp"

namespace
{

using namespace edt::lazy_matrix_aliases;  // NOLINT

// The alphabet characters are drawn from.
constexpr std::u32string_view kAlphabet = U"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";

// What is packed when a size starts. Precaching is the caller's job, and doing
// only part of it here leaves the rest to arrive a glyph at a time - which is the
// path worth exercising.
constexpr std::u32string_view kPrecached = U"ABCDEF";

// Space adds a character at the current size; Enter moves to the next one and
// starts the line again. Each size keeps its own atlas for the life of the run,
// so coming back to a size finds the glyphs it packed the first time still
// there - only the line being displayed is cleared.
constexpr std::array<u32, 3> kPixelSizes{16, 32, 64};

// Six glyphs to a row, so the fourteen this draws at each size wrap onto three
// shelves. Small enough to exercise packing, large enough to hold the set - and
// Add says so rather than losing a glyph if it ever is not.
constexpr u32 kAtlasGlyphsPerRow = 6;

struct GlyphVertex
{
    Vec2f position{};
    Vec2f uv{};
};

// Matches the constant block in glyph.vert and glyph.frag.
struct PushConstants
{
    Vec2f inverse_half_extent{};
    Vec2f padding{};
    Vec4f color{};
};

class TextApp : public klvk::Application
{
    void Initialize() override
    {
        klvk::Application::Initialize();

        SetClearColor({0.07f, 0.08f, 0.10f, 1.f});
        GetWindow().SetSize(640, 480);
        GetWindow().SetTitle("Text");

        font_ = klvk::FontFace::FromFile(GetContentDir() / "fonts" / "JetBrainsMonoNerdFontMono-Regular.ttf");

        const auto shader_dir = GetShaderDir() / "text";
        pipeline_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "glyph.vert.slang",
            .fragment = shader_dir / "glyph.frag.slang",
            .bindings = {{.binding = 0, .stride = sizeof(GlyphVertex)}},
            .attributes =
                {{.location = 0,
                  .binding = 0,
                  .format = klvk::rhi::VertexFormat::Float2,
                  .offset = offsetof(GlyphVertex, position)},
                 {.location = 1,
                  .binding = 0,
                  .format = klvk::rhi::VertexFormat::Float2,
                  .offset = offsetof(GlyphVertex, uv)}},
            .textures = 1,
            .constant_bytes = sizeof(PushConstants),
            .blend = klvk::rhi::Blend::Straight,
            .constant_stage = klvk::rhi::Stage::Both,
        });

        // A seed from the run config keeps a scripted run reproducible.
        const nlohmann::json* config = GetRunApplicationConfig();
        const auto seed = config != nullptr ? config->value("seed", 7u) : 7u;
        random_ = std::mt19937{seed};

        key_listener_ = klvk::events::EventListenerMethodCallbacks<&TextApp::OnKey>::CreatePtr(this);
        key_subscription_ = GetEventManager().AddEventListener(*key_listener_);

        UseSize(0);
    }

    // A key says what to do next; the atlas work itself waits for the point in the
    // frame where a copy can be recorded.
    void OnKey(const klvk::events::OnKey& event)
    {
        if (event.action != klvk::InputAction::Press) return;

        if (event.key == klvk::Key::Space) ++pending_characters_;
        if (event.key == klvk::Key::Enter) pending_next_size_ = true;
    }

    // An atlas is built once per size and kept. Nothing it packed is ever thrown
    // away, which is what the append-only invariant it relies on requires.
    [[nodiscard]] klvk::GlyphCache& AtlasForCurrentSize()
    {
        std::unique_ptr<klvk::GlyphCache>& atlas = atlases_[size_index_];
        if (atlas) return *atlas;

        const u32 side = kPixelSizes[size_index_] * kAtlasGlyphsPerRow;
        textures_[size_index_] = gpu_.CreateR8({side, side}, std::vector<u8>(side * side));
        atlas = std::make_unique<klvk::GlyphCache>(*font_, kPixelSizes[size_index_], edt::Vec2<u32>{side, side});
        klvk::ErrorHandling::Ensure(atlas->Add(kPrecached), "The precached glyphs do not fit the atlas");
        return *atlas;
    }

    void DrawAtlasWindow()
    {
        const klvk::GlyphCache& atlas = AtlasForCurrentSize();
        atlas_viewer_.Draw(
            *this,
            textures_[size_index_],
            fmt::format("{} px glyphs", atlas.GetPixelSize()),
            nullptr,
            klvk::TextureChannels::Red);
    }

    // Only the line being displayed is cleared. The size's atlas keeps whatever it
    // has packed, so a size that has been visited before starts with those glyphs
    // already resident.
    void UseSize(size_t index)
    {
        size_index_ = index % kPixelSizes.size();
        text_.clear();
    }

    // Picks a character and, when the atlas has never seen it, packs it now. That
    // is the path a real caller hits for anything it did not precache.
    void AppendRandomCharacter()
    {
        klvk::GlyphCache& atlas = AtlasForCurrentSize();
        std::uniform_int_distribution<size_t> pick{0, kAlphabet.size() - 1};
        const char32_t codepoint = kAlphabet[pick(random_)];
        if (!atlas.Contains(codepoint))
        {
            klvk::ErrorHandling::Ensure(atlas.Add(std::u32string_view{&codepoint, 1}), "The atlas has no room left");
        }
        text_.push_back(codepoint);
    }

    // Lays the string out from the top left, wrapping at the window's edge.
    [[nodiscard]] std::vector<GlyphVertex> BuildVertices() const
    {
        const Vec2f extent = GetWindow().GetFramebufferSize().Cast<float>();
        const klvk::GlyphCache& atlas = *atlases_[size_index_];
        const float line_height = atlas.GetLineHeight();

        std::vector<GlyphVertex> vertices;
        vertices.reserve(text_.size() * 6);

        Vec2f pen{line_height * 0.5f, line_height};
        for (const char32_t codepoint : text_)
        {
            const std::optional<klvk::GlyphCache::Glyph> glyph = atlas.Find(codepoint);
            if (!glyph.has_value()) continue;

            if (pen.x() + glyph->advance > extent.x() - (line_height * 0.5f))
            {
                pen = {line_height * 0.5f, pen.y() + line_height};
            }

            // The bearing is measured y up from the pen; the layout runs y down.
            const Vec2f min{pen.x() + glyph->bearing.x(), pen.y() - glyph->bearing.y()};
            const Vec2f max = min + glyph->size;
            pen.x() += glyph->advance;

            if (glyph->size.x() <= 0.f || glyph->size.y() <= 0.f) continue;

            const GlyphVertex top_left{.position = {min.x(), min.y()}, .uv = {glyph->uv_min.x(), glyph->uv_min.y()}};
            const GlyphVertex top_right{.position = {max.x(), min.y()}, .uv = {glyph->uv_max.x(), glyph->uv_min.y()}};
            const GlyphVertex bottom_right{
                .position = {max.x(), max.y()},
                .uv = {glyph->uv_max.x(), glyph->uv_max.y()}};
            const GlyphVertex bottom_left{.position = {min.x(), max.y()}, .uv = {glyph->uv_min.x(), glyph->uv_max.y()}};

            vertices.insert(vertices.end(), {top_left, top_right, bottom_right, top_left, bottom_right, bottom_left});
        }
        return vertices;
    }

    // Copies into the atlas have to be recorded outside a render pass, and before
    // the one that samples them.
    void BeforeSwapchainRender() override
    {
        if (pending_next_size_)
        {
            pending_next_size_ = false;
            UseSize(size_index_ + 1);
        }

        while (pending_characters_ != 0)
        {
            --pending_characters_;
            AppendRandomCharacter();
        }

        AtlasForCurrentSize().UploadPendingBatch(
            [&](std::span<const klvk::GlyphCache::PendingGlyph> glyphs)
            {
                std::vector<klvk::rhi::R8Region> regions;
                regions.reserve(glyphs.size());
                for (const auto& glyph : glyphs)
                {
                    regions.push_back({.offset = glyph.offset, .size = glyph.size, .pixels = glyph.coverage});
                }
                gpu_.UploadR8(textures_[size_index_], regions);
            });
    }

    void Tick() override
    {
        klvk::Application::Tick();
        DrawAtlasWindow();

        const std::vector<GlyphVertex> vertices = BuildVertices();
        if (vertices.empty()) return;

        const size_t frame_index = GetFrameInFlightIndex();
        const size_t bytes = vertices.size() * sizeof(GlyphVertex);
        EnsureVertexCapacity(frame_index, bytes);
        vertex_buffers_[frame_index].Write(std::as_bytes(std::span{vertices}));

        const Vec2f extent = GetWindow().GetFramebufferSize().Cast<float>();
        const PushConstants push_constants{
            .inverse_half_extent = {2.f / extent.x(), 2.f / extent.y()},
            .color = {0.95f, 0.93f, 0.85f, 1.f},
        };

        gpu_.SetPipeline(pipeline_);
        gpu_.SetTexture(0, textures_[size_index_]);
        gpu_.SetVertexBuffer(0, vertex_buffers_[frame_index]);
        gpu_.SetConstants(std::as_bytes(std::span{&push_constants, 1}));
        gpu_.Draw(static_cast<u32>(vertices.size()));
    }

    void EnsureVertexCapacity(size_t frame_index, size_t bytes)
    {
        auto& buffer = vertex_buffers_[frame_index];
        if (buffer.Size() >= bytes) return;

        size_t capacity = std::max<size_t>(buffer.Size(), 4096);
        while (capacity < bytes) capacity *= 2;

        buffer = gpu_.CreateBuffer(klvk::rhi::BufferUsage::Vertex, capacity);
    }

private:
    klvk::rhi::Graphics gpu_{*this};
    std::array<klvk::rhi::Texture, kPixelSizes.size()> textures_;
    std::unique_ptr<klvk::FontFace> font_;
    std::array<std::unique_ptr<klvk::GlyphCache>, kPixelSizes.size()> atlases_;
    klvk::TextureViewer atlas_viewer_{"Glyph atlas"};
    std::unique_ptr<klvk::events::IEventListener> key_listener_;
    klvk::events::EventSubscription key_subscription_;
    klvk::rhi::Pipeline pipeline_;
    std::array<klvk::rhi::Buffer, kFramesInFlight> vertex_buffers_;

    std::mt19937 random_{7};
    std::u32string text_;
    size_t size_index_ = 0;
    size_t pending_characters_ = 0;
    bool pending_next_size_ = false;
};

void Main(int argc, char** argv)
{
    TextApp app;
    app.RunWithArguments(argc, argv);
}

}  // namespace

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
