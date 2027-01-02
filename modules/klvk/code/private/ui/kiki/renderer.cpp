#include "klvk/kiki/renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "quads.hpp"
#if KLVK_ENABLE_OPENGL
#include "gl_quads.hpp"
#endif
#include "graphics/rhi/native.hpp"
#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/text/glyph_cache.hpp"
#if KLVK_ENABLE_VULKAN
#include "klvk/rhi/vulkan.hpp"
#include "klvk/text/glyph_atlas.hpp"
#include "klvk/vulkan/descriptor_sets.hpp"
#include "klvk/vulkan/device_context.hpp"
#include "klvk/vulkan/graphics_pipeline_builder.hpp"
#endif

namespace klvk
{
namespace
{
#if KLVK_ENABLE_OPENGL
using kiki_detail::GlAtlas;
using kiki_detail::GlQuads;
using kiki_detail::GlSampler;
#endif
using kiki_detail::Batch;
using kiki_detail::Binding;
using kiki_detail::Mode;
using kiki_detail::Quad;
using kiki_detail::ScissorRect;
using kiki_detail::Vec2f;

char32_t Decode(std::string_view& text)
{
    const auto first = static_cast<u8>(text.front());
    text.remove_prefix(1);
    if (first < 0x80) return first;
    if (first < 0xc2 || first > 0xf4) return U'\ufffd';
    const u32 count = first < 0xe0 ? 1u : first < 0xf0 ? 2u : 3u;
    char32_t code = first & (0x3fu >> count);
    for (u32 i = 0; i < count; ++i)
    {
        if (text.empty() || (static_cast<u8>(text.front()) & 0xc0u) != 0x80u) return U'\ufffd';
        code = (code << 6) | (static_cast<u8>(text.front()) & 0x3fu);
        text.remove_prefix(1);
    }
    if ((count == 2 && code < 0x800) || (count == 3 && code < 0x10000) || (code >= 0xd800 && code <= 0xdfff) ||
        code > 0x10ffff)
    {
        return U'\ufffd';
    }
    return code;
}

#if KLVK_ENABLE_VULKAN
DescriptorSets CreateDescriptors(DeviceContext& device)
{
    return DescriptorSets::Builder(device)
        .Binding(0, vk::DescriptorType::eCombinedImageSampler, vk::ShaderStageFlagBits::eFragment)
        .Build();
}
#endif

struct Atlas
{
#if KLVK_ENABLE_VULKAN
    std::unique_ptr<GlyphAtlas> vk_atlas;
    DescriptorSets descriptors;
#endif
#if KLVK_ENABLE_OPENGL
    std::unique_ptr<GlAtlas> gl_atlas;
#endif
    GlyphCache& glyphs;
    Binding binding;
    std::unordered_set<char32_t> overflow;
    float baseline;

    GlyphCache& Init(Application& app, FontFace& face, u32 size)
    {
        const edt::Vec2<u32> extent{1024, 1024};
#if KLVK_ENABLE_OPENGL
        if (app.GetBackend() == rhi::Backend::OpenGL)
        {
            gl_atlas = std::make_unique<GlAtlas>(face, size, extent);
            return *gl_atlas;
        }
#endif
#if KLVK_ENABLE_VULKAN
        vk_atlas = std::make_unique<GlyphAtlas>(
            app.Vulkan().GetDeviceContext(),
            face,
            size,
            extent,
            Application::kFramesInFlight);
        return *vk_atlas;
#else
        ErrorHandling::ThrowWithMessage("Unsupported UI backend");
#endif
    }

    Atlas(Application& app, FontFace& face, u32 size) : glyphs(Init(app, face, size))
    {
#if KLVK_ENABLE_VULKAN
        if (vk_atlas)
        {
            const Texture& texture = vk_atlas->GetTexture();
            descriptors = CreateDescriptors(app.Vulkan().GetDeviceContext());
            descriptors.WriteImage(0, 0, texture.GetView(), texture.GetSampler());
            binding.set = descriptors.Get(0);
        }
#endif
#if KLVK_ENABLE_OPENGL
        if (gl_atlas) binding.texture = gl_atlas->texture;
#endif
        ErrorHandling::Ensure(glyphs.Add(U"\ufffdH"), "Cannot initialise the UI glyph atlas");
        baseline = (glyphs.GetLineHeight() + glyphs.Find(U'H')->bearing.y()) * 0.5f;
    }

