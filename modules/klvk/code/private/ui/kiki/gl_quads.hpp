#pragma once

#include <array>

#include "klvk/opengl/shader.hpp"
#include "klvk/text/glyph_cache.hpp"
#include "klvk/ui/registered_ui_texture.hpp"
#include "quads.hpp"

namespace klvk::kiki_detail
{
class GlAtlas final : public GlyphCache
{
public:
    GlAtlas(const FontFace& face, u32 size, edt::Vec2<u32> extent) : GlyphCache(face, size, extent)
    {
        gl::CreateTextures(GL_TEXTURE_2D, 1, &texture);
        gl::TextureStorage2D(texture, 1, GL_R8, static_cast<GLint>(extent.x()), static_cast<GLint>(extent.y()));
        gl::ClearTexImage(texture, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
        gl::TextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl::TextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl::TextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl::TextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    ~GlAtlas() override { gl::DeleteTextures(1, &texture); }

    void Upload()
    {
        if (pending_.empty()) return;

        // A native rendering pass may have left a pixel buffer or a row stride bound.
        GLint unpack_buffer{};
        gl::GetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack_buffer);
        gl::BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        constexpr std::array<GLenum, 4> keys{
            GL_UNPACK_ALIGNMENT,
            GL_UNPACK_ROW_LENGTH,
            GL_UNPACK_SKIP_ROWS,
            GL_UNPACK_SKIP_PIXELS};
        std::array<GLint, keys.size()> previous{};
        for (size_t i = 0; i < keys.size(); ++i)
        {
            gl::GetIntegerv(keys[i], &previous[i]);
            gl::PixelStorei(keys[i], keys[i] == GL_UNPACK_ALIGNMENT ? 1 : 0);
        }
        UploadPending(
            [this](auto offset, auto size, auto coverage)
            {
                gl::TextureSubImage2D(
                    texture,
                    0,
                    static_cast<GLint>(offset.x()),
                    static_cast<GLint>(offset.y()),
                    static_cast<GLint>(size.x()),
                    static_cast<GLint>(size.y()),
                    GL_RED,
                    GL_UNSIGNED_BYTE,
                    coverage.data());
            });
        for (size_t i = 0; i < keys.size(); ++i) gl::PixelStorei(keys[i], previous[i]);
        gl::BindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpack_buffer));
    }

    GLuint texture{};
};

struct GlSampler
{
    GLuint name{};

    explicit GlSampler(UiSampler sampler)
    {
        constexpr std::array addresses{GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_BORDER};
        constexpr std::array filters{GL_NEAREST, GL_LINEAR};
        constexpr std::array<std::array<float, 4>, 3> borders{{{0, 0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1, 1}}};
        gl::CreateSamplers(1, &name);
        gl::SamplerParameteri(name, GL_TEXTURE_WRAP_S, addresses[static_cast<size_t>(sampler.horizontal)]);
        gl::SamplerParameteri(name, GL_TEXTURE_WRAP_T, addresses[static_cast<size_t>(sampler.vertical)]);
        gl::SamplerParameteri(name, GL_TEXTURE_MAG_FILTER, filters[static_cast<size_t>(sampler.magnification)]);
        gl::SamplerParameteri(name, GL_TEXTURE_MIN_FILTER, filters[static_cast<size_t>(sampler.minification)]);
        gl::SamplerParameterfv(name, GL_TEXTURE_BORDER_COLOR, borders[static_cast<size_t>(sampler.border)].data());
    }

    GlSampler(const GlSampler&) = delete;
    GlSampler& operator=(const GlSampler&) = delete;
    ~GlSampler() { gl::DeleteSamplers(1, &name); }
};

