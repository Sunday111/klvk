#pragma once

#include "../graphics_utils.hpp"

class SimpleGpuRenderer
{
public:
    enum class Iteration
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