    GlyphCache::Glyph Get(char32_t codepoint)
    {
        if (auto found = glyphs.Find(codepoint)) return *found;
        if (overflow.contains(codepoint)) return glyphs.Find(U'\ufffd').value();
        if (!glyphs.Add(std::u32string_view{&codepoint, 1}))
        {
            overflow.insert(codepoint);
            return glyphs.Find(U'\ufffd').value();
        }
        return glyphs.Find(codepoint).value();
    }

    Vec2f Layout(std::string_view text, float size, auto emit)
    {
        const float scale = size / static_cast<float>(glyphs.GetPixelSize());
        const float height = glyphs.GetLineHeight() * scale;
        Vec2f pen{0.f, std::round(baseline * scale)};
        Vec2f extent{0.f, height};
        while (!text.empty())
        {
            char32_t cp = Decode(text);
            if (cp == U'\r') continue;
            if (cp == U'\n')
            {
                pen.x() = 0;
                pen.y() += height;
                extent.y() += height;
                continue;
            }
            const auto glyph = Get(cp == U'\t' ? U' ' : cp);
            if (glyph.size.x() > 0.f && glyph.size.y() > 0.f)
            {
                emit(
                    pen + Vec2f{glyph.bearing.x(), -glyph.bearing.y()} * scale,
                    glyph.size * scale,
                    glyph.uv_min,
                    glyph.uv_max);
            }
            pen.x() += glyph.advance * scale * (cp == U'\t' ? 4.f : 1.f);
            extent.x() = std::max(extent.x(), pen.x());
        }
        return extent;
    }
};

struct Image
{
    std::shared_ptr<const void> texture;
#if KLVK_ENABLE_VULKAN
    vk::UniqueSampler sampler;
    DescriptorSets descriptors;
#endif
    Mode mode;
#if KLVK_ENABLE_OPENGL
    std::unique_ptr<GlSampler> gl_sampler;
#endif
    Binding binding;
};

struct Clip
{
    Vec2f min;
    Vec2f max;

    [[nodiscard]] ScissorRect Scissor() const
    {
        return {
            .x = static_cast<i32>(min.x()),
            .y = static_cast<i32>(min.y()),
            .width = static_cast<u32>(max.x() - min.x()),
            .height = static_cast<u32>(max.y() - min.y())};
    }

    bool Trim(Quad& quad) const
    {
        for (size_t axis = 0; axis < 2; ++axis)
        {
            float& start = quad.origin[axis];
            float& length = axis == 0 ? quad.horizontal.x() : quad.vertical.y();
            const float end = start + length;
            if (!(length > 0.f && end > min[axis] && start < max[axis])) return false;
            if (start >= min[axis] && end <= max[axis]) continue;

            const float left = std::max(start, min[axis]);
            const float right = std::min(end, max[axis]);
            if (quad.mode != Mode::Solid)
            {
                const float rate = (quad.uv_max[axis] - quad.uv_min[axis]) / length;
                quad.uv_min[axis] += (left - start) * rate;
                quad.uv_max[axis] -= (end - right) * rate;
            }
            start = left;
            length = right - left;
        }
        return true;
    }
};

std::optional<Clip> Intersect(const kiki::Rect& rect, Vec2f extent)
{
    if (!(rect.size.x() > 0.f && rect.size.y() > 0.f)) return std::nullopt;
    const Vec2f end = rect.position + rect.size;
    const Clip clip{
        .min = {std::max(0.f, std::floor(rect.position.x())), std::max(0.f, std::floor(rect.position.y()))},
        .max = {std::min(extent.x(), std::ceil(end.x())), std::min(extent.y(), std::ceil(end.y()))}};
    if (clip.max.x() <= clip.min.x() || clip.max.y() <= clip.min.y()) return std::nullopt;
    return clip;
}
}  // namespace

struct KikiRenderer::State
{
    Application& app;
    std::unique_ptr<FontFace> font;
    std::unordered_map<u32, Atlas> atlases;
#if KLVK_ENABLE_OPENGL
    std::unique_ptr<GlQuads> gl_quads;
#endif
#if KLVK_ENABLE_VULKAN
    PipelineLayout layout;
    vk::UniquePipeline pipeline, target_pipeline;
    std::vector<GpuBuffer> buffers;
    size_t upload{};
    size_t next_upload{};
#endif
    std::vector<Quad> quads;
    std::vector<Batch> batches;
    u64 next_id = 1;
    std::unordered_map<u64, Image> images;
    std::array<std::vector<Image>, Application::kFramesInFlight> retired;
    size_t last_slot = 0;
    std::shared_ptr<const void> target;
    bool prepared{};
    u64 frame = ~u64{};
    Vec2f extent{};
    ScissorRect full_scissor{};

