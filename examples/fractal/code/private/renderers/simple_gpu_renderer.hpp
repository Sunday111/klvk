#pragma once

#include <cstdint>

#include "../graphics_utils.hpp"

class SimpleGpuRenderer
{
public:
    enum class Iteration : std::uint8_t
    {
        ComplexPower,
        Quadratic
    };

    SimpleGpuRenderer(klvk::rhi::Graphics& graphics, const std::filesystem::path& shaders);
    void Render(
        klvk::rhi::Graphics& graphics,
        const FractalSettings& settings,
        const FractalPalette& palette,
        Iteration iteration);

private:
    klvk::rhi::Pipeline pipeline_;
};
