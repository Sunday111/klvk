#include <algorithm>
#include <atomic>
#include <stdexcept>

#include "graphics_state.hpp"
#include "klvk/image/image_decoder.hpp"
#if KLVK_ENABLE_VULKAN
#include "klvk/vulkan/device_context.hpp"
#endif
#include "native.hpp"

namespace klvk::rhi
{
#if KLVK_ENABLE_VULKAN
DescriptorSets Samplers(DeviceContext& device, u32 count)
{
    DescriptorSets::Builder builder(device);
    for (u32 i = 0; i < count; ++i)
    {
        builder.Binding(i, vk::DescriptorType::eCombinedImageSampler, vk::ShaderStageFlagBits::eFragment);
    }
    return builder.Build();
}
#endif

Texture::State::State()
{
    static std::atomic<u64> next_id{1};
    id = next_id.fetch_add(1, std::memory_order_relaxed);
}

Buffer::Buffer() = default;
Buffer::~Buffer() = default;
Buffer::Buffer(Buffer&&) noexcept = default;
Buffer& Buffer::operator=(Buffer&&) noexcept = default;
size_t Buffer::Size() const noexcept
{
    return state_ ? state_->size : 0;
}
void Buffer::Write(std::span<const std::byte> bytes)
{
    if (bytes.empty()) return;
    if (bytes.size() > Size()) throw std::out_of_range("Buffer upload exceeds capacity");
#if KLVK_ENABLE_OPENGL
    if (state_->name)
    {
        gl::NamedBufferSubData(state_->name, 0, static_cast<GLsizeiptr>(bytes.size()), bytes.data());
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    state_->buffer.Write(bytes);
#endif
}

Texture::Texture() = default;
Texture::~Texture() = default;
Texture::Texture(Texture&&) noexcept = default;
Texture& Texture::operator=(Texture&&) noexcept = default;
edt::Vec2<u32> Texture::Size() const noexcept
{
    return state_ ? state_->size : edt::Vec2<u32>{};
}
u64 Texture::Id() const noexcept
{
    return state_ ? state_->id : 0;
}
Application* NativeTexture::Owner(const Texture& t)
{
    return t.state_ ? t.state_->owner : nullptr;
}
bool NativeTexture::Initialized(const Texture& t)
{
    return t.state_ && t.state_->initialized;
}
#if KLVK_ENABLE_VULKAN
vk::ImageView NativeTexture::View(const Texture& t)
{
    return t.state_->View();
}
vk::Sampler NativeTexture::Sampler(const Texture& t)
{
    return t.state_->Sampler();
}
#endif
#if KLVK_ENABLE_OPENGL
GLuint NativeTexture::Name(const Texture& t)
{
    return t.state_->name;
}
#endif

NativeBuffer NativeBuffer::Storage(Graphics& graphics, const Buffer& buffer)
{
    if (!buffer.state_ || buffer.state_->owner != &graphics.GetApplication() ||
        buffer.state_->usage != BufferUsage::StorageVertex)
    {
        throw std::invalid_argument("Expected a storage buffer from this application");
    }
    NativeBuffer result{};
    result.lifetime = buffer.state_;
#if KLVK_ENABLE_VULKAN
    result.handle = buffer.state_->buffer.GetHandle();
#endif
#if KLVK_ENABLE_OPENGL
    result.name = buffer.state_->name;
#endif
    return result;
}

Buffer Graphics::CreateBuffer(BufferUsage usage, size_t bytes)
{
    if (!bytes) throw std::invalid_argument("Buffer size must be positive");
    if (usage == BufferUsage::StorageVertex && (!state_->app.GetResolution().Enabled(Feature::Compute) ||
                                                bytes > state_->app.GetCapabilities().limits.max_storage_range))
    {
        throw std::invalid_argument("Storage buffer exceeds device capability or compute is disabled");
    }
    Buffer result;
    auto& b = *(result.state_ = std::make_shared<Buffer::State>());
    b.owner = &state_->app;
    b.usage = usage;
    b.size = bytes;
#if KLVK_ENABLE_OPENGL
    if (b.owner->IsOpenGL())
    {
        gl::CreateBuffers(1, &b.name);
        gl::NamedBufferStorage(b.name, static_cast<GLsizeiptr>(bytes), nullptr, GL_DYNAMIC_STORAGE_BIT);
        return result;
    }
#endif
#if KLVK_ENABLE_VULKAN
    using U = vk::BufferUsageFlagBits;
    vk::BufferUsageFlags flags = usage == BufferUsage::Index ? U::eIndexBuffer : U::eVertexBuffer;
    if (usage == BufferUsage::StorageVertex) flags |= U::eStorageBuffer;
    b.buffer = GpuBuffer(b.owner->Vulkan().GetDeviceContext(), flags, bytes, true);
#endif
    return result;
}

Texture Graphics::CreateTexture(edt::Vec2<u32> size, std::span<const u8> pixels, bool grayscale)
{
    if (std::max(size.x(), size.y()) > state_->app.GetCapabilities().limits.max_texture_size)
    {
        throw std::invalid_argument("Texture exceeds maximum device size");
    }
    const auto count = static_cast<u64>(size.x()) * size.y();
    if (!count || pixels.size() % (grayscale ? 1 : 4) || pixels.size() / (grayscale ? 1 : 4) != count)
    {
        throw std::invalid_argument("Pixel data size does not match texture extent");
    }
    Texture result;
    auto& t = *(result.state_ = std::make_shared<Texture::State>());
    t.owner = &state_->app;
    t.size = size;
    t.grayscale = grayscale;
    t.initialized = true;
#if KLVK_ENABLE_OPENGL
    if (t.owner->IsOpenGL())
    {
        gl::CreateTextures(GL_TEXTURE_2D, 1, &t.name);
        gl::TextureStorage2D(
            t.name,
            1,
            grayscale ? GL_R8 : GL_RGBA8,
            static_cast<GLsizei>(size.x()),
            static_cast<GLsizei>(size.y()));
        gl::TextureParameteri(t.name, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl::PixelStorei(GL_UNPACK_ALIGNMENT, 1);
        gl::TextureSubImage2D(
            t.name,
            0,
            0,
            0,
            static_cast<GLsizei>(size.x()),
            static_cast<GLsizei>(size.y()),
            grayscale ? GL_RED : GL_RGBA,
            GL_UNSIGNED_BYTE,
            pixels.data());
        gl::PixelStorei(GL_UNPACK_ALIGNMENT, 4);
        return result;
    }
#endif
#if KLVK_ENABLE_VULKAN
    auto& device = t.owner->Vulkan().GetDeviceContext();
    t.texture =
        grayscale ? klvk::Texture::CreateR8(device, size, pixels) : klvk::Texture::CreateRgba8(device, size, pixels);
    t.Bind(device);
#endif
    return result;
}
Texture Graphics::CreateRgba8(edt::Vec2<u32> size, std::span<const u8> pixels)
{
    return CreateTexture(size, pixels, false);
}
Texture Graphics::CreateR8(edt::Vec2<u32> size, std::span<const u8> pixels)
{
    return CreateTexture(size, pixels, true);
}
void Graphics::UploadR8(Texture& texture, std::span<const R8Region> regions)
{
    if (regions.empty()) return;
    auto& app = state_->app;
    if (!texture.state_ || texture.state_->owner != &app || !texture.state_->grayscale || state_->target)
    {
        throw std::invalid_argument("Expected an R8 texture outside a render pass");
    }
    app.CheckTargetAccess();
    auto& t = *texture.state_;
    size_t total = 0;
    for (const auto& region : regions)
    {
        const auto width = region.size.x(), height = region.size.y();
        if (!width || !height || width > t.size.x() || height > t.size.y() || region.offset.x() > t.size.x() - width ||
            region.offset.y() > t.size.y() - height || region.pixels.size() != static_cast<size_t>(width) * height ||
            region.pixels.size() > SIZE_MAX - total)
        {
            throw std::invalid_argument("Invalid R8 region");
        }
        total += region.pixels.size();
    }
#if KLVK_ENABLE_OPENGL
    if (app.IsOpenGL())
    {
        gl::PixelStorei(GL_UNPACK_ALIGNMENT, 1);
        for (const auto& region : regions)
        {
            gl::TextureSubImage2D(
                t.name,
                0,
                static_cast<GLint>(region.offset.x()),
                static_cast<GLint>(region.offset.y()),
                static_cast<GLsizei>(region.size.x()),
                static_cast<GLsizei>(region.size.y()),
                GL_RED,
                GL_UNSIGNED_BYTE,
                region.pixels.data());
        }
        gl::PixelStorei(GL_UNPACK_ALIGNMENT, 4);
        return;
    }
#endif

#if KLVK_ENABLE_VULKAN
    // The slot fence protects reuse across frames. Separate batches in the same
    // frame must never overwrite bytes referenced by an earlier copy.
    state_->app.RetainForFrame(texture.state_);
    auto& slot = state_->frames[app.GetFrameInFlightIndex()];
    if (slot.id != app.GetFrameId())
    {
        slot.next_staging = 0;
        slot.id = app.GetFrameId();
    }
    if (slot.next_staging == slot.staging.size()) slot.staging.emplace_back();
    auto& staging = slot.staging[slot.next_staging++];
    if (!staging || staging->GetSize() < total)
    {
        staging = std::make_shared<GpuBuffer>(
            app.Vulkan().GetDeviceContext(),
            vk::BufferUsageFlagBits::eTransferSrc,
            std::max<size_t>(4096, total),
            GpuBufferHostAccess::SequentialWrite);
    }
    size_t offset = 0;
    std::vector<klvk::Texture::RegionUpdate> copies;
    copies.reserve(regions.size());
    for (const auto& region : regions)
    {
        staging->Write(std::as_bytes(region.pixels), offset);
        copies.push_back({.buffer_offset = offset, .offset = region.offset, .size = region.size});
        offset += region.pixels.size();
    }
    app.RetainForFrame(staging);
    t.texture->RecordRegionUpdates(app.Vulkan().GetCurrentCommandBuffer(), staging->GetHandle(), copies);
#endif
}

Texture Graphics::CreateFromEncoded(std::span<const u8> encoded)
{
    auto image = DecodeImage(encoded, PixelFormat::RGBA8);
    if (!image) throw std::invalid_argument("Could not decode texture");
    return CreateRgba8(image->size, image->pixels);
}

}  // namespace klvk::rhi