    explicit State(Application& application)
        : app(application),
          font(FontFace::FromFile(app.GetContentDir() / "fonts" / "JetBrainsMonoNerdFontMono-Regular.ttf"))
    {
        const auto path = app.GetShaderDir() / "kiki";
#if KLVK_ENABLE_OPENGL
        if (app.GetBackend() == rhi::Backend::OpenGL)
        {
            gl_quads = std::make_unique<GlQuads>(path);
            return;
        }
#endif
#if KLVK_ENABLE_VULKAN
        const std::array layouts{ForSize(16.f).descriptors.GetLayoutView()};
        const vk::PushConstantRange push{vk::ShaderStageFlagBits::eVertex, 0, sizeof(Vec2f)};
        layout = PipelineLayout{app.Vulkan().GetDeviceContext(), layouts, std::span{&push, 1}};
        auto builder = GraphicsPipelineBuilder(app);
        builder.Layout(layout)
            .VertexShaderFile(path / "quad.vert.slang")
            .FragmentShaderFile(path / "quad.frag.slang")
            .Topology(vk::PrimitiveTopology::eTriangleStrip)
            .VertexBinding(0, sizeof(Quad), vk::VertexInputRate::eInstance)
            .VertexAttribute(0, 0, vk::Format::eR32G32Sfloat, offsetof(Quad, origin))
            .VertexAttribute(1, 0, vk::Format::eR32G32Sfloat, offsetof(Quad, horizontal))
            .VertexAttribute(2, 0, vk::Format::eR32G32Sfloat, offsetof(Quad, vertical))
            .VertexAttribute(3, 0, vk::Format::eR32G32Sfloat, offsetof(Quad, uv_min))
            .VertexAttribute(4, 0, vk::Format::eR32G32Sfloat, offsetof(Quad, uv_max))
            .VertexAttribute(5, 0, vk::Format::eR8G8B8A8Unorm, offsetof(Quad, color))
            .VertexAttribute(6, 0, vk::Format::eR32Uint, offsetof(Quad, mode))
            .AlphaBlend();
        pipeline = builder.Build();
        target_pipeline = builder.ColorFormat(vk::Format::eR8G8B8A8Unorm).Build();
#endif
    }

    Atlas& ForSize(float size)
    {
        ErrorHandling::Ensure(std::isfinite(size) && size > 0.f, "Invalid font size {}", size);
        const u32 pixels = static_cast<u32>(std::clamp(std::round(size), 1.f, 128.f));
        return atlases.try_emplace(pixels, app, *font, pixels).first->second;
    }

    void Add(ScissorRect scissor, Binding descriptor, Quad quad)
    {
        if (batches.empty() || batches.back().descriptor != descriptor || batches.back().scissor != scissor)
        {
            batches.push_back(
                {.scissor = scissor, .descriptor = descriptor, .first = static_cast<u32>(quads.size()), .count = 0});
        }
        ++batches.back().count;
        quads.push_back(quad);
    }

