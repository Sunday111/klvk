#include "interpolation_widget.hpp"

InterpolationWidget::InterpolationWidget(klvk::rhi::Graphics& graphics, const std::filesystem::path& shaders)
    : pipeline_(CreateFullscreenPipeline(graphics, shaders, "interpolation_widget.frag.slang"))
{
}

void InterpolationWidget::Render(klvk::rhi::Graphics& graphics, edt::Vec2f framebuffer, const FractalPalette& palette)
{
    const float height = std::min(50.f, framebuffer.y());
    graphics.SetViewport({0, framebuffer.y() - height}, {framebuffer.x(), height});
    graphics.SetPipeline(pipeline_);
    graphics.SetTexture(0, palette.texture);
    graphics.Draw(6);
    graphics.SetViewport({}, framebuffer);
}
