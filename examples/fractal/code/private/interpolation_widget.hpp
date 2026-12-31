#pragma once

#include "graphics_utils.hpp"

class InterpolationWidget
{
public:
    InterpolationWidget(klvk::rhi::Graphics& graphics, const std::filesystem::path& shaders);
    void Render(klvk::rhi::Graphics& graphics, edt::Vec2f framebuffer, const FractalPalette& palette);

private:
    klvk::rhi::Pipeline pipeline_;
};