    void Build(const kiki::Draw& command)
    {
        const auto clip = Intersect(command.clip, extent);
        if (!clip || !command.color.a) return;
        const auto [position, size] = command.bounds;
        if (!command.text.empty())
        {
            auto& atlas = ForSize(command.pixel_size);
            atlas.Layout(
                command.text,
                command.pixel_size,
                [&](Vec2f origin, Vec2f dimensions, Vec2f uv0, Vec2f uv1)
                {
                    origin += position;
                    Quad quad{
                        .origin = {std::round(origin.x()), std::round(origin.y())},
                        .horizontal = {dimensions.x(), 0},
                        .vertical = {0, dimensions.y()},
                        .uv_min = uv0,
                        .uv_max = uv1,
                        .color = command.color,
                        .mode = Mode::Glyph};
                    if (clip->Trim(quad)) Add(full_scissor, atlas.binding, quad);
                });
            return;
        }
        Quad quad{
            .origin = position,
            .horizontal = {size.x(), 0},
            .vertical = {0, size.y()},
            .uv_min = command.uv0,
            .uv_max = command.uv1,
            .color = command.color,
            .mode = Mode::Solid};
        Binding descriptor = batches.empty() ? ForSize(16.f).binding : batches.back().descriptor;
        if (command.line_width > 0.f)
        {
            const float length = std::hypot(size.x(), size.y());
            if (length <= 0.f) return;
            quad.horizontal = size;
            quad.vertical = Vec2f{-size.y(), size.x()} * (command.line_width / length);
            quad.origin -= quad.vertical * 0.5f;
            Add(clip->Scissor(), descriptor, quad);
            return;
        }
        if (command.texture.value)
        {
            auto image = images.find(command.texture.value);
            if (image == images.end()) return;
            if (target && target == image->second.texture) throw std::logic_error("Kiki render target feedback");
            descriptor = image->second.binding;
            quad.mode = image->second.mode;
        }
        if (clip->Trim(quad)) Add(full_scissor, descriptor, quad);
    }
};

KikiRenderer::KikiRenderer(Application& app) : state_(std::make_unique<State>(app)) {}
KikiRenderer::~KikiRenderer() = default;

Vec2f KikiRenderer::Measure(std::string_view text, float pixel_size)
{
    return state_->ForSize(pixel_size).Layout(text, pixel_size, [](Vec2f, Vec2f, Vec2f, Vec2f) {});
}

kiki::TextureId KikiRenderer::RegisterTexture(const rhi::Texture& texture, UiSampler sampler, TextureChannels channels)
{
    ErrorHandling::Ensure(
        rhi::NativeTexture::Owner(texture) == &state_->app,
        "UI texture must belong to this application");
    ErrorHandling::Ensure(rhi::NativeTexture::Initialized(texture), "UI texture must be initialized before use");
    Image image{};
    image.texture = rhi::NativeTexture::KeepAlive(texture);
    const bool wide = sampler.wide_minification && sampler.minification == UiSampler::Filter::Linear;
    image.mode = channels == TextureChannels::Red ? (wide ? Mode::WideGrayscale : Mode::Grayscale)
                                                  : (wide ? Mode::WideColor : Mode::Color);
#if KLVK_ENABLE_OPENGL
    if (state_->gl_quads)
    {
        image.gl_sampler = std::make_unique<GlSampler>(sampler);
        image.binding.texture = rhi::NativeTexture::Name(texture);
        image.binding.sampler = image.gl_sampler->name;
    }
#endif
#if KLVK_ENABLE_VULKAN
    if (state_->app.GetBackend() == rhi::Backend::Vulkan)
    {
        constexpr std::array addresses{
            vk::SamplerAddressMode::eRepeat,
            vk::SamplerAddressMode::eMirroredRepeat,
            vk::SamplerAddressMode::eClampToEdge,
            vk::SamplerAddressMode::eClampToBorder};
        constexpr std::array filters{vk::Filter::eNearest, vk::Filter::eLinear};
        constexpr std::array borders{
            vk::BorderColor::eFloatTransparentBlack,
            vk::BorderColor::eFloatOpaqueBlack,
            vk::BorderColor::eFloatOpaqueWhite};
        auto& context = state_->app.Vulkan().GetDeviceContext();
        image.sampler = context.GetDevice().createSamplerUnique(
            vk::SamplerCreateInfo{}
                .setMagFilter(filters[static_cast<size_t>(sampler.magnification)])
                .setMinFilter(filters[static_cast<size_t>(sampler.minification)])
                .setMipmapMode(vk::SamplerMipmapMode::eNearest)
                // Let wide taps use the min filter without selecting a higher mip level.
                .setMaxLod(wide ? 0.25f : 0.f)
                .setAddressModeU(addresses[static_cast<size_t>(sampler.horizontal)])
                .setAddressModeV(addresses[static_cast<size_t>(sampler.vertical)])
                .setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
                .setBorderColor(borders[static_cast<size_t>(sampler.border)]));
        image.descriptors = CreateDescriptors(context);
        image.descriptors.WriteImage(0, 0, rhi::NativeTexture::View(texture), image.sampler.get());
        image.binding.set = image.descriptors.Get(0);
    }
#endif
    const u64 id = state_->next_id++;
    state_->images.emplace(id, std::move(image));
    return {id};
}

void KikiRenderer::UnregisterTexture(kiki::TextureId id)
{
    if (auto node = state_->images.extract(id.value))
    {
        state_->retired[state_->last_slot].push_back(std::move(node.mapped()));
    }
}

size_t KikiRenderer::GetQuadCount() const noexcept
{
    return state_->prepared ? state_->quads.size() : 0;
}

size_t KikiRenderer::GetDrawCallCount() const noexcept
{
    return state_->prepared ? state_->batches.size() : 0;
}

void KikiRenderer::Upload(const kiki::DrawList& commands)
{
    Upload(commands, state_->app.GetUi().Size());
}
void KikiRenderer::Upload(const kiki::DrawList& commands, edt::Vec2f size)
{
    state_->prepared = false;
    state_->app.CheckDisplayUpload();
    Prepare(commands, size, nullptr);
}
void KikiRenderer::UploadTarget(const kiki::DrawList& commands, const rhi::Texture& destination)
{
    state_->prepared = false;
    state_->app.CheckTargetAccess();
    if (rhi::NativeTexture::Owner(destination) != &state_->app) throw std::invalid_argument("Invalid Kiki target");
    Prepare(commands, destination.Size().Cast<float>(), rhi::NativeTexture::KeepAlive(destination));
}
void KikiRenderer::Prepare(const kiki::DrawList& commands, Vec2f extent, std::shared_ptr<const void> target)
{
    State& s = *state_;
    s.target = std::move(target);
    const size_t slot = s.app.GetFrameInFlightIndex();
    s.last_slot = slot;
    if (s.frame != s.app.GetFrameId())
    {
        s.frame = s.app.GetFrameId();
        s.retired[slot].clear();
#if KLVK_ENABLE_VULKAN
        s.next_upload = slot;
#endif
    }
    s.quads.clear();
    s.batches.clear();
    s.extent = extent;
    if (commands.empty() || s.extent.x() <= 0.f || s.extent.y() <= 0.f) return;
    s.full_scissor = Clip{.min = {}, .max = s.extent}.Scissor();
    for (const auto& command : commands) s.Build(command);
    if (s.quads.empty()) return;
#if KLVK_ENABLE_OPENGL
    if (s.gl_quads)
    {
        for (auto& [size, atlas] : s.atlases) atlas.gl_atlas->Upload();
        s.gl_quads->Upload(s.quads, s.extent);
        s.prepared = true;
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    const auto command_buffer = s.app.Vulkan().GetCurrentCommandBuffer();

    auto bytes = std::as_bytes(std::span{s.quads});
    s.upload = s.next_upload;
    s.next_upload += Application::kFramesInFlight;
    for (auto& [size, atlas] : s.atlases) atlas.vk_atlas->RecordPendingUploads(command_buffer, s.upload);
    if (s.upload >= s.buffers.size()) s.buffers.resize(s.upload + 1);
    auto& buffer = s.buffers[s.upload];
    if (buffer.GetSize() < bytes.size())
    {
        const auto capacity = std::max<vk::DeviceSize>(buffer.GetSize() * 2, bytes.size());
        buffer = GpuBuffer{
            s.app.Vulkan().GetDeviceContext(),
            vk::BufferUsageFlagBits::eVertexBuffer,
            capacity,
            GpuBufferHostAccess::SequentialWrite};
    }
    buffer.Write(bytes);
    s.prepared = true;
#endif
}

void KikiRenderer::Render()
{
    const State& s = *state_;
    if (!s.prepared || s.frame != s.app.GetFrameId()) return;
    s.app.BeginOverlay(s.target.get());
#if KLVK_ENABLE_OPENGL
    if (s.gl_quads)
    {
        s.gl_quads->Render(s.batches, s.extent, s.target != nullptr);
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    const auto command = s.app.Vulkan().GetCurrentCommandBuffer();
    const auto layout = s.layout.GetHandle();
    const std::array buffers{s.buffers[s.upload].GetHandle()};
    const std::array<vk::DeviceSize, 1> offsets{};
    command.bindPipeline(vk::PipelineBindPoint::eGraphics, (s.target ? s.target_pipeline : s.pipeline).get());
    command.bindVertexBuffers(0, buffers, offsets);
    const Vec2f scale{2.f / s.extent.x(), 2.f / s.extent.y()};
    command.pushConstants(layout, vk::ShaderStageFlagBits::eVertex, 0, sizeof(scale), &scale);
    const std::array viewport{vk::Viewport{0.f, s.extent.y(), s.extent.x(), -s.extent.y(), 0.f, 1.f}};
    command.setViewport(0, viewport);
    vk::DescriptorSet active{};
    for (const auto& batch : s.batches)
    {
        if (active != batch.descriptor.set)
        {
            active = batch.descriptor.set;
            const std::array descriptors{active};
            command.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, layout, 0, descriptors, {});
        }
        const auto& rect = batch.scissor;
        const vk::Rect2D scissor{{rect.x, rect.y}, {rect.width, rect.height}};
        command.setScissor(0, std::span{&scissor, 1});
        command.draw(4, batch.count, 0, batch.first);
    }
#endif
}
}  // namespace klvk
