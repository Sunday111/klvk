#include <iomanip>
#include <kiki/dock_space.hpp>
#include <kiki/ui.hpp>
#include <ranges>
#include <sstream>
#include <utility>

namespace kiki
{
namespace
{
constexpr std::array docks{Dock::Left, Dock::Right, Dock::Bottom, Dock::Center};
constexpr std::array names{"Left", "Right", "Bottom", "Center", "Float"};

size_t Index(Dock side)
{
    return static_cast<size_t>(side);
}

void Divider(Context& ui, std::string_view name, Dock side, Rect bar, float& ratio, Rect area, bool& changed)
{
    Style theme;
    theme.Set(style::WindowPadding, 0.f);
    auto local = ui.WithStyle(theme);
    ui.BeginWindow(
        name,
        {.position = bar.position, .size = bar.size, .minimum = {}, .fixed = true, .title = false, .save = false});
    auto id = ui.Id("divider");
    ui.Interact(id, bar);
    if (ui.Held(id) || ui.Hovered()) ui.Fill(bar, ui.Get(style::Accent));
    if (ui.Held(id) || ui.Released(id))
    {
        auto axis = side == Dock::Bottom ? 1u : 0u;
        const auto pointer = ui.Released(id) ? ui.MouseReleasePosition(ButtonId::Left).value() : ui.MousePosition();
        float fraction = (pointer[axis] - area.position[axis]) / std::max(area.size[axis], 1.f);
        ratio = std::clamp(side == Dock::Left ? fraction : 1 - fraction, .13f, .39f);
        changed = true;
    }
    ui.EndWindow();
}
}  // namespace

DockSpace::DockSpace(std::string_view id)
{
    if (id.empty() || id.contains('#')) throw std::invalid_argument("Provide a workspace id without #");
    prefix = "###dock/" + std::to_string(id.size()) + "/" + std::string(id) + "/";
    for (auto side : docks)
    {
        auto i = Index(side);
        if (side != Dock::Center) dividers[i] = prefix + "split/" + names[i];
        panes[i] = prefix + "pane/" + names[i];
    }
}

void DockSpace::Register(const std::string& title, Dock home)
{
    if (drawing) throw std::logic_error("Cannot register a panel during drawing");
    if (Index(home) >= docks.size()) throw std::invalid_argument("A panel needs a dock to return to");
    if (title.empty() || title.contains('#') || std::ranges::find(panels, title, &Panel::name) != panels.end())
    {
        throw std::invalid_argument("Provide a unique panel title without #");
    }
    panels.push_back({.name = title, .window = title + prefix + "float/" + title, .side = home, .home = home});
}

bool DockSpace::HasCenter() const
{
    return std::ranges::any_of(panels, [](const Panel& p) { return p.home == Dock::Center; });
}

void DockSpace::Reset()
{
    if (drawing) throw std::logic_error("Cannot reset a workspace during drawing");
    for (auto& p : panels)
    {
        p.side = p.home;
        p.place = true;
        p.floating = {.position = {40, 80}, .size = {295, 320}};
    }
    fractions = defaults;
    selected = {};
    drag.reset();
    changed = true;
}

bool DockSpace::LoadLayout(std::string_view text)
{
    if (drawing) throw std::logic_error("Cannot replace a workspace during drawing");
    std::istringstream in{std::string(text)};
    in.imbue(std::locale::classic());
    std::string version;
    if (!(in >> version) || version != "layout1") return false;
    auto ratios = defaults;
    for (auto& value : ratios)
    {
        if (!(in >> value) || !std::isfinite(value) || value < .13f || value > .39f) return false;
    }
    auto saved = panels;
    for (auto& panel : saved)
    {
        panel.side = panel.home;
        panel.place = true;
    }
    std::vector<bool> seen(saved.size());
    decltype(selected) active{};
    std::string name, slot;
    bool current = false;
    Rect frame;
    while (!(in >> std::ws).eof())
    {
        if (!(in >> std::quoted(name) >> slot >> current >> frame.position.x() >> frame.position.y() >>
              frame.size.x() >> frame.size.y()))
        {
            return false;
        }
        auto side = std::ranges::find(names, slot);
        if (side == names.end()) return false;
        for (size_t i = 0; i < 2; ++i)
        {
            if (!std::isfinite(frame.position[i]) || !std::isfinite(frame.size[i]) || frame.size[i] <= 0) return false;
        }
        auto it = std::ranges::find(saved, name, &Panel::name);
        if (it == saved.end()) continue;
        if (side == names.begin() + Index(Dock::Center) && !HasCenter()) continue;
        const auto index = static_cast<size_t>(it - saved.begin());
        if (seen[index]) return false;
        seen[index] = true;
        it->floating = frame;
        auto id = static_cast<size_t>(side - names.begin());
        it->side = id == docks.size() ? Dock::Floating : docks[id];
        if (current && id < docks.size()) active[id] = index;
    }
    panels = std::move(saved);
    selected = active;
    fractions = ratios;
    drag.reset();
    pending = changed = false;
    return true;
}

bool DockSpace::TakeLayoutChange()
{
    return std::exchange(pending, false);
}

std::string DockSpace::SaveLayout() const
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(std::numeric_limits<float>::max_digits10);
    out << "layout1";
    for (auto ratio : fractions) out << ' ' << ratio;
    out << '\n';
    for (size_t i = 0; i < panels.size(); ++i)
    {
        auto& p = panels[i];
        auto side = Index(p.side);
        out << std::quoted(p.name) << ' ' << names[side] << ' ' << (side < selected.size() && selected[side] == i)
            << ' ' << p.floating.position.x() << ' ' << p.floating.position.y() << ' ' << p.floating.size.x() << ' '
            << p.floating.size.y() << '\n';
    }
    return out.str();
}

