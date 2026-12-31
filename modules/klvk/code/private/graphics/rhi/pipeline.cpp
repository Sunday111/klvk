#include <algorithm>
#include <stdexcept>
#include <utility>

#include "graphics/shader/shader_config.hpp"
#include "graphics_state.hpp"
#include "klvk/opengl/shader.hpp"
#include "klvk/vulkan/device_context.hpp"
#include "klvk/vulkan/graphics_pipeline_builder.hpp"

namespace klvk::rhi
{
namespace
{
struct StencilOperation
{
    vk::StencilOp vk;
    GLenum gl;
};
StencilOperation Convert(StencilOp op)
{
    using enum StencilOp;
    using O = vk::StencilOp;
    switch (op)
    {
    case Keep:
        return {O::eKeep, GL_KEEP};
    case Zero:
        return {O::eZero, GL_ZERO};
    case Replace:
        return {O::eReplace, GL_REPLACE};
    case Invert:
        return {O::eInvert, GL_INVERT};
    case IncrementWrap:
        return {O::eIncrementAndWrap, GL_INCR_WRAP};
    case DecrementWrap:
        return {O::eDecrementAndWrap, GL_DECR_WRAP};
    }
    throw std::invalid_argument("Unknown stencil operation");
}
struct StencilComparison
{
    vk::CompareOp vk;
    GLenum gl;
};
StencilComparison Convert(StencilCompare compare)
{
    using enum StencilCompare;
    using C = vk::CompareOp;
    switch (compare)
    {
    case Always:
        return {C::eAlways, GL_ALWAYS};
    case Equal:
        return {C::eEqual, GL_EQUAL};
    case NotEqual:
        return {C::eNotEqual, GL_NOTEQUAL};
    case Disabled:
        break;
    }
    throw std::invalid_argument("Invalid stencil comparison");
}
struct Primitive
{
    vk::PrimitiveTopology vk;
    GLenum gl;
};
Primitive Convert(Topology topology)
{
    using enum Topology;
    using T = vk::PrimitiveTopology;
    switch (topology)
    {
    case TriangleList:
        return {T::eTriangleList, GL_TRIANGLES};
    case TriangleStrip:
        return {T::eTriangleStrip, GL_TRIANGLE_STRIP};
    case TriangleFan:
        return {T::eTriangleFan, GL_TRIANGLE_FAN};
    case PointList:
        return {T::ePointList, GL_POINTS};
    case LineList:
        return {T::eLineList, GL_LINES};
    case LineStrip:
        return {T::eLineStrip, GL_LINE_STRIP};
    }
    throw std::invalid_argument("Unknown topology");
}
struct Attribute
{
    vk::Format format;
    GLint components;
};
Attribute Convert(VertexFormat format)
{
    using enum VertexFormat;
    using F = vk::Format;
    switch (format)
    {
    case Float:
        return {F::eR32Sfloat, 1};
    case Float2:
        return {F::eR32G32Sfloat, 2};
    case Float3:
        return {F::eR32G32B32Sfloat, 3};
    case Float4:
        return {F::eR32G32B32A32Sfloat, 4};
    case UInt:
        return {F::eR32Uint, 1};
    case RGBA8:
        return {F::eR8G8B8A8Unorm, 4};
    }
    throw std::invalid_argument("Unknown vertex format");
}
vk::ShaderStageFlags Stages(Stage stage)
{
    using S = vk::ShaderStageFlagBits;
    if (stage == Stage::Vertex) return S::eVertex;
    if (stage == Stage::Fragment) return S::eFragment;
    return S::eVertex | S::eFragment;
}
}  // namespace

Pipeline::Pipeline() = default;
Pipeline::~Pipeline() = default;
Pipeline::Pipeline(Pipeline&&) noexcept = default;
Pipeline& Pipeline::operator=(Pipeline&&) noexcept = default;

VertexDefine VertexDefine::Load(const std::filesystem::path& config, std::string name, int32_t fallback)
{
    if (const auto settings = ShaderConfigJson::Load(config))
    {
        for (const auto& constant : settings->specialization_constants)
        {
            if (constant.name != name) continue;
            if (const auto* value = std::get_if<u64>(&constant.value); value && std::in_range<int32_t>(*value))
                return {std::move(name), static_cast<int32_t>(*value)};
            if (const auto* value = std::get_if<i64>(&constant.value); value && std::in_range<int32_t>(*value))
                return {std::move(name), static_cast<int32_t>(*value)};
            throw std::invalid_argument("Expected signed 32-bit specialization constant " + name);
        }
    }
    return {std::move(name), fallback};
}

void Pipeline::State::BuildGL()
{
    std::vector<gl::ShaderStage> stages{{GL_VERTEX_SHADER, desc.vertex}, {GL_FRAGMENT_SHADER, desc.fragment}};
    for (const auto& define : desc.vertex_defines) stages.front().defines.push_back({define.name, define.value});
    if (!desc.geometry.empty()) stages.push_back({GL_GEOMETRY_SHADER, desc.geometry});
    program = gl::BuildProgram(stages);
    mode = Convert(desc.topology).gl;
    gl::CreateVertexArrays(1, &vao);
    for (auto b : desc.bindings) gl::VertexArrayBindingDivisor(vao, b.binding, b.instance ? 1 : 0);
    for (auto a : desc.attributes)
    {
        gl::EnableVertexArrayAttrib(vao, a.location);
        gl::VertexArrayAttribBinding(vao, a.location, a.binding);
        if (a.format == VertexFormat::UInt)
            gl::VertexArrayAttribIFormat(vao, a.location, 1, GL_UNSIGNED_INT, a.offset);
        else
        {
            const bool packed = a.format == VertexFormat::RGBA8;
            gl::VertexArrayAttribFormat(
                vao,
                a.location,
                Convert(a.format).components,
                packed ? GL_UNSIGNED_BYTE : GL_FLOAT,
                packed ? GL_TRUE : GL_FALSE,
                a.offset);
        }
    }
    if (desc.constant_bytes)
    {
        gl::CreateBuffers(1, &constants);
        gl::NamedBufferStorage(constants, (desc.constant_bytes + 15u) & ~15u, nullptr, GL_DYNAMIC_STORAGE_BIT);
    }
}
void Pipeline::State::BuildVulkan()
{
    auto& device = owner->Vulkan().GetDeviceContext();
    DescriptorSets descriptors;
    if (desc.textures) descriptors = Samplers(device, desc.textures);
    const auto view = descriptors.GetLayoutView();
    const auto range = vk::PushConstantRange{Stages(desc.constant_stage), 0, desc.constant_bytes};
    layout = PipelineLayout(device, {&view, desc.textures ? 1u : 0u}, {&range, desc.constant_bytes ? 1u : 0u});
    GraphicsPipelineBuilder builder(*owner);
    builder.Layout(layout).Topology(Convert(desc.topology).vk);
    const auto vertex = device.LoadShaderModule(desc.vertex);
    const auto fragment = device.LoadShaderModule(desc.fragment);
    std::vector<vk::SpecializationMapEntry> entries;
    std::vector<u32> values;
    const auto& constants_by_name = vertex.GetInterface()->specialization_constants;
    for (const auto& define : desc.vertex_defines)
    {
        auto it = std::ranges::find(constants_by_name, define.name, &ShaderSpecializationConstant::name);
        if (it == constants_by_name.end() || it->type != ShaderScalarType::Int32)
            throw std::invalid_argument("Expected signed integer vertex specialization constant " + define.name);
        entries.emplace_back(it->id, static_cast<u32>(values.size() * sizeof(u32)), sizeof(u32));
        values.push_back(static_cast<u32>(define.value));
    }
    auto stages = ShaderStages{
        {vk::PipelineShaderStageCreateInfo{}
             .setStage(vk::ShaderStageFlagBits::eVertex)
             .setModule(vertex.GetHandle())
             .setPName("main")},
        {vertex.GetInterface()},
        std::move(entries),
        std::move(values)};
    stages.Append(ShaderStages{vk::ShaderStageFlagBits::eFragment, fragment});
    ShaderModule geometry;
    if (!desc.geometry.empty())
    {
        geometry = device.LoadShaderModule(desc.geometry);
        stages.Append(ShaderStages{vk::ShaderStageFlagBits::eGeometry, geometry});
    }
    builder.Stages(stages);
    for (auto b : desc.bindings)
        builder.VertexBinding(
            b.binding,
            b.stride,
            b.instance ? vk::VertexInputRate::eInstance : vk::VertexInputRate::eVertex);
    for (auto a : desc.attributes) builder.VertexAttribute(a.location, a.binding, Convert(a.format).format, a.offset);
    if (has_depth) builder.DepthFormat(owner->Vulkan().GetDepthFormat());
    if (has_stencil) builder.StencilFormat(owner->Vulkan().GetDepthFormat());
    if (desc.depth != Depth::Disabled)
        builder.DepthTest(desc.depth == Depth::Less ? vk::CompareOp::eLess : vk::CompareOp::eAlways);
    if (desc.target != Target::Display) builder.ColorFormat(TargetFormat(desc.target));
    if (desc.cull_clockwise) builder.CullMode(vk::CullModeFlagBits::eBack, vk::FrontFace::eClockwise);
    if (desc.blend == Blend::Straight)
        builder.AlphaBlend();
    else if (desc.blend != Blend::Disabled)
    {
        using C = vk::ColorComponentFlagBits;
        using F = vk::BlendFactor;
        auto op = desc.blend == Blend::Max ? vk::BlendOp::eMax : vk::BlendOp::eAdd;
        builder.Blend(
            vk::PipelineColorBlendAttachmentState{}
                .setBlendEnable(true)
                .setColorBlendOp(op)
                .setAlphaBlendOp(op)
                .setSrcColorBlendFactor(desc.blend == Blend::StraightReplaceAlpha ? F::eSrcAlpha : F::eOne)
                .setSrcAlphaBlendFactor(F::eOne)
                .setDstColorBlendFactor(F::eOneMinusSrcAlpha)
                .setDstAlphaBlendFactor(desc.blend == Blend::StraightReplaceAlpha ? F::eZero : F::eOneMinusSrcAlpha)
                .setColorWriteMask(C::eR | C::eG | C::eB | C::eA));
    }
    if (!desc.color_write) builder.ColorWriteMask({});
    if (const auto& stencil = desc.stencil; stencil.compare != StencilCompare::Disabled)
    {
        auto face = [&](StencilOp pass)
        {
            return vk::StencilOpState{
                Convert(stencil.fail).vk,
                Convert(pass).vk,
                Convert(stencil.depth_fail).vk,
                Convert(stencil.compare).vk,
                stencil.compare_mask,
                stencil.write_mask,
                stencil.reference};
        };
        builder.StencilTest(face(stencil.front_pass), face(stencil.back_pass));
    }
    pipeline = builder.Build();
}

Pipeline Graphics::CreatePipeline(const PipelineDesc& desc)
{
    const auto& resolution = state_->app.GetResolution();
    const bool has_depth = desc.target == Target::Display && state_->app.IsDepthBufferEnabled();
    const bool has_stencil = desc.target == Target::Display && state_->app.IsStencilBufferEnabled();
    if (desc.depth != Depth::Disabled && (!has_depth || !resolution.Enabled(Feature::Depth)))
        throw std::invalid_argument("Depth pipeline requires an enabled depth attachment");
    if (!desc.geometry.empty() && !resolution.Enabled(Feature::Geometry))
        throw std::invalid_argument("Geometry shaders unavailable or disabled");
    if (desc.target == Target::RGBA32Float && !resolution.Enabled(Feature::FloatAccumulation))
        throw std::invalid_argument("Float accumulation target unavailable or disabled");
    if (desc.constant_bytes % 4 || desc.constant_bytes > 128)
        throw std::invalid_argument("Constants must be 4-byte aligned and at most 128 bytes");
    const auto& limits = state_->app.GetCapabilities().limits;
    if (desc.textures > limits.max_sampled_textures)
        throw std::invalid_argument("Too many fragment textures for this device");
    // Portable vertex layout limits guaranteed by both APIs.
    for (auto binding : desc.bindings)
    {
        if (!binding.stride || binding.stride > 2048 || binding.binding >= 16 ||
            std::ranges::count(desc.bindings, binding.binding, &VertexBinding::binding) != 1)
            throw std::invalid_argument("Invalid or duplicate vertex buffer binding");
    }
    for (auto attribute : desc.attributes)
    {
        const auto binding = std::ranges::find(desc.bindings, attribute.binding, &VertexBinding::binding);
        const u32 bytes =
            attribute.format == VertexFormat::RGBA8 ? 4u : 4u * static_cast<u32>(Convert(attribute.format).components);
        if (binding == desc.bindings.end() || attribute.location >= limits.max_vertex_attributes ||
            attribute.offset > binding->stride || bytes > binding->stride - attribute.offset ||
            std::ranges::count(desc.attributes, attribute.location, &VertexAttribute::location) != 1)
            throw std::invalid_argument("Invalid or duplicate vertex attribute");
    }
    if (desc.stencil.compare != StencilCompare::Disabled && (!has_stencil || !resolution.Enabled(Feature::Stencil)))
        throw std::invalid_argument("Stencil pipeline requires a stencil attachment");
    Pipeline result;
    auto& p = *(result.state_ = std::make_shared<Pipeline::State>());
    p.owner = &state_->app;
    p.desc = desc;
    p.has_depth = has_depth;
    p.has_stencil = has_stencil;
    p.textures.resize(desc.textures);
    if (p.owner->IsOpenGL())
        p.BuildGL();
    else
        p.BuildVulkan();
    return result;
}

void Graphics::SetPipeline(const Pipeline& pipeline)
{
    auto& app = state_->app;
    if (!pipeline.state_ || pipeline.state_->owner != &app) throw std::invalid_argument("Invalid pipeline");
    auto& p = *pipeline.state_;
    const auto& d = p.desc;
    if (d.target != (state_->target ? state_->target->format : Target::Display))
        throw std::logic_error("Pipeline color format does not match target");
    if (d.target == Target::Display &&
        (p.has_depth != app.IsDepthBufferEnabled() || p.has_stencil != app.IsStencilBufferEnabled()))
        throw std::logic_error("Recreate display pipelines after changing depth or stencil attachments");
    state_->pipeline = pipeline.state_;
    if (app.IsOpenGL())
    {
        gl::UseProgram(p.program);
        gl::BindVertexArray(p.vao);
        if (d.topology == Topology::PointList)
            gl::Enable(GL_PROGRAM_POINT_SIZE);
        else
            gl::Disable(GL_PROGRAM_POINT_SIZE);
        if (p.constants) gl::BindBufferBase(GL_UNIFORM_BUFFER, 7, p.constants);
        if (d.depth == Depth::Disabled)
            gl::Disable(GL_DEPTH_TEST);
        else
        {
            gl::Enable(GL_DEPTH_TEST);
            gl::DepthMask(GL_TRUE);
            gl::DepthFunc(d.depth == Depth::Less ? GL_LESS : GL_ALWAYS);
        }
        const auto& stencil = d.stencil;
        gl::ColorMask(d.color_write, d.color_write, d.color_write, d.color_write);
        if (stencil.compare == StencilCompare::Disabled)
            gl::Disable(GL_STENCIL_TEST);
        else
        {
            gl::Enable(GL_STENCIL_TEST);
            gl::StencilMask(stencil.write_mask);
            gl::StencilFunc(Convert(stencil.compare).gl, stencil.reference, stencil.compare_mask);
            gl::StencilOpSeparate(
                GL_FRONT,
                Convert(stencil.fail).gl,
                Convert(stencil.depth_fail).gl,
                Convert(stencil.front_pass).gl);
            gl::StencilOpSeparate(
                GL_BACK,
                Convert(stencil.fail).gl,
                Convert(stencil.depth_fail).gl,
                Convert(stencil.back_pass).gl);
        }
        gl::FrontFace(d.cull_clockwise ? GL_CW : GL_CCW);
        if (d.cull_clockwise)
        {
            gl::Enable(GL_CULL_FACE);
            gl::CullFace(GL_BACK);
        }
        else
            gl::Disable(GL_CULL_FACE);
        if (d.blend != Blend::Disabled)
        {
            gl::Enable(GL_BLEND);
            gl::BlendEquation(d.blend == Blend::Max ? GL_MAX : GL_FUNC_ADD);
            gl::BlendFuncSeparate(
                d.blend == Blend::Straight || d.blend == Blend::StraightReplaceAlpha ? GL_SRC_ALPHA : GL_ONE,
                GL_ONE_MINUS_SRC_ALPHA,
                GL_ONE,
                d.blend == Blend::StraightReplaceAlpha ? GL_ZERO : GL_ONE_MINUS_SRC_ALPHA);
        }
        else
            gl::Disable(GL_BLEND);
    }
    else
    {
        state_->app.RetainForFrame(state_->pipeline);
        app.Vulkan().GetCurrentCommandBuffer().bindPipeline(vk::PipelineBindPoint::eGraphics, p.pipeline.get());
    }
}
void Graphics::SetConstants(std::span<const std::byte> bytes)
{
    auto& app = state_->app;
    if (!state_->pipeline || bytes.empty() || bytes.size() != state_->pipeline->desc.constant_bytes)
        throw std::invalid_argument("Constants do not match pipeline layout");
    auto& p = *state_->pipeline;
    if (app.IsOpenGL())
        gl::NamedBufferSubData(p.constants, 0, static_cast<GLsizeiptr>(bytes.size()), bytes.data());
    else
        app.Vulkan().GetCurrentCommandBuffer().pushConstants(
            p.layout.GetHandle(),
            Stages(p.desc.constant_stage),
            0,
            p.desc.constant_bytes,
            bytes.data());
}

}  // namespace klvk::rhi
