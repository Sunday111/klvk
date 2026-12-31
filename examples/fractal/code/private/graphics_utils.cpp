#include "graphics_utils.hpp"

#include "fractal_settings.hpp"

klvk::rhi::Texture UploadPixels(klvk::rhi::Graphics& graphics, edt::Vec2u32 size, std::span<const edt::Vec4u8> pixels)
{
    static_assert(sizeof(edt::Vec4u8) == 4);
    return graphics.CreateRgba8(size, {reinterpret_cast<const uint8_t*>(pixels.data()), pixels.size_bytes()});
}

void FractalPalette::Update(klvk::rhi::Graphics& graphics, const FractalSettings& settings)
{
    settings.ComputeColors(
        colors.size(),
        [&](size_t index, const edt::Vec3f& color)
        {
            const auto rgb = edt::Math::Clamp(color, 0.f, 1.f) * 255.f + .5f;
            colors[index] = edt::Vec4u8{rgb.Cast<uint8_t>(), 255};
        });
    texture = UploadPixels(graphics, {static_cast<uint32_t>(colors.size()), 1}, colors);
}

edt::Mat3f FractalScreenToWorld(const FractalSettings& settings)
{
    klvk::RenderTransforms2d render_transforms;
    render_transforms.Update(settings.camera, settings.viewport);
    if (settings.view_rotation_radians == 0.f) return render_transforms.screen_to_world;

    const auto rotation = edt::Math::MatMul(
        edt::Math::TranslationMatrix(settings.camera.eye),
        edt::Math::RotationMatrix2d(-settings.view_rotation_radians),
        edt::Math::TranslationMatrix(-settings.camera.eye));
    return edt::Math::MatMul(rotation, render_transforms.screen_to_world);
}

klvk::rhi::Pipeline CreateFullscreenPipeline(
    klvk::rhi::Graphics& graphics,
    const std::filesystem::path& shaders,
    const std::filesystem::path& fragment,
    uint32_t constant_bytes)
{
    return graphics.CreatePipeline({
        .vertex = shaders / "fullscreen.vert.slang",
        .fragment = shaders / fragment,
        .textures = 1,
        .constant_bytes = constant_bytes,
        .constant_stage = klvk::rhi::Stage::Fragment,
    });
}
