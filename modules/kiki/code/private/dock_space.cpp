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

void DockSpace::Register(const std::string& id, Dock home, std::string_view title)
{
    if (drawing) throw std::logic_error("Cannot register a panel during drawing");
    if (Index(home) >= docks.size()) throw std::invalid_argument("A panel needs a dock to return to");
    if (id.empty() || id.contains('#') || title.contains('#') ||
        std::ranges::find(panels, id, &Panel::name) != panels.end())
    {
        throw std::invalid_argument("Provide a unique panel ID and a title without #");
    }
    panels.push_back({.name = id, .label = {}, .window = {}, .side = home, .home = home});
    SetTitle(id, title.empty() ? id : title);
    RepairSelection();
}

size_t DockSpace::Find(std::string_view id) const
{
    const auto it = std::ranges::find(panels, id, &Panel::name);
    if (it == panels.end()) throw std::invalid_argument("Unknown dock panel");
    return static_cast<size_t>(it - panels.begin());
}

void DockSpace::SetTitle(std::string_view id, std::string_view title)
{
    if (drawing) throw std::logic_error("Cannot rename a panel during drawing");
    if (title.empty() || title.contains('#')) throw std::invalid_argument("Provide a panel title without #");
    auto& panel = panels[Find(id)];
    panel.label = std::string(title) + "###" + panel.name;
    panel.window = std::string(title) + prefix + "float/" + panel.name;
}

void DockSpace::RepairSelection()
{
    for (auto side : docks)
    {
        auto& index = selected[Index(side)];
        if (index < panels.size() && panels[index].side == side) continue;
        index = static_cast<size_t>(std::ranges::find(panels, side, &Panel::side) - panels.begin());
    }
}

Dock DockSpace::Location(std::string_view id) const
{
    return panels[Find(id)].side;
}

bool DockSpace::Visible(std::string_view id) const
{
    const auto index = Find(id);
    const auto side = panels[index].side;
    return side == Dock::Floating ? panels[index].expanded : selected[Index(side)] == index;
}

void DockSpace::Release(Context& ui, size_t index, bool hide)
{
    auto& panel = panels[index];
    // A drop or layout reset changes the destination before the next paint.
    if (const auto old = panel.drawn)
    {
        const auto slot = Index(*old);
        const bool floating = *old == Dock::Floating;
        if (!hide) panel.drawn.reset();
        const bool retire =
            floating || std::ranges::none_of(panels, [&](const Panel& other) { return other.drawn == old; });
        std::vector<Rect> keep;
        if (!retire)
        {
            for (size_t i = 0; i < panels.size(); ++i)
            {
                const auto& other = panels[i];
                if (other.drawn != old) continue;
                if (i != index && other.content.size.Min() > 0) keep.push_back(other.content);
                if (hide || i < index) keep.push_back(other.tab);
            }
        }
        ui.ForgetDockPanel(floating ? panel.window : panes[slot], panel.label, panel.name, retire, keep, hide);
        if (retire && slot < dividers.size()) ui.ForgetDockPanel(dividers[slot], {}, {}, true);
        panel.content = {};
        if (!hide) panel.tab = {};
    }
    if (drag && drag->index == index) drag.reset();
}

void DockSpace::Remove(Context& ui, std::string_view id)
{
    if (drawing) throw std::logic_error("Cannot remove a panel during drawing");
    const auto index = Find(id);
    Release(ui, index);
    panels.erase(panels.begin() + static_cast<std::ptrdiff_t>(index));
    if (drag && drag->index > index) --drag->index;
    for (auto& active : selected)
    {
        if (active == index)
        {
            active = panels.size();
        }
        else if (active > index)
        {
            --active;
        }
    }
    if (!HasCenter())
    {
        for (size_t i = 0; i < panels.size(); ++i)
        {
            if (panels[i].side != Dock::Center) continue;
            Release(ui, i);
            panels[i].side = panels[i].home;
        }
    }
    RepairSelection();
    pending = true;
}

void DockSpace::Redock(Context& ui, std::string_view id, Dock side)
{
    if (drawing) throw std::logic_error("Cannot redock a panel during drawing");
    if (Index(side) >= docks.size() || (side == Dock::Center && !HasCenter()))
    {
        throw std::invalid_argument("Invalid destination dock");
    }
    const auto index = Find(id);
    if (panels[index].side != side)
    {
        Release(ui, index);
        panels[index].side = side;
        RepairSelection();
        pending = true;
    }
    Select(ui, id);
}

void DockSpace::Select(Context& ui, std::string_view id)
{
    if (drawing) throw std::logic_error("Cannot select a panel during drawing");
    const auto index = Find(id);
    const auto side = panels[index].side;
    if (side == Dock::Floating)
    {
        panels[index].place = panels[index].expanded = true;
        return;
    }
    auto& current = selected[Index(side)];
    if (current == index) return;
    if (current < panels.size()) Release(ui, current, true);
    current = index;
    pending = true;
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
    RepairSelection();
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
        panel.place = panel.expanded = true;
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
    RepairSelection();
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
    for (size_t i = 0; i < panels.size(); ++i)
    {
        auto& panel = panels[i];
        if (panel.drawn && panel.drawn != panel.side) Release(ui, i);
    }
    for (size_t i = 0; i < panels.size(); ++i)
    {
        auto& panel = panels[i];
        panel.drawn = panel.side;
        if (panel.side != Dock::Floating && selected[Index(panel.side)] != i) panel.content = {};
    }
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
    auto contents = [&](Panel& panel)
    {
        auto& name = panel.name;
        ui.Separator();
        ui.BeginChild(name, ui.Available());
        if (!panel.content.Contains(ui.MousePressPosition(ButtonId::Left))) ui.DiscardPanelPress();
        panel.content = ui.ContentClip();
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
        auto& name = panels[i].label;
        auto id = ui.Id(name);
        Style theme;
        if (active) theme.Set(style::Field, ui.Get(style::Accent));
        auto local = ui.WithStyle(theme);
        bool click = ui.DockTab(name, panels[i].tab);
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
        if (selected[slot] != previous) panels[previous].content = {};
        contents(panels[selected[slot]]);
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
        p.expanded = expanded;
        if (!expanded) p.tab = p.content = {};
        if (p.floating.position != ui.WindowPosition() || p.floating.size != ui.WindowSize())
        {
            changed = true;
            p.floating = {.position = ui.WindowPosition(), .size = ui.WindowSize()};
        }
        if (expanded)
        {
            tab(i, true);
            contents(p);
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
                    panel.place = panel.expanded = true;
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
    RepairSelection();
    return regions[middle].size.Min() > 0 ? Rect{} : view;
}
}  // namespace kiki
