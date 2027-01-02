#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "edt/math/matrix.hpp"
#include "klvk/rhi/topology.hpp"

namespace klvk
{
class Application;
}
namespace klvk::rhi
{
enum class VertexFormat : std::uint8_t
{
    Float,
    Float2,
    Float3,
    Float4,
    UInt,
    RGBA8
};
enum class Blend : std::uint8_t
{
    Disabled,
    Straight,
    Max,
    Premultiplied,
    StraightReplaceAlpha
};
enum class Target : std::uint8_t
{
    Display,
    RGBA8,
    RGBA8Depth,
    RGBA32Float
};
enum class Depth : std::uint8_t
{
    Disabled,
    Less,
    Always
};
enum class StencilCompare : std::uint8_t
{
    Disabled,
    Always,
    Equal,
    NotEqual
};
enum class StencilOp : std::uint8_t
{
    Keep,
    Zero,
    Replace,
    Invert,
    IncrementWrap,
    DecrementWrap
};
struct Stencil
{
    StencilCompare compare = StencilCompare::Disabled;
    StencilOp front_pass = StencilOp::Keep;
    StencilOp back_pass = StencilOp::Keep;
    StencilOp fail = StencilOp::Keep;
    StencilOp depth_fail = StencilOp::Keep;
    uint8_t compare_mask = 0xff;
    uint8_t write_mask = 0xff;
    uint8_t reference = 0;
};
enum class BufferUsage : std::uint8_t
{
    Vertex,
    StorageVertex,
    Index
};
enum class Stage : std::uint8_t
{
    Vertex,
    Fragment,
    Both
};
struct R8Region
{
    edt::Vec2<uint32_t> offset;
    edt::Vec2<uint32_t> size;
    std::span<const uint8_t> pixels;
};
struct VertexBinding
{
    uint32_t binding{};
    uint32_t stride{};
    bool instance = false;
};
struct VertexAttribute
{
    uint32_t location;
    uint32_t binding;
    VertexFormat format;
    uint32_t offset;
};
struct VertexDefine
{
    std::string name;
    int32_t value;
    [[nodiscard]] static VertexDefine Load(const std::filesystem::path& config, std::string name, int32_t fallback = 0);
};
struct PipelineDesc
{
    std::filesystem::path vertex, fragment;
    std::vector<VertexBinding> bindings{};
    std::vector<VertexAttribute> attributes{};
    // Fragment combined image samplers at consecutive bindings starting at zero.
    uint32_t textures = 0;
    uint32_t constant_bytes = 0;
    Depth depth = Depth::Disabled;
    Blend blend = Blend::Disabled;
    Topology topology = Topology::TriangleList;
    Stage constant_stage = Stage::Vertex;
    bool cull_clockwise = false;
    Target target = Target::Display;
    std::filesystem::path geometry{};
    Stencil stencil{};
    bool color_write = true;
    std::vector<VertexDefine> vertex_defines{};
};

class Buffer
{
    friend struct NativeBuffer;
    friend class Graphics;
    struct State;
    std::shared_ptr<State> state_;

public:
    Buffer();
    ~Buffer();
    Buffer(Buffer&&) noexcept;
    Buffer& operator=(Buffer&&) noexcept;
    [[nodiscard]] size_t Size() const noexcept;
    // Write immediately, before recording any draw that reads this storage.
    // For dynamic data keep one buffer per Application::kFramesInFlight slot,
    // selected by GetFrameInFlightIndex(). Use separate storage for additional
    // uploads in the same frame. Commands retain resources, not previous contents.
    void Write(std::span<const std::byte>);
};
class Texture
{
    friend class Graphics;
    friend struct NativeTexture;
    friend class Pipeline;
    struct State;
    std::shared_ptr<State> state_;

public:
    Texture();
    ~Texture();
    [[nodiscard]] edt::Vec2<uint32_t> Size() const noexcept;
    [[nodiscard]] uint64_t Id() const noexcept;
    Texture(Texture&&) noexcept;
    Texture& operator=(Texture&&) noexcept;
};
class Pipeline
{
    friend class Graphics;
    struct State;
    std::shared_ptr<State> state_;

public:
    Pipeline();
    ~Pipeline();
    Pipeline(Pipeline&&) noexcept;
    Pipeline& operator=(Pipeline&&) noexcept;
};
// Create resources after Application::Initialize and destroy them before the application.
// Graphics can be a direct member. It does not acquire a backend until the first operation.
class Graphics
{
    struct State;
    std::unique_ptr<State> state_;
    Texture CreateTexture(edt::Vec2<uint32_t>, std::span<const uint8_t>, bool grayscale);

public:
    explicit Graphics(Application&);
    ~Graphics();
    [[nodiscard]] Application& GetApplication() const;
    Buffer CreateBuffer(BufferUsage, size_t bytes);
    Texture CreateRgba8(edt::Vec2<uint32_t>, std::span<const uint8_t>);
    Texture CreateR8(edt::Vec2<uint32_t>, std::span<const uint8_t>);
    // Upload disjoint, tightly packed regions in BeforeSwapchainRender, before sampling.
    void UploadR8(Texture&, std::span<const R8Region>);
    Texture CreateFromEncoded(std::span<const uint8_t>);
    // Additional color passes run in BeforeSwapchainRender. EndTarget makes the
    // result available to subsequent passes as a top-left-origin sampled texture.
    Texture CreateTarget(edt::Vec2<uint32_t>, Target target = Target::RGBA8);
    void BeginTarget(const Texture&, std::array<float, 4> clear = {}, bool preserve = false);
    void EndTarget();
    void RenderTarget(const Texture& texture, std::array<float, 4> clear, bool preserve, auto&& draw)
    {
        BeginTarget(texture, clear, preserve);
        try
        {
            draw();
        }
        catch (...)
        {
            EndTarget();
            throw;
        }
        EndTarget();
    }

    struct Capture
    {
        uint64_t frame;
        edt::Vec2<uint32_t> size;
        std::vector<uint8_t> rgba;
    };
    void CaptureTarget(const Texture&, std::function<void(Capture)>);
    // Configure the display depth/stencil attachments before creating pipelines.
    // Changing those attachments requires rebuilding affected display pipelines.
    Pipeline CreatePipeline(const PipelineDesc&);
    // Pixel coordinates measured from the top left. Also sets the scissor.
    void SetViewport(edt::Vec2f origin, edt::Vec2f extent);
    // Select a pipeline before binding vertex/index buffers, constants or textures.
    void SetPipeline(const Pipeline&);
    void SetConstants(std::span<const std::byte>);
    void SetTexture(uint32_t binding, const Texture&);
    void SetVertexBuffer(uint32_t binding, const Buffer&);
    // Indices are unsigned 32-bit integers.
    void SetIndexBuffer(const Buffer&);
    void Draw(uint32_t vertices, uint32_t instances = 1, uint32_t first_instance = 0);
    void DrawIndexed(uint32_t indices, uint32_t instances = 1, uint32_t first_instance = 0);
    void WaitIdle() noexcept;
};
}  // namespace klvk::rhi
