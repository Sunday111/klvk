#include "context.hpp"

#include "klvk/opengl/loader.hpp"
#include "klvk/window.hpp"
#include "platform/glfw/glfw_state.hpp"

#define GLFW_INCLUDE_NONE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLFW/glfw3.h>
#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace klvk::gl
{
namespace
{
using Size = edt::Vec2<u32>;

void LoadFunctions(auto resolve)
{
#define KLVK_GL_PROC(type, name)                        \
    name = reinterpret_cast<type>(resolve("gl" #name)); \
    if (!name) throw std::runtime_error("OpenGL 4.5 entry point unavailable: gl" #name);
#include "klvk/opengl/functions.inc"
#undef KLVK_GL_PROC
}

bool ForceSoftware()
{
    const char* flag = std::getenv("LIBGL_ALWAYS_SOFTWARE");
    if (!flag) return false;
    constexpr std::array<std::string_view, 7> enabled{"1", "true", "TRUE", "yes", "YES", "on", "ON"};
    return std::ranges::find(enabled, flag) != enabled.end();
}

class Egl
{
    struct Library
    {
        void* handle = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
        ~Library()
        {
            if (handle) dlclose(handle);
        }

        template <typename T>
        T Load(const char* name) const
        {
            auto symbol = handle ? dlsym(handle, name) : nullptr;
            if (!symbol) throw std::runtime_error(std::string("EGL 1.5 unavailable: ") + name);
            return reinterpret_cast<T>(symbol);
        }
    } library;

    static constexpr EGLenum api = EGL_OPENGL_API;
    PFNEGLGETPLATFORMDISPLAYPROC get_display = library.Load<PFNEGLGETPLATFORMDISPLAYPROC>("eglGetPlatformDisplay");
    PFNEGLINITIALIZEPROC initialize = library.Load<PFNEGLINITIALIZEPROC>("eglInitialize");
    PFNEGLTERMINATEPROC terminate = library.Load<PFNEGLTERMINATEPROC>("eglTerminate");
    PFNEGLCHOOSECONFIGPROC choose_config = library.Load<PFNEGLCHOOSECONFIGPROC>("eglChooseConfig");
    PFNEGLBINDAPIPROC bind_api = library.Load<PFNEGLBINDAPIPROC>("eglBindAPI");
    PFNEGLCREATECONTEXTPROC create = library.Load<PFNEGLCREATECONTEXTPROC>("eglCreateContext");
    PFNEGLDESTROYCONTEXTPROC destroy = library.Load<PFNEGLDESTROYCONTEXTPROC>("eglDestroyContext");
    PFNEGLMAKECURRENTPROC make_current = library.Load<PFNEGLMAKECURRENTPROC>("eglMakeCurrent");
    PFNEGLGETPROCADDRESSPROC resolve = library.Load<PFNEGLGETPROCADDRESSPROC>("eglGetProcAddress");
    EGLDisplay display{};
    EGLContext context{};

    void Reset()
    {
        if (!display) return;
        if (context)
        {
            make_current(display, nullptr, nullptr, nullptr);
            destroy(display, context);
            context = nullptr;
        }
        terminate(display);
        display = nullptr;
    }

    bool Try(EGLenum platform, void* device, const auto& validate, std::string& failures)
    {
        auto candidate = get_display(platform, device, nullptr);
        if (!candidate || !initialize(candidate, nullptr, nullptr)) return false;
        display = candidate;
        constexpr std::array<EGLint, 5> options{
            EGL_SURFACE_TYPE,
            EGL_PBUFFER_BIT,
            EGL_RENDERABLE_TYPE,
            EGL_OPENGL_BIT,
            EGL_NONE};
        constexpr std::array<EGLint, 7> attributes{
            EGL_CONTEXT_MAJOR_VERSION,
            4,
            EGL_CONTEXT_MINOR_VERSION,
            5,
            EGL_CONTEXT_OPENGL_PROFILE_MASK,
            EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
            EGL_NONE};
        EGLConfig config{};
        EGLint count{};
        if (bind_api(api) && choose_config(display, options.data(), &config, 1, &count) && count)
        {
            context = create(display, config, nullptr, attributes.data());
            if (context && make_current(display, nullptr, nullptr, context))
            {
                try
                {
                    LoadFunctions(resolve);
                    validate();
                    return true;
                }
                catch (const std::runtime_error& error)
                {
                    failures += '\n';
                    failures += error.what();
                }
            }
        }
        Reset();
        return false;
    }

public:
    ~Egl() { Reset(); }

    void Select(const auto& validate, bool hardware_only, bool software_only)
    {
        std::string failures;
        std::vector<EGLDeviceEXT> software;
        auto query = reinterpret_cast<PFNEGLQUERYDEVICESEXTPROC>(resolve("eglQueryDevicesEXT"));
        auto info = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC>(resolve("eglQueryDeviceStringEXT"));
        EGLint count{};
        if (query && info && query(0, nullptr, &count) && count > 0)
        {
            std::vector<EGLDeviceEXT> devices(static_cast<size_t>(count));
            if (query(count, devices.data(), &count))
            {
                devices.resize(static_cast<size_t>(count));
                for (auto device : devices)
                {
                    const auto* extensions = info(device, EGL_EXTENSIONS);
                    if (extensions && std::string_view(extensions).contains("EGL_MESA_device_software"))
                    {
                        software.push_back(device);
                    }
                    else if (!software_only && Try(EGL_PLATFORM_DEVICE_EXT, device, validate, failures))
                    {
                        return;
                    }
                }
            }
        }
        if (!software_only && Try(EGL_PLATFORM_SURFACELESS_MESA, nullptr, validate, failures)) return;
        if (!hardware_only)
        {
            for (auto device : software)
            {
                if (Try(EGL_PLATFORM_DEVICE_EXT, device, validate, failures)) return;
            }
        }
        if (software_only && Try(EGL_PLATFORM_SURFACELESS_MESA, nullptr, validate, failures)) return;
        throw std::runtime_error("Unable to create a compatible EGL OpenGL 4.5 core context" + failures);
    }
};

u32 Limit(GLenum token)
{
    GLint value{};
    GetIntegerv(token, &value);
    return static_cast<u32>(value);
}

rhi::FormatSupport FormatProperties(GLenum format)
{
    auto query = [format](GLenum token)
    {
        GLint value{};
        GetInternalformativ(GL_TEXTURE_2D, format, token, 1, &value);
        return value != GL_NONE;
    };
    rhi::FormatSupport result;
    result.sampled = query(GL_FRAGMENT_TEXTURE);
    result.attachment = query(GL_FRAMEBUFFER_RENDERABLE);
    result.blend = query(GL_COLOR_COMPONENTS) && query(GL_FRAMEBUFFER_BLEND);
    // GL_READ_PIXELS reports a preferred path and can return NONE on Mesa.
    // Every renderable format here has a core glReadPixels conversion.
    result.readback = result.attachment;
    if (result.attachment)
    {
        result.sample_counts = 1;
        std::array<GLint, 32> samples{};
        GetInternalformativ(
            GL_TEXTURE_2D_MULTISAMPLE,
            format,
            GL_SAMPLES,
            static_cast<GLsizei>(samples.size()),
            samples.data());
        for (auto n : samples)
        {
            if (n > 0 && (n & (n - 1)) == 0) result.sample_counts |= static_cast<u32>(n);
        }
    }
    return result;
}
}  // namespace

struct Context::State
{
    GLFWwindow* window{};
    GLFWwindow* producer{};
    std::unique_ptr<Egl> egl;
    GLuint framebuffer{}, color{}, depth{};
    Size size{};

    void Release()
    {
        if (framebuffer) DeleteFramebuffers(1, &framebuffer);
        if (color) DeleteTextures(1, &color);
        if (depth) DeleteRenderbuffers(1, &depth);
        framebuffer = color = depth = 0;
        size = {};
    }

    ~State()
    {
        Release();
        if (window && glfwGetCurrentContext() == window) glfwMakeContextCurrent(nullptr);
    }

    void Resize(Size extent)
    {
        if (extent == size && framebuffer) return;
        if (!extent.x() || !extent.y() || extent.Max() > Limit(GL_MAX_TEXTURE_SIZE) ||
            extent.Max() > Limit(GL_MAX_RENDERBUFFER_SIZE))
        {
            throw std::runtime_error("Invalid OpenGL framebuffer dimensions");
        }
        Release();
        const auto dimensions = extent.Cast<GLsizei>();
        CreateTextures(GL_TEXTURE_2D, 1, &color);
        TextureStorage2D(color, 1, GL_RGBA8, dimensions.x(), dimensions.y());
        CreateRenderbuffers(1, &depth);
        NamedRenderbufferStorage(depth, GL_DEPTH24_STENCIL8, dimensions.x(), dimensions.y());
        CreateFramebuffers(1, &framebuffer);
        NamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, color, 0);
        NamedFramebufferRenderbuffer(framebuffer, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
        if (!framebuffer || !depth || !color ||
            CheckNamedFramebufferStatus(framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            throw std::runtime_error("Incomplete OpenGL frame target");
        }
        size = extent;
    }
};

Context::Context(
    Window& window,
    const rhi::RenderingSettings& settings,
    const rhi::Requirements& requirements,
    bool hardware_only)
    : state_(std::make_unique<State>())
{
    const bool software_only = ForceSoftware();
    if (software_only && hardware_only) throw std::runtime_error("LIBGL_ALWAYS_SOFTWARE requested software OpenGL");
    const auto validate = [&]
    {
        const u32 major = Limit(GL_MAJOR_VERSION);
        if (major < 4 || (major == 4 && Limit(GL_MINOR_VERSION) < 5) ||
            !(Limit(GL_CONTEXT_PROFILE_MASK) & GL_CONTEXT_CORE_PROFILE_BIT))
        {
            throw std::runtime_error("OpenGL 4.5 Core is required");
        }
        const auto caps = Capabilities();
        if (hardware_only && caps.software) throw std::runtime_error(caps.name + " is a software renderer");
        if (software_only && !caps.software) throw std::runtime_error(caps.name + " is a hardware renderer");
        const auto result = rhi::Resolve(caps, settings, requirements);
        if (!result.accepted) throw std::runtime_error(caps.name + ": " + result.error);
    };
    state_->window = GlfwState::Handle(window);
    if (state_->window)
    {
        glfwMakeContextCurrent(state_->window);
        if (glfwGetCurrentContext() != state_->window) throw std::runtime_error("OpenGL context activation failed");
        glfwSwapInterval(1);
        LoadFunctions(glfwGetProcAddress);
        validate();
    }
    else
    {
        state_->egl = std::make_unique<Egl>();
        state_->egl->Select(validate, hardware_only, software_only);
    }
    ClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
    Disable(GL_DITHER);
}

Context::Context(Window& secondary) : state_(std::make_unique<State>())
{
    state_->producer = glfwGetCurrentContext();
    state_->window = GlfwState::Handle(secondary);
    glfwMakeContextCurrent(state_->window);
    if (glfwGetCurrentContext() != state_->window)
    {
        glfwMakeContextCurrent(state_->producer);
        throw std::runtime_error("Cannot activate secondary OpenGL context");
    }
    glfwSwapInterval(0);
    glfwMakeContextCurrent(state_->producer);
    // Validate the initial target while the caller can still abandon the new window.
    const auto size = secondary.GetFramebufferSize();
    if (!size.Min()) throw std::runtime_error("Secondary OpenGL window has no framebuffer");
    state_->Resize(size);
}

Context::~Context() = default;

void Context::BeginFrame(Size size, edt::Vec4f clear_color)
{
    state_->Resize(size);
    BindFramebuffer(GL_FRAMEBUFFER, state_->framebuffer);
    const auto extent = size.Cast<GLsizei>();
    Viewport(0, 0, extent.x(), extent.y());
    Scissor(0, 0, extent.x(), extent.y());
    Disable(GL_SCISSOR_TEST);
    Disable(GL_FRAMEBUFFER_SRGB);
    Disable(GL_STENCIL_TEST);
    Disable(GL_CULL_FACE);
    Disable(GL_BLEND);
    Disable(GL_DEPTH_TEST);
    PolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    DepthMask(GL_TRUE);
    StencilMask(~0U);
    ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    ClearDepth(1.);
    ClearStencil(0);
    ClearColor(clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
    Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}

void Context::EndFrame()
{
    if (!state_->window)
    {
        Flush();
        return;
    }
    // All draws use the producer's VAOs and framebuffers. Only the colour
    // texture crosses contexts, with a GPU wait in each direction.
    auto source = state_->framebuffer;
    if (state_->producer)
    {
        auto ready = FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        Flush();
        glfwMakeContextCurrent(state_->window);
        if (glfwGetCurrentContext() != state_->window)
        {
            glfwMakeContextCurrent(state_->producer);
            DeleteSync(ready);
            throw std::runtime_error("Lost secondary OpenGL context");
        }
        WaitSync(ready, 0, GL_TIMEOUT_IGNORED);
        DeleteSync(ready);
        CreateFramebuffers(1, &source);
        NamedFramebufferTexture(source, GL_COLOR_ATTACHMENT0, state_->color, 0);
    }
    Disable(GL_SCISSOR_TEST);
    const auto size = state_->size.Cast<GLint>();
    BlitNamedFramebuffer(
        source,
        0,
        0,
        0,
        size.x(),
        size.y(),
        0,
        0,
        size.x(),
        size.y(),
        GL_COLOR_BUFFER_BIT,
        GL_NEAREST);
    if (state_->producer)
    {
        DeleteFramebuffers(1, &source);
        auto read = FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        Flush();
        glfwSwapBuffers(state_->window);
        glfwMakeContextCurrent(state_->producer);
        WaitSync(read, 0, GL_TIMEOUT_IGNORED);
        DeleteSync(read);
    }
    else
    {
        glfwSwapBuffers(state_->window);
    }
}

void ReadRgba(u32 framebuffer, edt::Vec2<u32> size, std::span<std::byte> result)
{
    if (result.size() != sizeof(u32) * size.x() * size.y()) throw std::invalid_argument("Invalid RGBA readback size");
    const auto old = Limit(GL_READ_FRAMEBUFFER_BINDING);
    const auto pack = Limit(GL_PIXEL_PACK_BUFFER_BINDING);
    BindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    constexpr std::array<GLenum, 4> keys{GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_PIXELS, GL_PACK_SKIP_ROWS};
    std::array<GLint, keys.size()> previous{};
    for (size_t i = 0; i < keys.size(); ++i)
    {
        GetIntegerv(keys[i], &previous[i]);
        PixelStorei(keys[i], i == 0 ? 1 : 0);
    }
    ReadPixels(
        0,
        0,
        static_cast<GLsizei>(size.x()),
        static_cast<GLsizei>(size.y()),
        GL_RGBA,
        GL_UNSIGNED_BYTE,
        result.data());
    for (size_t i = 0; i < keys.size(); ++i) PixelStorei(keys[i], previous[i]);
    BindBuffer(GL_PIXEL_PACK_BUFFER, pack);
    BindFramebuffer(GL_READ_FRAMEBUFFER, old);
}

std::vector<std::byte> Context::Readback()
{
    const auto size = state_->size;
    const size_t stride = size.x() * sizeof(u32);
    std::vector<std::byte> result(stride * size.y());
    ReadRgba(state_->framebuffer, size, result);
    for (size_t i = 0; i < size.y() / 2; ++i)
    {
        std::swap_ranges(
            result.data() + stride * i,
            result.data() + stride * (i + 1),
            result.data() + stride * (size.y() - 1 - i));
    }
    return result;
}

std::string Context::Renderer() const
{
    return reinterpret_cast<const char*>(GetString(GL_RENDERER));
}

bool Context::Software() const
{
    const auto name = Renderer();
    return name.contains("llvmpipe") || name.contains("softpipe") || name.contains("Software Rasterizer") ||
           name.contains("SwiftShader");
}

rhi::DeviceCapabilities Context::Capabilities() const
{
    using rhi::Backend;
    using rhi::DeviceCapabilities;
    using rhi::Feature;
    using rhi::Format;
    DeviceCapabilities caps;
    caps.backend = Backend::OpenGL;
    caps.software = Software();
    caps.name = Renderer();
    caps.driver = reinterpret_cast<const char*>(GetString(GL_VENDOR));
    caps.version = reinterpret_cast<const char*>(GetString(GL_VERSION));
    auto& limits = caps.limits;
    limits.max_texture_size = Limit(GL_MAX_TEXTURE_SIZE);
    limits.max_sampled_textures = Limit(GL_MAX_TEXTURE_IMAGE_UNITS);
    limits.max_vertex_attributes = Limit(GL_MAX_VERTEX_ATTRIBS);
    limits.uniform_alignment = Limit(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT);
    limits.storage_alignment = Limit(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT);
    limits.max_uniform_range = Limit(GL_MAX_UNIFORM_BLOCK_SIZE);
    GLint64 max_storage{};
    GetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &max_storage);
    limits.max_storage_range = static_cast<u64>(max_storage);
    for (GLuint axis = 0; axis < 3; ++axis)
    {
        GLint count{};
        GetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT, axis, &count);
        limits.max_dispatch[axis] = static_cast<u32>(count);
    }
    caps[Format::R8Unorm] = FormatProperties(GL_R8);
    caps[Format::RGBA8Unorm] = FormatProperties(GL_RGBA8);
    caps[Format::RGBA32Float] = FormatProperties(GL_RGBA32F);
    caps[Format::Depth] = FormatProperties(GL_DEPTH_COMPONENT32F);
    caps[Format::DepthStencil] = FormatProperties(GL_DEPTH24_STENCIL8);
    caps[Feature::Depth] = caps[Format::DepthStencil].attachment;
    caps[Feature::Stencil] = caps[Format::DepthStencil].attachment;
    caps[Feature::Wireframe] = true;
    std::array<GLfloat, 2> point_sizes{};
    GetFloatv(GL_POINT_SIZE_RANGE, point_sizes.data());
    caps[Feature::LargePoints] = point_sizes[1] >= 15.f;
    caps[Feature::Compute] = limits.max_dispatch[0] > 0;
    caps[Feature::Geometry] = Limit(GL_MAX_GEOMETRY_OUTPUT_VERTICES) > 0;
    caps[Feature::Tessellation] = Limit(GL_MAX_PATCH_VERTICES) > 0;
    caps[Feature::FloatAccumulation] = caps[Format::RGBA32Float].attachment && caps[Format::RGBA32Float].blend;
    return caps;
}
}  // namespace klvk::gl
