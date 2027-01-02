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
    // The ID is used for layout persistence and passed to the drawing callback.
    void Register(const std::string& id, Dock home, std::string_view title = {});
    void SetTitle(std::string_view id, std::string_view title);
    void Remove(Context&, std::string_view id);
    void Redock(Context&, std::string_view id, Dock side);
    void Select(Context&, std::string_view id);
    [[nodiscard]] Dock Location(std::string_view id) const;
    [[nodiscard]] bool Visible(std::string_view id) const;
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
    [[nodiscard]] size_t Find(std::string_view id) const;
    void Release(Context&, size_t index, bool hide = false);
    void RepairSelection();
    struct Panel
    {
        std::string name, label, window;
        Dock side, home;
        std::optional<Dock> drawn{};
        Rect content{}, tab{};
        Rect floating{.position = {40, 80}, .size = {295, 320}};
        bool place = true, expanded = true;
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
