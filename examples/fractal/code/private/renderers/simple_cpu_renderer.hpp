#pragma once

#include "../graphics_utils.hpp"

class SimpleCpuRenderer
{
public:
    SimpleCpuRenderer(klvk::rhi::Graphics& graphics, const std::filesystem::path& shaders);
    void Render(klvk::rhi::Graphics& graphics, const FractalSettings& settings, const FractalPalette& palette);

private:
    struct ImageInputs
    {
        edt::Mat3f screen_to_world{};
        edt::Vec2u32 resolution{};
        edt::Vec2f constant{};
        edt::Vec2f power{};
        uint64_t palette_id{};
        bool operator==(const ImageInputs&) const = default;
    };
    ImageInputs previous_{};
    std::vector<edt::Vec4u8> pixels_;
    klvk::rhi::Texture texture_;
    klvk::rhi::Pipeline pipeline_;
};
