#pragma once

#include "klvk/camera/camera_2d.hpp"
#include "klvk/rhi/graphics.hpp"

class FractalSettings;

struct FractalPalette
{
    explicit FractalPalette(size_t iterations) : colors(iterations + 1) {}
    void Update(klvk::rhi::Graphics& graphics, const FractalSettings& settings);

    std::vector<edt::Vec4u8> colors;
    klvk::rhi::Texture texture;
};

[[nodiscard]] edt::Mat3f FractalScreenToWorld(const FractalSettings& settings);

[[nodiscard]] klvk::rhi::Pipeline CreateFullscreenPipeline(
    klvk::rhi::Graphics& graphics,
    const std::filesystem::path& shaders,
    const std::filesystem::path& fragment,
    uint32_t constant_bytes = 0);

[[nodiscard]] klvk::rhi::Texture
UploadPixels(klvk::rhi::Graphics& graphics, edt::Vec2u32 size, std::span<const edt::Vec4u8> pixels);
