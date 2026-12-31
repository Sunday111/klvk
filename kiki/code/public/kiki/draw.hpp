#pragma once
#include <edt/math/matrix.hpp>
#include <string>
#include <vector>
namespace kiki
{
using edt::Vec2f;
struct Rect
{
    Vec2f position{}, size{};
    [[nodiscard]] bool Contains(Vec2f point) const
    {
        auto offset = point - position;
        return offset.x() >= 0 && offset.y() >= 0 && offset.x() < size.x() && offset.y() < size.y();
    }
};
struct Color
{
    uint8_t r{}, g{}, b{}, a = 255;
    bool operator==(const Color&) const = default;
};
struct TextureId
{
    uint64_t value{};
    bool operator==(const TextureId&) const = default;
};
struct Draw
{
    Rect bounds{}, clip{};
    Color color{};
    TextureId texture{};
    Vec2f uv0{}, uv1{1, 1};
    std::string text{};
    float pixel_size = 16, line_width = 0;
};
using DrawList = std::vector<Draw>;
struct Font
{
    virtual ~Font() = default;
    virtual Vec2f Measure(std::string_view text, float pixelSize) = 0;
};
}  // namespace kiki
