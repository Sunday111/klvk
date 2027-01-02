#pragma once

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "edt/math/matrix.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk_rhi/policy.hpp"

namespace klvk
{
class Window;

namespace gl
{
void ReadRgba(u32 framebuffer, edt::Vec2<u32> size, std::span<std::byte> result);
class Context
{
public:
    Context(
        Window& window,
        const rhi::RenderingSettings& settings,
        const rhi::Requirements& requirements,
        bool hardware_only);
    explicit Context(Window& secondary);
    ~Context();
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    void BeginFrame(edt::Vec2<u32> size, edt::Vec4f clear_color);
    void EndFrame();
    [[nodiscard]] std::vector<std::byte> Readback();
    [[nodiscard]] std::string Renderer() const;
    [[nodiscard]] bool Software() const;
    [[nodiscard]] rhi::DeviceCapabilities Capabilities() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};
}  // namespace gl
}  // namespace klvk