Rect DockSpace::Draw(Context& ui, Rect area, const std::function<void(std::string_view)>& draw)
{
    if (drawing) throw std::logic_error("Recursive workspace drawing");
    drawing = true;
    struct Guard
    {
        bool& flag;
        ~Guard() { flag = false; }
    } guard{drawing};
    const float grip = std::max(3.f, ui.Pixels(style::ColumnGap));
    std::array<Rect, docks.size()> regions{};
    auto view = area;
    for (auto side : {Dock::Bottom, Dock::Left, Dock::Right})
    {
        auto index = Index(side);
        auto first = std::ranges::find(panels, side, &Panel::side);
        if (first == panels.end()) continue;
        if (panels[selected[index]].side != side) selected[index] = static_cast<size_t>(first - panels.begin());
        auto axis = side == Dock::Bottom ? 1u : 0u;
        auto& pane = regions[index];
        pane = view;
        pane.size[axis] = std::floor(area.size[axis] * fractions[index]);
        view.size[axis] = std::max(1.f, view.size[axis] - pane.size[axis] - grip);
        Rect split = view;
        split.size[axis] = grip;
        if (side == Dock::Left)
        {
            split.position.x() += pane.size.x();
            view.position.x() += pane.size.x() + grip;
        }
        else
        {
            split.position[axis] += view.size[axis];
            pane.position[axis] += view.size[axis] + grip;
        }
        Divider(ui, dividers[index], side, split, fractions[index], area, changed);
    }
    const bool center = HasCenter();
    const auto middle = Index(Dock::Center);
    const auto occupant = std::ranges::find(panels, Dock::Center, &Panel::side);
    if (occupant != panels.end())
    {
        regions[middle] = view;
        if (panels[selected[middle]].side != Dock::Center)
        {
            selected[middle] = static_cast<size_t>(occupant - panels.begin());
        }
    }
    auto contents = [&](std::string_view name)
    {
        ui.Separator();
        ui.BeginChild(name, ui.Available());
        struct ClosePanel
        {
            Context& ui;
            ~ClosePanel()
            {
                ui.EndChild();
                ui.EndWindow();
            }
        } close{ui};
        draw(name);
    };
    // Finish the previous drag even when another press arrived before this draw.
    if (drag && !ui.Held(drag->owner) && !ui.Released(drag->owner)) drag.reset();
    std::optional<Drag> dropped;
    if (ui.MouseClicked(ButtonId::Left))
    {
        if (ui.MouseDown(ButtonId::Left) && ui.MouseReleasePosition(ButtonId::Left)) dropped = drag;
        drag.reset();
    }
    auto tab = [&](size_t i, bool active)
    {
        auto& name = panels[i].name;
        auto id = ui.Id(name);
        Style theme;
        if (active) theme.Set(style::Field, ui.Get(style::Accent));
        auto local = ui.WithStyle(theme);
        bool click = ui.Button(name);
        if (ui.Pressed(id)) drag = Drag{.index = i, .start = ui.MousePressPosition(ButtonId::Left), .owner = id};
        return click;
    };
    for (auto side : docks)
    {
        auto slot = Index(side);
        auto pane = regions[slot];
        if (pane.size.x() <= 0 || pane.size.y() <= 0) continue;
        ui.BeginWindow(
            panes[slot],
            {.position = pane.position,
             .size = pane.size,
             .minimum = {},
             .fixed = true,
             .title = false,
             .save = false});
        const auto previous = selected[slot];
        bool first = true;
        for (size_t i = 0; i < panels.size(); ++i)
        {
            if (panels[i].side != side) continue;
            if (!first) ui.SameLine();
            if (tab(i, selected[slot] == i))
            {
                selected[slot] = i;
                changed = true;
            }
            first = false;
        }
        if (selected[slot] != previous) ui.DiscardPanelPress();
        contents(panels[selected[slot]].name);
    }
    for (size_t i = 0; i < panels.size(); ++i)
    {
        auto& p = panels[i];
        if (p.side != Dock::Floating) continue;
        bool open = true;
        const bool expanded = ui.BeginWindow(
            p.window,
            {.position = p.floating.position, .size = p.floating.size, .save = false, .reset = p.place},
            &open);
        p.place = false;
        if (p.floating.position != ui.WindowPosition() || p.floating.size != ui.WindowSize())
        {
            changed = true;
            p.floating = {.position = ui.WindowPosition(), .size = ui.WindowSize()};
        }
        if (expanded)
        {
            tab(i, true);
            contents(p.name);
        }
        else
        {
            ui.EndWindow();
        }
        if (!open)
        {
            p.side = p.home;
            selected[Index(p.home)] = i;
            changed = true;
        }
    }
    if (!ui.MouseDown(ButtonId::Left) && ui.MouseReleasePosition(ButtonId::Left)) dropped = drag;
    if (ui.HasModal() || ui.KeyPressed(Key::Escape))
    {
        drag.reset();
        dropped.reset();
    }
    if (!ui.MouseDown(ButtonId::Left)) drag.reset();
    if (const auto gesture = dropped ? dropped : drag)
    {
        auto mouse = dropped ? ui.MouseReleasePosition(ButtonId::Left).value() : ui.MousePosition();
        auto delta = mouse - gesture->start;
        if (std::abs(delta.x()) + std::abs(delta.y()) > 8 * ui.Scale())
        {
            Dock target = Dock::Floating;
            for (auto side : docks)
            {
                if (side != Dock::Center && regions[Index(side)].Contains(mouse)) target = side;
            }
            if (view.Contains(mouse))
            {
                if (center && mouse.y() < view.position.y() + ui.LineHeight() + 2 * ui.Pixels(style::WindowPadding))
                {
                    target = Dock::Center;
                }
                else if (mouse.y() > view.position.y() + view.size.y() * .8f)
                {
                    target = Dock::Bottom;
                }
                else if (mouse.x() < view.position.x() + view.size.x() * .2f)
                {
                    target = Dock::Left;
                }
                else if (mouse.x() > view.position.x() + view.size.x() * .8f)
                {
                    target = Dock::Right;
                }
            }
            ui.Overlay(std::string("Dock   /   ") + names[Index(target)]);
            if (dropped)
            {
                auto& panel = panels[gesture->index];
                panel.side = target;
                if (target != Dock::Floating)
                {
                    selected[Index(target)] = gesture->index;
                }
                else
                {
                    panel.floating.position = mouse;
                    panel.place = true;
                }
                pending = true;
            }
        }
    }
    if (changed && !ui.MouseDown(ButtonId::Left))
    {
        changed = false;
        pending = true;
    }
    return regions[middle].size.Min() > 0 ? Rect{} : view;
}
}  // namespace kiki
