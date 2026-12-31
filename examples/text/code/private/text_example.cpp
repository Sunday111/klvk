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
#include "klvk/text/glyph_atlas.hpp"
#include "klvk/ui/texture_viewer.hpp"
#include "klvk/vulkan/descriptor_sets.hpp"
#include "klvk/vulkan/device_context.hpp"
#include "klvk/vulkan/gpu_buffer.hpp"
#include "klvk/vulkan/graphics_pipeline_builder.hpp"
#include "klvk/vulkan/texture.hpp"
#include "klvk/vulkan/vulkan.hpp"
#include "klvk/vulkan/vulkan_common.hpp"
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

// Matches the push constant block in glyph.vert and glyph.frag.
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

        klvk::DeviceContext& context = GetDeviceContext();
        descriptor_sets_ =
            klvk::DescriptorSets::Builder(context)
                .Binding(0, vk::DescriptorType::eCombinedImageSampler, vk::ShaderStageFlagBits::eFragment)
                .Build(kFramesInFlight);

        const vk::PushConstantRange push_constant_range =
            vk::PushConstantRange{}
                .setStageFlags(vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment)
                .setOffset(0)
                .setSize(sizeof(PushConstants));
        const std::array set_layouts{descriptor_sets_.GetLayoutView()};
        pipeline_layout_ = klvk::PipelineLayout{context, set_layouts, std::span{&push_constant_range, 1}};

        const std::filesystem::path shader_dir = GetShaderDir() / "text";
        pipeline_ = klvk::GraphicsPipelineBuilder(*this)
                        .Layout(pipeline_layout_)
                        .VertexShaderFile(shader_dir / "glyph.vert.slang")
                        .FragmentShaderFile(shader_dir / "glyph.frag.slang")
                        .VertexBinding(0, sizeof(GlyphVertex), vk::VertexInputRate::eVertex)
                        .VertexAttribute(0, 0, vk::Format::eR32G32Sfloat, 0)
                        .VertexAttribute(1, 0, vk::Format::eR32G32Sfloat, sizeof(Vec2f))
                        .AlphaBlend()
                        .Build();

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
    [[nodiscard]] klvk::GlyphAtlas& AtlasForCurrentSize()
    {
        std::unique_ptr<klvk::GlyphAtlas>& atlas = atlases_[size_index_];
        if (atlas) return *atlas;

        atlas = std::make_unique<klvk::GlyphAtlas>(
            GetDeviceContext(),
            *font_,
            kPixelSizes[size_index_],
            edt::Vec2<u32>{} + (kPixelSizes[size_index_] * kAtlasGlyphsPerRow),
            kFramesInFlight);
        klvk::ErrorHandling::Ensure(atlas->Add(kPrecached), "The precached glyphs do not fit the atlas");
        return *atlas;
    }

    void DrawAtlasWindow()
    {
        const klvk::GlyphAtlas& atlas = AtlasForCurrentSize();
        const klvk::Texture& texture = atlas.GetTexture();
        atlas_viewer_.Draw(
            *this,
            texture.GetView(),
            texture.GetSize(),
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
        klvk::GlyphAtlas& atlas = AtlasForCurrentSize();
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
        const klvk::GlyphAtlas& atlas = *atlases_[size_index_];
        const float line_height = atlas.GetLineHeight();

        std::vector<GlyphVertex> vertices;
        vertices.reserve(text_.size() * 6);

        Vec2f pen{line_height * 0.5f, line_height};
        for (const char32_t codepoint : text_)
        {
            const std::optional<klvk::GlyphAtlas::Glyph> glyph = atlas.Find(codepoint);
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
    void BeforeSwapchainRender(vk::CommandBuffer command_buffer) override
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

        AtlasForCurrentSize().RecordPendingUploads(command_buffer, GetFrameInFlightIndex());
    }

    void Tick() override
    {
        klvk::Application::Tick();
        DrawAtlasWindow();

        const std::vector<GlyphVertex> vertices = BuildVertices();
        if (vertices.empty()) return;

        const size_t frame_index = GetFrameInFlightIndex();
        const auto& texture = AtlasForCurrentSize().GetTexture();
        if (bound_atlases_[frame_index] != texture.GetView())
        {
            descriptor_sets_.WriteImage(frame_index, 0, texture.GetView(), texture.GetSampler());
            bound_atlases_[frame_index] = texture.GetView();
        }
        const size_t bytes = vertices.size() * sizeof(GlyphVertex);
        EnsureVertexCapacity(frame_index, bytes);
        vertex_buffers_[frame_index].Write(std::as_bytes(std::span{vertices}), 0);

        const Vec2f extent = GetWindow().GetFramebufferSize().Cast<float>();
        const PushConstants push_constants{
            .inverse_half_extent = {2.f / extent.x(), 2.f / extent.y()},
            .color = {0.95f, 0.93f, 0.85f, 1.f},
        };

        vk::CommandBuffer command_buffer = GetCurrentCommandBuffer();
        const std::array descriptor_set{descriptor_sets_.Get(frame_index)};
        const std::array buffers{vertex_buffers_[frame_index].GetHandle()};
        const std::array<vk::DeviceSize, 1> offsets{0};

        command_buffer.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline_.get());
        command_buffer
            .bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipeline_layout_.GetHandle(), 0, descriptor_set, {});
        command_buffer.bindVertexBuffers(0, buffers, offsets);
        command_buffer.pushConstants(
            pipeline_layout_.GetHandle(),
            vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
            0,
            sizeof(push_constants),
            &push_constants);
        command_buffer.draw(static_cast<u32>(vertices.size()), 1, 0, 0);
    }

    void EnsureVertexCapacity(size_t frame_index, size_t bytes)
    {
        klvk::GpuBuffer& buffer = vertex_buffers_[frame_index];
        if (buffer.IsValid() && buffer.GetSize() >= bytes) return;

        size_t capacity = std::max<size_t>(buffer.GetSize(), 4096);
        while (capacity < bytes) capacity *= 2;

        GetDeviceContext().WaitIdle();
        buffer = klvk::GpuBuffer{
            GetDeviceContext(),
            vk::BufferUsageFlagBits::eVertexBuffer,
            capacity,
            klvk::GpuBufferHostAccess::SequentialWrite};
    }

public:
    ~TextApp() override
    {
        if (font_) GetDeviceContext().WaitIdle();
    }

private:
    std::unique_ptr<klvk::FontFace> font_;
    std::array<std::unique_ptr<klvk::GlyphAtlas>, kPixelSizes.size()> atlases_;
    klvk::TextureViewer atlas_viewer_{"Glyph atlas"};
    std::unique_ptr<klvk::events::IEventListener> key_listener_;
    klvk::events::EventSubscription key_subscription_;
    std::array<vk::ImageView, kFramesInFlight> bound_atlases_{};
    klvk::DescriptorSets descriptor_sets_;
    klvk::PipelineLayout pipeline_layout_;
    vk::UniquePipeline pipeline_;
    std::array<klvk::GpuBuffer, kFramesInFlight> vertex_buffers_{};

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