class GlQuads
{
public:
    explicit GlQuads(const std::filesystem::path& path)
        : program_(gl::BuildProgram(path / "quad.vert.slang", path / "quad.frag.slang"))
    {
        gl::CreateBuffers(1, &instances_);
        gl::CreateBuffers(1, &constants_);
        gl::CreateVertexArrays(1, &vao_);
        gl::VertexArrayVertexBuffer(vao_, 0, instances_, 0, sizeof(Quad));
        gl::VertexArrayBindingDivisor(vao_, 0, 1);
        constexpr std::array offsets{
            offsetof(Quad, origin),
            offsetof(Quad, horizontal),
            offsetof(Quad, vertical),
            offsetof(Quad, uv_min),
            offsetof(Quad, uv_max)};
        for (GLuint i = 0; i < offsets.size(); ++i)
        {
            gl::VertexArrayAttribFormat(vao_, i, 2, GL_FLOAT, GL_FALSE, static_cast<GLuint>(offsets[i]));
        }
        gl::VertexArrayAttribFormat(vao_, 5, 4, GL_UNSIGNED_BYTE, GL_TRUE, offsetof(Quad, color));
        gl::VertexArrayAttribIFormat(vao_, 6, 1, GL_UNSIGNED_INT, offsetof(Quad, mode));
        for (GLuint i = 0; i < 7; ++i)
        {
            gl::VertexArrayAttribBinding(vao_, i, 0);
            gl::EnableVertexArrayAttrib(vao_, i);
        }
    }

    GlQuads(const GlQuads&) = delete;
    GlQuads& operator=(const GlQuads&) = delete;
    ~GlQuads()
    {
        gl::DeleteVertexArrays(1, &vao_);
        gl::DeleteBuffers(1, &instances_);
        gl::DeleteBuffers(1, &constants_);
        gl::DeleteProgram(program_);
    }

    void Upload(std::span<const Quad> quads, edt::Vec2f extent) const
    {
        const std::array scale{2.f / extent.x(), 2.f / extent.y(), 0.f, 0.f};
        gl::NamedBufferData(constants_, sizeof(scale), scale.data(), GL_STREAM_DRAW);
        gl::NamedBufferData(instances_, static_cast<GLsizeiptr>(quads.size_bytes()), quads.data(), GL_STREAM_DRAW);
    }

    void Render(std::span<const Batch> batches, edt::Vec2f extent, bool target) const
    {
        const auto height = static_cast<GLsizei>(extent.y());
        gl::ViewportIndexedf(0, 0, 0, extent.x(), extent.y());
        gl::Disable(GL_DEPTH_TEST);
        gl::Disable(GL_STENCIL_TEST);
        gl::Disable(GL_CULL_FACE);
        gl::ColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        gl::PolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl::Enablei(GL_SCISSOR_TEST, 0);
        gl::Enablei(GL_BLEND, 0);
        gl::BlendEquationi(0, GL_FUNC_ADD);
        gl::BlendFuncSeparatei(0, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        gl::UseProgram(program_);
        gl::BindVertexArray(vao_);
        gl::BindBufferBase(GL_UNIFORM_BUFFER, 7, constants_);
        Binding active{};
        for (const auto& batch : batches)
        {
            if (active != batch.descriptor)
            {
                active = batch.descriptor;
                gl::BindTextureUnit(0, active.texture);
                gl::BindSampler(0, active.sampler);
            }
            const auto& rect = batch.scissor;
            const auto h = static_cast<GLsizei>(rect.height);
            gl::ScissorIndexed(0, rect.x, target ? rect.y : height - rect.y - h, static_cast<GLsizei>(rect.width), h);
            gl::DrawArraysInstancedBaseInstance(
                GL_TRIANGLE_STRIP,
                0,
                4,
                static_cast<GLsizei>(batch.count),
                batch.first);
        }
        gl::Disablei(GL_SCISSOR_TEST, 0);
        gl::Disablei(GL_BLEND, 0);
        gl::BindSampler(0, 0);
        gl::BindVertexArray(0);
        gl::UseProgram(0);
    }

private:
    GLuint program_{};
    GLuint instances_{};
    GLuint constants_{};
    GLuint vao_{};
};
}  // namespace klvk::kiki_detail
