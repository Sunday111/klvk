#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <kiki/draw.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kiki
{
class Context;

enum class Dock : std::uint8_t
{
    Left,
    Right,
    Bottom,
    Center,
    Floating
};

// Use a distinct stable id for each workspace sharing a Context.
class DockSpace
{
public:
    explicit DockSpace(std::string_view id);
    void Register(const std::string& title, Dock home);
    void Reset();
    // Register all panels before loading. Unknown panels are ignored.
    [[nodiscard]] bool LoadLayout(std::string_view text);
    [[nodiscard]] std::string SaveLayout() const;
    // A completed interaction dirties the layout once, not on every drag frame.
    [[nodiscard]] bool TakeLayoutChange();
    // Calls draw for visible tabs and returns the remaining centre rectangle.
    Rect Draw(Context&, Rect area, const std::function<void(std::string_view)>& draw);

private:
    [[nodiscard]] bool HasCenter() const;
    struct Panel
    {
        std::string name, window;
        Dock side, home;
        Rect floating{.position = {40, 80}, .size = {295, 320}};
        bool place = true;
    };
    struct Drag
    {
        size_t index;
        Vec2f start;
        std::uint64_t owner;
    };
    static constexpr std::array<float, 3> defaults{.2f, .24f, .24f};
    std::array<float, 3> fractions = defaults;
    std::array<size_t, 4> selected{};
    std::optional<Drag> drag;
    std::vector<Panel> panels;
    std::string prefix;
    std::array<std::string, 3> dividers;
    std::array<std::string, 4> panes;
    bool changed = false, pending = false, drawing = false;
};
}  // namespace kiki
