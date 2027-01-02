#include <algorithm>
#include <kiki/ui.hpp>
#include <numeric>
#include <sstream>
#include <unordered_map>

#include "text_edit.hpp"

namespace kiki
{
namespace
{
using View = std::string_view;
using IdType = uint64_t;
constexpr IdType seed = 14695981039346656037ULL;
IdType Hash(View label, IdType h = seed)
{
    if (auto pos = label.find("###"); pos != View::npos) label.remove_prefix(pos);
    h = (h ^ label.size()) * 1099511628211ULL;
    for (char c : label) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
    return h;
}
Rect Clip(Rect a, Rect b)
{
    Rect c;
    for (size_t i = 0; i < 2; ++i)
    {
        c.position[i] = std::max(a.position[i], b.position[i]);
        c.size[i] = std::max(0.f, std::min(a.position[i] + a.size[i], b.position[i] + b.size[i]) - c.position[i]);
    }
    return c;
}
enum class Layer : std::uint8_t
{
    Fixed,
    Floating,
    Modal
};
struct Panel
{
    Layer layer = Layer::Floating;
    Rect area{}, resize_grip{};
    Rect painted{};
    Vec2f scroll{}, overflow{};
    bool collapsed = false, save = true, visible = false;
    size_t begin{}, end{};
    bool autosize{};
    [[nodiscard]] bool Hit(Vec2f point) const { return visible && painted.Contains(point); }
};
struct Layout
{
    Panel* panel{};
    IdType owner{};
    Rect clip{}, last{};
    Vec2f cursor{}, origin{}, limit{}, bottom{};
    float occupied{};
};
struct TableState
{
    std::vector<float> widths;
    size_t col{};
    float x{}, y{}, right{}, bottom{};
};
template <class E>
struct Buttons
{
    std::array<bool, static_cast<size_t>(E::Count)> down{}, press{}, pending{}, up{}, pending_up{};
    void Set(E k, bool v)
    {
        const auto i = static_cast<size_t>(k);
        if (i >= down.size()) return;
        if (v)
        {
            pending[i] = pending[i] || !down[i];
        }
        else
        {
            pending_up[i] = true;
        }
        down[i] = v;
    }
    void Advance()
    {
        press = pending;
        up = pending_up;
        pending.fill(false);
        pending_up.fill(false);
    }
};
}  // namespace
struct Context::State
{
    Font* font{};
    Buttons<Key> keys;
    Buttons<ButtonId> mouse;
    Vec2f size{}, pos{}, previous{}, wheel{}, pending_wheel{}, offset{}, previous_offset{};
    std::array<float, 5> times{-1, -1, -1, -1, -1};
    std::array<Vec2f, 5> points{};
    std::array<bool, 5> twice{};
    float time{}, scale = 1, width{};
    std::vector<float> font_scales{1};
    std::string chars, pending_chars, clipboard;
    std::vector<KeyboardEvent> edits, pending_edits;
    uint64_t previous_focus{};
    std::function<void(View)> write;
    std::function<std::string()> read;
    std::unordered_map<IdType, Panel> panels;
    std::unordered_map<IdType, bool> expanded;
    std::vector<IdType> ids{seed}, order;
    struct Stop
    {
        IdType id, owner;
    };
    std::vector<Stop> stops, previous_stops;
    IdType active_owner{}, focus_owner{}, released_owner{};
    std::array<IdType, static_cast<size_t>(ButtonId::Count)> press_windows{};
    std::vector<Layout> stack;
    Layout layout;
    std::vector<TableState> tables;
    size_t table_depth{};
    struct WheelTarget
    {
        IdType window, child;
        Rect area;
    };
    std::vector<WheelTarget> wheel_targets;
    IdType wheel_child{};
    bool chrome{}, activation_consumed{}, over_overlay{};
    std::array<Vec2f, static_cast<size_t>(ButtonId::Count)> press_origin{}, release_position{};
    std::array<bool, static_cast<size_t>(ButtonId::Count)> overlay_drag{}, grip_press{};
    std::array<ImageRegion, static_cast<size_t>(ButtonId::Count)> pressed_image{};
    std::vector<ImageRegion> images;
    IdType modal{}, press_modal{}, current{}, top{}, release_top{}, active{}, focus{}, pressed{}, released{};
    bool hovered{}, typing{}, consumed{}, mouse_capture{}, focus_seen{}, active_seen{};
    std::vector<bool> disabled{false};
    DrawList draws, sorted;
    std::vector<IdType> owners, parents;
    size_t count{};
    std::string overlay;
    Panel& Current() { return panels.at(current); }
    bool Eligible() const { return !disabled.back() && (!modal || current == modal) && (!top || top == current); }
    void Raise(IdType id)
    {
        auto it = std::ranges::find(order, id);
        if (it != order.end()) order.erase(it);
        // Hit testing and painting both follow this back-to-front order.
        const auto layer = panels.at(id).layer;
        auto above = std::ranges::find_if(order, [&](IdType other) { return panels.at(other).layer > layer; });
        order.insert(above, id);
    }
};
Context::Context() : s(std::make_unique<State>()) {}
Context::~Context() = default;
void Context::SetFont(Font& f)
{
    s->font = &f;
    tree.InvalidateLayout();
}
void Context::SeedCursor(Vec2f p)
{
    s->pos = s->previous = p;
}
void Context::Move(Vec2f p)
{
    s->pos = p;
    s->mouse_capture = false;
    for (auto id : s->order)
    {
        if (s->panels.at(id).Hit(p)) s->mouse_capture = true;
    }
}
void Context::Mouse(ButtonId b, bool down)
{
    if (b >= ButtonId::Count || down == MouseDown(b)) return;
    if (down)
    {
        const auto index = static_cast<size_t>(b);
        s->press_origin[index] = s->pos;
        // A panel may move or be raised before the next layout.
        IdType owner = 0;
        for (auto id : s->order)
        {
            if (s->panels.at(id).Hit(s->pos)) owner = id;
        }
        s->grip_press[index] = owner && s->panels.at(owner).resize_grip.Contains(s->pos);
        if (b == ButtonId::Left) s->press_modal = s->modal;
        if (s->modal) owner = s->modal;
        s->press_windows[index] = owner;
        auto& image = s->pressed_image[index];
        image = {};
        for (const auto& region : s->images)
        {
            if (region.window == owner && region.clip.Contains(s->pos)) image = region;
        }
        s->overlay_drag[index] = s->modal || (owner && s->panels.at(owner).layer != Layer::Fixed);
    }
    else
    {
        s->overlay_drag[static_cast<size_t>(b)] = false;
        s->release_position[static_cast<size_t>(b)] = s->pos;
    }
    s->mouse.Set(b, down);
}
namespace
{
KeyboardEvent Event(const Context& ui, Key key)
{
    return {
        .key = key,
        .shift = ui.KeyDown(Key::LeftShift) || ui.KeyDown(Key::RightShift),
        .ctrl = ui.KeyDown(Key::LeftCtrl) || ui.KeyDown(Key::RightCtrl),
        .alt = ui.KeyDown(Key::LeftAlt) || ui.KeyDown(Key::RightAlt),
        .super = ui.KeyDown(Key::LeftSuper) || ui.KeyDown(Key::RightSuper)};
}
}  // namespace
void Context::Keyboard(Key k, bool down)
{
    if (k >= Key::Count) return;
    const bool pressed = down && !KeyDown(k);
    s->keys.Set(k, down);
    if (pressed) s->pending_edits.push_back(Event(*this, k));
}
void Context::Wheel(Vec2f v)
{
    s->pending_wheel += v;
}
void Context::Character(char32_t c)
{
    if (c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff) || c < 32) return;
    auto event = Event(*this, Key::Count);
    // A modifier release produces no press event but must end the preceding text range.
    if (s->pending_edits.empty() ||
        [&]
        {
            const auto& last = s->pending_edits.back();
            return last.key != Key::Count || last.ctrl != event.ctrl || last.shift != event.shift ||
                   last.alt != event.alt || last.super != event.super;
        }())
    {
        event.offset = s->pending_chars.size();
        s->pending_edits.push_back(event);
    }
    auto append = [this](unsigned n)
    {
        s->pending_chars.push_back(static_cast<char>(n));
        ++s->pending_edits.back().length;
    };
    if (c < 128)
    {
        append(c);
        return;
    }
    int n = c < 2048 ? 1 : c < 65536 ? 2 : 3;
    append((n == 1 ? 192 : n == 2 ? 224 : 240) | (c >> (6 * n)));
    while (n > 0)
    {
        --n;
        append(128 | ((c >> (6 * n)) & 63));
    }
}
void Context::LoseFocus()
{
    s->pending_edits.clear();
    s->keys = {};
    s->mouse = {};
    s->overlay_drag = {};
    s->pending_chars.clear();
    s->pending_wheel = {};
    s->focus = s->active = 0;
    s->typing = false;
    CancelEditing();
}
void Context::SetClipboardHandlers(std::function<void(View)> w, std::function<std::string()> r)
{
    s->write = std::move(w);
    s->read = std::move(r);
}
void Context::SetClipboard(View v)
{
    s->clipboard = v;
    if (s->write) s->write(v);
}
std::string Context::Clipboard()
{
    return s->read ? s->read() : s->clipboard;
}
std::span<const KeyboardEvent> Context::KeyboardEvents() const
{
    return s->edits;
}
bool Context::WasFocused(uint64_t id) const
{
    return s->previous_focus == id;
}
Vec2f Context::PressPosition() const
{
    return MousePressPosition(ButtonId::Left);
}
Vec2f Context::ReleasePosition() const
{
    return s->release_position[static_cast<size_t>(ButtonId::Left)];
}
View Context::Characters() const
{
    return s->chars;
}
bool Context::KeyDown(Key k) const
{
    return k < Key::Count && s->keys.down[static_cast<size_t>(k)];
}
bool Context::KeyPressed(Key k) const
{
    return k < Key::Count && s->keys.press[static_cast<size_t>(k)];
}
bool Context::MouseDown(ButtonId b) const
{
    return b < ButtonId::Count && s->mouse.down[static_cast<size_t>(b)];
}
bool Context::MouseClicked(ButtonId b) const
{
    return b < ButtonId::Count && s->mouse.press[static_cast<size_t>(b)];
}
bool Context::MouseDoubleClicked(ButtonId b) const
{
    return b < ButtonId::Count && s->twice[static_cast<size_t>(b)];
}
Vec2f Context::Size() const
{
    return s->size;
}
Vec2f Context::MousePosition() const
{
    return s->pos;
}
Vec2f Context::MouseDelta() const
{
    return s->pos - s->previous;
}
Vec2f Context::Scroll() const
{
    return s->wheel;
}
bool Context::WantsMouse() const
{
    return s->mouse_capture || s->modal || s->active;
}
bool Context::OverlayCapturesMouse() const
{
    return s->modal || s->over_overlay || std::ranges::any_of(s->overlay_drag, std::identity{});
}
bool Context::WantsKeyboard() const
{
    return s->modal || s->typing || s->active ||
           (s->focus &&
            (KeyPressed(Key::Space) || KeyPressed(Key::Enter) || KeyPressed(Key::Tab) || KeyDown(Key::RightArrow) ||
             KeyDown(Key::LeftArrow) || KeyPressed(Key::RightArrow) || KeyPressed(Key::LeftArrow)));
}
bool Context::WantsText() const
{
    return s->typing;
}
bool Context::IsActive() const
{
    return s->active || s->typing;
}
float Context::Scale() const
{
    return s->scale;
}
void Context::SetScale(float f)
{
    if (f > 0 && std::isfinite(f) && !std::equal_to<float>{}(f, s->scale))
    {
        s->scale = f;
        tree.InvalidateLayout();
    }
}
void Context::PushFontScale(float f)
{
    s->font_scales.push_back(s->font_scales.back() * f);
}
void Context::PopFontScale()
{
    s->font_scales.pop_back();
}
float Context::PixelSize() const
{
    return Pixels(style::FontSize) * s->font_scales.back();
}
float Context::ItemHeight() const
{
    return std::max(PixelSize(), std::ceil(PixelSize() * Get(style::LineHeight)) - Pixels(style::RowGap));
}
float Context::LineHeight() const
{
    return ItemHeight() + Pixels(style::RowGap);
}
Vec2f Context::Measure(View v) const
{
    return s->font ? s->font->Measure(v, PixelSize())
                   : Vec2f{static_cast<float>(v.size()) * PixelSize() * .6f, PixelSize()};
}
void Context::BeginFrame(Vec2f size, float dt)
{
    s->size = size;
    s->time += dt;
    s->previous_focus = s->focus;
    s->edits.swap(s->pending_edits);
    s->pending_edits.clear();
    s->keys.Advance();
    s->mouse.Advance();
    // A previous drag can end just before the next press in this frame.
    s->images.clear();
    s->previous_offset = s->offset;
    s->released_owner = s->active_owner;
    s->released = MouseClicked(ButtonId::Left) && MouseDown(ButtonId::Left) ? s->active : 0;
    if (MouseClicked(ButtonId::Left)) s->active = 0;
    s->wheel = std::exchange(s->pending_wheel, Vec2f{});
    s->chars.swap(s->pending_chars);
    s->pending_chars.clear();
    for (size_t i = 0; i < 5; ++i)
    {
        s->twice[i] = false;
        if (!s->mouse.press[i]) continue;
        auto d = s->press_origin[i] - s->points[i];
        s->twice[i] = s->time - s->times[i] < .32f && std::abs(d.x()) + std::abs(d.y()) < 6 * Scale();
        s->times[i] = s->time;
        s->points[i] = s->press_origin[i];
    }
    s->activation_consumed = false;
    s->pressed = s->release_top = s->top = 0;
    s->count = 0;
    s->active_seen = s->focus_seen = false;
    s->consumed = MouseClicked(ButtonId::Left) && s->press_modal != s->modal;
    for (auto id : s->order)
    {
        auto& p = s->panels.at(id);
        if (p.Hit(MouseClicked(ButtonId::Left) ? MousePressPosition(ButtonId::Left) : s->pos)) s->top = id;
        if (MouseDown(ButtonId::Left) && p.Hit(ReleasePosition())) s->release_top = id;
    }
    s->over_overlay = s->modal || (s->top && s->panels.at(s->top).layer != Layer::Fixed);
    if (s->modal) s->top = s->modal;
    s->wheel_child = 0;
    for (auto& target : s->wheel_targets)
    {
        if (target.window == s->top && target.area.Contains(s->pos)) s->wheel_child = target.child;
    }
    s->wheel_targets.clear();
    s->mouse_capture = s->top != 0;
    if (MouseClicked(ButtonId::Left) && !s->consumed)
    {
        if (s->top && s->panels.contains(s->top)) s->Raise(s->top);
        Focus(0);
    }
    for (auto id : s->order)
    {
        auto& panel = s->panels.at(id);
        if (!MouseDown(ButtonId::Left) && panel.Hit(ReleasePosition())) s->release_top = id;
        panel.visible = false;
    }
    if (KeyPressed(Key::Tab) && !s->stops.empty())
    {
        auto it = std::ranges::find(s->stops, s->focus, &State::Stop::id);
        auto n = s->stops.size();
        size_t i = it == s->stops.end() ? n - 1 : static_cast<size_t>(it - s->stops.begin());
        const auto stop = s->stops[(i + (KeyDown(Key::LeftShift) || KeyDown(Key::RightShift) ? n - 1 : 1)) % n];
        Focus(stop.id);
        s->focus_owner = stop.owner;
    }
    s->previous_stops.swap(s->stops);
    s->stops.clear();
}
void Context::Overlay(View text)
{
    s->overlay = text;
}
const DrawList& Context::EndFrame()
{
    tree.UpdateAndDraw(*this);
    EndEditingFrame();
    if (!s->focus_seen) Focus(0);
    if (!s->active_seen || !MouseDown(ButtonId::Left)) s->active = 0;
    s->previous = s->pos;
    s->sorted.resize(s->count);
    size_t out = 0;
    for (auto id : s->order)
    {
        auto& p = s->panels.at(id);
        if (!p.visible) p.painted = {};
        if (p.visible)
        {
            for (size_t j = p.begin; j < p.end; ++j)
            {
                if (s->owners[j] == id) std::swap(s->sorted[out++], s->draws[j]);
            }
        }
    }
    s->sorted.resize(out);
    if (!s->overlay.empty())
    {
        Vec2f wh = Measure(s->overlay) + Vec2f{16, 10};
        Rect r{.position = {s->size.x() - wh.x() - 12, 12}, .size = wh};
        s->sorted.push_back({.bounds = r, .clip = r, .color = Get(style::Panel)});
        s->sorted.push_back(
            {.bounds = r,
             .clip = r,
             .color = Get(style::Text),
             .texture = {},
             .uv0 = {},
             .uv1 = {},
             .text = s->overlay,
             .pixel_size = PixelSize()});
        s->overlay.clear();
    }
    return s->sorted;
}
uint64_t Context::Id(View label) const
{
    return Hash(label, s->ids.back());
}
void Context::PushId(View v)
{
    s->ids.push_back(Id(v));
}
void Context::PushId(uint64_t v)
{
    s->ids.push_back(((s->ids.back() ^ 0x8000000000000000ULL) * 1099511628211ULL ^ v) * 1099511628211ULL);
}
void Context::PopId()
{
    s->ids.pop_back();
}
void Context::BeginDisabled(bool b)
{
    s->disabled.push_back(b || s->disabled.back());
}
void Context::EndDisabled()
{
    s->disabled.pop_back();
}
bool Context::Hovered() const
{
    return s->hovered;
}
bool Context::Held(uint64_t id) const
{
    return s->active == id;
}
bool Context::Pressed(uint64_t id) const
{
    return s->pressed == id;
}
bool Context::Released(uint64_t id) const
{
    return s->released == id;
}
uint64_t Context::FocusedId() const
{
    return s->focus;
}
bool Context::Focused(uint64_t id) const
{
    return s->focus == id;
}
void Context::Focus(uint64_t id)
{
    if (s->focus != id) s->typing = false;
    s->focus = id;
    s->focus_owner = s->layout.owner;
    if (!id) return;
    // Programmatic focus can target a control before its panel is drawn.
    for (const auto* stops : {&s->stops, &s->previous_stops})
    {
        const auto it = std::ranges::find(*stops, id, &State::Stop::id);
        if (it == stops->end()) continue;
        s->focus_owner = it->owner;
        break;
    }
}
void Context::TextFocus(bool v)
{
    s->typing = v;
}
bool Context::Interact(uint64_t id, Rect r)
{
    return InteractRegions(id, {&r, 1});
}
bool Context::InteractRegions(uint64_t id, std::span<const Rect> regions)
{
    bool clipped = true, clicked = false, released_inside = false;
    s->hovered = false;
    const bool eligible = s->Eligible();
    for (auto r : regions)
    {
        auto area = Clip(r, s->layout.clip);
        if (area.size.x() <= 0 || area.size.y() <= 0) continue;
        clipped = false;
        s->hovered |= eligible && area.Contains(s->pos);
        released_inside |= (!s->release_top || s->release_top == s->current) && area.Contains(ReleasePosition());
        clicked |= eligible && MouseClicked(ButtonId::Left) && area.Contains(MousePressPosition(ButtonId::Left));
    }
    if (s->disabled.back() || (s->modal && s->current != s->modal) || (clipped && !Held(id)))
    {
        if (Focused(id)) Focus(0);
        if (Held(id)) s->active = 0;
        if (editor_.id == id) CancelEditing();
        return false;
    }
    if (!s->chrome && !clipped) s->stops.push_back({.id = id, .owner = s->layout.owner});
    const bool previous_release = Released(id);
    if (!s->consumed && clicked)
    {
        if (previous_release) s->released = 0;
        s->active_owner = s->layout.owner;
        s->pressed = s->active = id;
        s->consumed = true;
        Focus(id);
    }
    if (Focused(id))
    {
        s->focus_seen = true;
        s->focus_owner = s->layout.owner;
    }
    if (Held(id))
    {
        s->active_seen = true;
        if (s->mouse.up[0] && !MouseDown(ButtonId::Left))
        {
            s->released = id;
            s->released_owner = s->active_owner;
            s->active = 0;
            return released_inside;
        }
    }
    if (previous_release) return released_inside;
    if (s->activation_consumed || !Focused(id) || s->typing) return false;
    if (!KeyPressed(Key::Enter) && !KeyPressed(Key::Space)) return false;
    s->activation_consumed = true;
    return true;
}
void Context::Emit(Rect r, Color c, View text, TextureId t, Vec2f a, Vec2f b)
{
    Rect clip = Clip(r, s->layout.clip);
    if (clip.size.x() <= 0 || clip.size.y() <= 0) return;
    if (s->count == s->draws.size())
    {
        s->draws.emplace_back();
        s->owners.emplace_back();
    }
    if (s->disabled.back()) c.a = static_cast<uint8_t>(static_cast<float>(c.a) * Get(style::DisabledOpacity));
    s->owners[s->count] = s->current;
    Draw& d = s->draws[s->count++];
    d.bounds = r;
    d.color = c;
    d.clip = clip;
    d.texture = t;
    d.uv0 = a;
    d.uv1 = b;
    d.text = text;
    d.pixel_size = PixelSize();
    d.line_width = 0;
}
void Context::Fill(Rect r, Color c)
{
    Emit(r, c);
}

void Context::Line(Vec2f start, Vec2f end, Color color, float width)
{
    if (!(width > 0)) return;
    Rect bounds;
    for (size_t axis = 0; axis < 2; ++axis)
    {
        bounds.position[axis] = std::min(start[axis], end[axis]) - width;
        bounds.size[axis] = std::abs(end[axis] - start[axis]) + 2 * width;
    }
    size_t count = s->count;
    Fill(bounds, color);
    if (s->count == count) return;
    auto& cmd = s->draws[count];
    cmd.bounds = {.position = start, .size = end - start};
    cmd.line_width = width;
}
void Context::Border(Rect r, Color color, float width)
{
    auto end = r.position + r.size;
    Fill({.position = r.position, .size = {width, r.size.y()}}, color);
    Fill({.position = r.position, .size = {r.size.x(), width}}, color);
    Fill({.position = {end.x() - width, r.position.y()}, .size = {width, r.size.y()}}, color);
    Fill({.position = {r.position.x(), end.y() - width}, .size = {r.size.x(), width}}, color);
}
namespace
{
void Chevron(Context& ui, Rect box, bool open)
{
    auto center = box.position + box.size * .5f;
    auto r = ui.Scale() * 4;
    Vec2f a = open ? Vec2f{r, 0} : Vec2f{0, r};
    Vec2f b = open ? Vec2f{0, r * .5f} : Vec2f{r * .5f, 0};
    ui.Line(center - b - a, center + b, ui.Get(style::Text), 1.6f * ui.Scale());
    ui.Line(center + b, center - b + a, ui.Get(style::Text), 1.6f * ui.Scale());
}
}  // namespace
void Context::Label(Rect r, View text, Color color)
{
    if (text.empty()) return;
    auto padding = Pixels(style::LabelPadding);
    DrawText(
        {.position = {r.position.x() + padding, r.position.y()}, .size = {r.size.x() - padding, r.size.y()}},
        text,
        color);
}
void Context::DrawText(Rect r, View text, Color color)
{
    if (text.empty()) return;
    float pad = std::max(0.f, (r.size.y() - Measure(text).y()) * .5f);
    Vec2f delta{0, pad};
    Emit({.position = r.position + delta, .size = r.size - delta}, color, text);
}
bool Context::BeginWindow(View name, WindowOptions options, bool* open)
{
    s->stack.push_back(s->layout);
    s->parents.push_back(s->current);
    auto id = Hash(name);
    s->current = id;
    s->ids.push_back(id);
    auto [it, created] = s->panels.try_emplace(id);
    Panel& p = it->second;
    const auto layer = id == s->modal ? Layer::Modal : options.fixed ? Layer::Fixed : Layer::Floating;
    if (created || options.reset || p.layer != layer)
    {
        p.layer = layer;
        s->Raise(id);
    }
    const auto previous_area = p.area;
    if (created || options.reset) p.collapsed = options.collapsed;
    if (created || options.reset || options.fixed)
    {
        p.area.position = options.position;
        if (!options.autosize || created || options.reset)
        {
            p.area.size = options.size;
        }
        else
        {
            p.area.size.x() = options.size.x();
        }
    }
    auto& r = p.area;
    const float h = LineHeight(), pad = Pixels(style::WindowPadding);
    auto drag = Id("#drag"), resize = Id("#resize");
    const auto release = MouseReleasePosition(ButtonId::Left);
    const auto pointer = release.value_or(s->pos);
    if (Held(drag) || Released(drag)) r.position = pointer - s->previous_offset;
    if (Held(resize) || Released(resize)) r.size = pointer - s->previous_offset;
    auto constrain = [&]
    {
        for (size_t i = 0; i < 2; i++)
        {
            r.size[i] = std::min(s->size[i], std::max(options.minimum[i], r.size[i]));
            r.position[i] = std::clamp(r.position[i], 0.f, std::max(0.f, s->size[i] - (i == 0 ? r.size.x() : h)));
        }
    };
    constrain();
    // Do not activate a control which moved under a second press before the layout was painted.
    if ((Released(drag) || Released(resize)) && MouseClicked(ButtonId::Left) && (!s->top || s->top == id) &&
        (r.position != previous_area.position || r.size != previous_area.size))
    {
        s->consumed = true;
    }
    p.visible = true;
    p.save = options.save;
    p.autosize = options.autosize;
    p.begin = s->count;
    s->layout = {};
    auto& l = s->layout;
    l.panel = &p;
    l.owner = id;
    l.clip = {.position = {}, .size = s->size};
    s->chrome = true;
    Rect bar, close, toggle, title;
    auto layout_title = [&]
    {
        bar = {.position = r.position, .size = {r.size.x(), h}};
        close = {.position = bar.position + Vec2f{bar.size.x() - h, 0}, .size = {h, h}};
        toggle = {.position = bar.position, .size = {h, h}};
        title = bar;
        title.position.x() += h;
        title.size.x() -= open ? 2 * h : h;
    };
    layout_title();
    if (options.title)
    {
        if (open && Interact(Id("#close"), close)) *open = false;
        if (Interact(Id("#collapse"), toggle)) p.collapsed = !p.collapsed;
        if (!options.fixed)
        {
            Interact(drag, title);
            if (Pressed(drag))
            {
                s->offset = MousePressPosition(ButtonId::Left) - r.position;
                r.position = (MouseDown(ButtonId::Left) ? s->pos : pointer) - s->offset;
                constrain();
                layout_title();
                if (MouseDoubleClicked(ButtonId::Left)) p.collapsed = !p.collapsed;
            }
        }
    }
    if (layer == Layer::Modal) p.collapsed = false;
    p.resize_grip = {};
    auto ui_grip_color = Get(style::Field);
    if (!p.collapsed && !options.fixed && !options.autosize)
    {
        const float grip = Pixels(style::ResizeGrip);
        const Vec2f extent{grip, grip};
        Interact(resize, {.position = r.position + r.size - extent, .size = extent});
        if (Pressed(resize))
        {
            s->offset = MousePressPosition(ButtonId::Left) - r.size;
            r.size = (MouseDown(ButtonId::Left) ? s->pos : pointer) - s->offset;
            constrain();
            layout_title();
        }
        p.resize_grip = {.position = r.position + r.size - extent, .size = extent};
        if (Hovered()) ui_grip_color = Get(style::Accent);
    }
    Rect box = r;
    if (p.collapsed) box.size.y() = h;
    p.painted = box;
    if (box.Contains(s->pos))
    {
        s->mouse_capture = true;
        if (layer != Layer::Fixed) s->over_overlay = true;
    }
    if (layer != Layer::Fixed)
    {
        const float depth = Pixels(style::WindowShadowSize);
        if (depth > 0)
        {
            Fill({.position = box.position + Vec2f{depth * .5f, depth}, .size = box.size}, Get(style::WindowShadow));
        }
    }
    Fill(box, Get(style::Panel));
    if (options.title)
    {
        Fill(bar, Get(style::Bar));
        if (open) Label(close, "x");
        Chevron(*this, toggle, !p.collapsed);
        Label(title, Visible(name), Get(style::Text));
    }
    if (p.resize_grip.size.Min() > 0) Fill(p.resize_grip, ui_grip_color);
    if (layer != Layer::Fixed) Border(box, Get(style::WindowBorder), Pixels(style::WindowBorderWidth));
    Vec2f inset{pad, pad + (options.title ? h : 0.f)};
    l.clip = Clip(l.clip, {.position = r.position + inset, .size = r.size - inset - Vec2f{pad, pad}});
    if (!s->wheel_child && !p.collapsed && s->Eligible() && l.clip.Contains(s->pos) && !KeyDown(Key::LeftCtrl) &&
        !KeyDown(Key::RightCtrl))
    {
        p.scroll.y() = std::clamp(p.scroll.y() - s->wheel.y() * h * 3, 0.f, p.overflow.y());
    }
    if (!p.collapsed && p.overflow.y() > 0 && l.clip.size.y() > 0)
    {
        float height = l.clip.size.y();
        float length = height * height / (height + p.overflow.y());
        const float scrollbar = Pixels(style::ScrollbarWidth);
        auto scroll_id = Id("#scroll");
        Rect thumb{
            .position = l.clip.position + Vec2f{l.clip.size.x() - scrollbar, p.scroll.y() * length / height},
            .size = {scrollbar, length}};
        Interact(scroll_id, thumb);
        if (Pressed(scroll_id)) s->offset = MousePressPosition(ButtonId::Left) - thumb.position;
        if (Held(scroll_id))
        {
            p.scroll.y() =
                std::clamp((s->pos.y() - s->offset.y() - l.clip.position.y()) * height / length, 0.f, p.overflow.y());
        }
        l.clip.size.x() = std::max(0.f, l.clip.size.x() - scrollbar);
    }
    s->chrome = false;
    l.cursor = l.bottom = l.origin = l.clip.position - p.scroll;
    l.occupied = l.origin.y();
    l.limit = l.origin + l.clip.size;
    return !p.collapsed && (!open || *open);
}
void Context::EndWindow()
{
    auto& p = s->Current();
    auto& l = s->layout;
    if (!p.collapsed)
    {
        auto content = l.bottom - l.origin;
        if (p.autosize)
        {
            p.area.size.y() = std::min(
                s->size.y(),
                l.clip.position.y() - p.area.position.y() + content.y() + Pixels(style::WindowPadding));
        }
        p.overflow.y() = std::max(0.f, l.occupied - l.origin.y() - l.clip.size.y());
        p.scroll.y() = std::min(p.scroll.y(), p.overflow.y());
        if (p.overflow.y() > 0)
        {
            auto h = l.clip.size.y();
            l.clip.size.x() += Pixels(style::ScrollbarWidth);
            Fill(
                {.position = l.clip.position +
                             Vec2f{l.clip.size.x() - Pixels(style::ScrollbarWidth), p.scroll.y() * h / content.y()},
                 .size = {std::max(0.f, Pixels(style::ScrollbarWidth) - Scale()), h * h / content.y()}},
                Get(style::Hover));
        }
    }
    p.end = s->count;
    s->layout = s->stack.back();
    s->stack.pop_back();
    s->current = s->parents.back();
    s->parents.pop_back();
    PopId();
    s->width = 0;
}
Vec2f Context::WindowPosition() const
{
    return s->Current().area.position;
}
Vec2f Context::WindowSize() const
{
    return s->Current().area.size;
}
Vec2f Context::Cursor() const
{
    return s->layout.cursor;
}
Vec2f Context::Available() const
{
    auto v = s->layout.limit - Cursor();
    return {std::max(0.f, v.x()), std::max(0.f, v.y())};
}
void Context::SameLine()
{
    auto& l = s->layout;
    l.cursor = l.last.position + Vec2f{l.last.size.x() + Pixels(style::ColumnGap), 0};
}
void Context::Space(float h)
{
    auto& l = s->layout;
    l.cursor.y() += h;
    l.bottom.y() = std::max(l.bottom.y(), l.cursor.y());
    if (h > 0) l.occupied = std::max(l.occupied, l.cursor.y());
}
float Context::ConstrainWidth(float width)
{
    auto& limit = s->layout.limit.x();
    return std::exchange(limit, std::min(limit, Cursor().x() + width));
}
void Context::RestoreWidth(float limit)
{
    s->layout.limit.x() = limit;
}
void Context::SetNextWidth(float w)
{
    s->width = w;
}
Rect Context::Place(Vec2f size)
{
    auto& l = s->layout;
    if (s->width > 0) size.x() = s->width;
    if (s->width < 0) size.x() = Available().x();
    s->width = 0;
    if (size.x() > Available().x() && l.cursor.x() > l.origin.x() && s->table_depth == 0)
    {
        l.cursor = {l.origin.x(), l.bottom.y()};
    }
    size.x() = std::min(size.x(), Available().x());
    l.last = {.position = l.cursor, .size = size};
    l.occupied = std::max(l.occupied, l.cursor.y() + size.y());
    l.bottom.y() = std::max(l.bottom.y(), l.cursor.y() + size.y() + Pixels(style::RowGap));
    l.cursor = {l.origin.x(), l.bottom.y()};
    s->hovered = s->Eligible() && Clip(l.last, l.clip).Contains(s->pos);
    return l.last;
}
Rect Context::Item(View)
{
    return Reserve(ItemHeight());
}
float Context::ItemWidth() const
{
    return s->width > 0 ? std::min(s->width, Available().x()) : Available().x();
}
Rect Context::Reserve(float height)
{
    return Place({Available().x(), height});
}
void Context::Text(View text)
{
    Text(text, Get(style::Text));
}
void Context::Text(View text, Color color)
{
    do
    {
        auto pos = text.find('\n');
        auto row = text.substr(0, pos);
        Label(Place({Measure(row).x() + 2 * Pixels(style::LabelPadding), ItemHeight()}), row, color);
        if (pos == View::npos) break;
        text.remove_prefix(pos + 1);
    } while (!text.empty());
}
void Context::WrappedText(View text)
{
    const float width = ItemWidth() - 2 * Pixels(style::LabelPadding);
    while (!text.empty())
    {
        size_t end = 0, space = View::npos;
        float used = 0;
        while (end < text.size() && text[end] != '\n' && text[end] != '\r')
        {
            if (end && (text[end] == ' ' || text[end] == '\t')) space = end;
            const auto next = detail::Next(text, end);
            used += Measure(text.substr(end, next - end)).x();
            if (end && used > width)
            {
                if (space != View::npos) end = space;
                break;
            }
            end = next;
        }
        Text(text.substr(0, end));
        text.remove_prefix(end);
        while (text.starts_with(' ') || text.starts_with('\t')) text.remove_prefix(1);
        if (text.starts_with('\r')) text.remove_prefix(1);
        if (text.starts_with('\n')) text.remove_prefix(1);
    }
}
void Context::Separator()
{
    Fill(Reserve(Pixels(style::SeparatorThickness)), Get(style::Field));
}
bool Context::Button(View name)
{
    auto r = Place(
        {Measure(Visible(name)).x() + std::max(2 * Pixels(style::ButtonPadding), Pixels(style::LabelPadding)),
         ItemHeight()});
    auto id = Id(name);
    bool action = Interact(id, r);
    Fill(r, Held(id) || Focused(id) ? Get(style::Accent) : Hovered() ? Get(style::Hover) : Get(style::Field));
    Label(r, Visible(name), Get(style::Text));
    return action;
}
bool Context::Selectable(View name, bool selected)
{
    auto r = Item(name);
    auto id = Id(name);
    bool action = Interact(id, r);
    if (selected || Hovered() || Focused(id)) Fill(r, selected ? Get(style::Accent) : Get(style::Hover));
    Label(r, Visible(name), Get(style::Text));
    return action;
}
EditResult<bool> Context::Checkbox(View name, bool value)
{
    auto r = Place(
        {Measure(Visible(name)).x() + LineHeight() +
             std::max(Pixels(style::CheckboxPadding), Pixels(style::LabelPadding)),
         ItemHeight()});
    auto id = Id(name);
    bool clicked = Interact(id, r);
    if (clicked) value = !value;
    Rect icon{.position = r.position, .size = {r.size.y(), r.size.y()}};
    Fill(icon, value ? Get(style::Accent) : Hovered() || Focused(id) ? Get(style::Hover) : Get(style::Field));
    if (value)
    {
        auto mid = icon.position + icon.size * .5f;
        Line(mid + Vec2f{-5, 0} * Scale(), mid + Vec2f{-1, 4} * Scale(), Get(style::Text), 2 * Scale());
        Line(mid + Vec2f{-1, 4} * Scale(), mid + Vec2f{6, -5} * Scale(), Get(style::Text), 2 * Scale());
    }
    if (Focused(id)) Border(icon, Get(style::Text));
    r.position.x() += LineHeight();
    r.size.x() -= LineHeight();
    Label(r, Visible(name), Get(style::Text));
    return {.value = value, .changed = clicked, .began = clicked, .committed = clicked, .cancelled = false};
}
bool Context::Radio(View name, bool selected)
{
    return Checkbox(name, selected).changed;
}
bool Context::Header(View name, bool initial)
{
    auto id = Id(name);
    bool& expanded = s->expanded.try_emplace(id, initial).first->second;
    auto r = Item(name);
    if (Interact(id, r)) expanded = !expanded;
    Fill(r, Hovered() || Focused(id) ? Get(style::Hover) : Get(style::Bar));
    Chevron(*this, {.position = r.position, .size = {Pixels(style::HeaderIndent), r.size.y()}}, expanded);
    r.position.x() += Pixels(style::HeaderIndent);
    r.size.x() -= Pixels(style::HeaderIndent);
    Label(r, Visible(name), Get(style::Text));
    return expanded;
}
void Context::Collapse(uint64_t id)
{
    s->expanded[id] = false;
}
bool Context::TreeNode(View name)
{
    if (!Header(name)) return false;
    PushId(name);
    s->layout.origin.x() += Pixels(style::TreeIndent);
    s->layout.cursor.x() = s->layout.origin.x();
    return true;
}
void Context::TreePop()
{
    PopId();
    s->layout.origin.x() -= Pixels(style::TreeIndent);
    s->layout.cursor.x() = s->layout.origin.x();
}
void Context::Progress(float fraction, View label)
{
    auto r = Item(label);
    Fill(r, Get(style::Field));
    Rect fill = r;
    fill.size.x() *= std::clamp(fraction, 0.f, 1.f);
    Fill(fill, Get(style::Accent));
    Label(r, label);
}
void Context::OpenModal(View label)
{
    s->modal = Hash(label);
    s->active = 0;
    Focus(0);
}
bool Context::HasModal() const
{
    return s->modal != 0;
}
bool Context::BeginModal(View label)
{
    if (s->modal != Hash(label)) return false;
    if (KeyPressed(Key::Escape) && !WantsText())
    {
        CloseModal();
        return false;
    }
    s->top = s->modal;
    Vec2f extent = Vec2f{420, 130} * Scale();
    BeginWindow(
        label,
        {.position = (Size() - extent) * .5f, .size = extent, .fixed = true, .autosize = true, .save = false});
    if (!s->focus) Focus(Id("Cancel"));
    return true;
}
void Context::EndModal()
{
    EndWindow();
}
void Context::CloseModal()
{
    s->modal = 0;
    Focus(0);
}
void Context::BeginTable(std::span<const float> widths)
{
    if (s->table_depth == s->tables.size()) s->tables.emplace_back();
    auto& t = s->tables[s->table_depth++];
    auto& l = s->layout;
    t.x = Cursor().x();
    t.y = t.bottom = Cursor().y();
    t.right = l.limit.x();
    t.col = 0;
    float unit = Available().x() / std::max(.001f, std::accumulate(widths.begin(), widths.end(), 0.f));
    t.widths.clear();
    for (float weight : widths) t.widths.push_back(unit * weight);
    if (!widths.empty()) l.limit.x() = t.x + t.widths.front();
}
void Context::NextColumn()
{
    auto& t = s->tables.at(s->table_depth - 1);
    auto& l = s->layout;
    if (t.widths.empty()) return;
    t.bottom = std::max(t.bottom, l.bottom.y());
    float x = l.limit.x();
    if (++t.col == t.widths.size())
    {
        t.col = 0;
        t.y = t.bottom;
        x = t.x;
    }
    l.origin.x() = x;
    l.cursor = {x, t.y};
    l.bottom.y() = t.y;
    l.limit.x() = x + t.widths[t.col];
}
void Context::EndTable()
{
    auto& t = s->tables.at(s->table_depth - 1);
    auto& l = s->layout;
    l.origin.x() = t.x;
    l.limit.x() = t.right;
    l.bottom.y() = std::max(t.bottom, l.bottom.y());
    l.cursor = {t.x, l.bottom.y()};
    t.widths.clear();
    --s->table_depth;
}
Vec2f Context::MousePressPosition(ButtonId button) const
{
    return s->press_origin.at(static_cast<size_t>(button));
}

std::optional<Vec2f> Context::MouseReleasePosition(ButtonId button) const
{
    const auto index = static_cast<size_t>(button);
    if (button >= ButtonId::Count || !s->mouse.up[index]) return {};
    return s->release_position[index];
}

uint64_t Context::ControlOwner() const
{
    return s->layout.owner;
}

Rect Context::ContentClip() const
{
    return s->layout.clip;
}

bool Context::DockTab(View label, Rect& previous)
{
    // A rename or insertion can put a different tab under a queued press.
    const bool consumed = s->consumed;
    const bool blocked = MouseClicked(ButtonId::Left) && !previous.Contains(MousePressPosition(ButtonId::Left));
    if (blocked) s->consumed = true;
    const bool action = Button(label);
    previous = Clip(s->layout.last, s->layout.clip);
    if (blocked) s->consumed = consumed;
    return action;
}

void Context::ForgetDockPanel(View window, View label, View child, bool retire, std::span<const Rect> keep, bool hide)
{
    const auto id = Hash(window);
    const auto tab = Hash(label, id);
    const auto content = Hash(child, id);
    auto owns = [&](IdType control, IdType owner)
    {
        return control == tab || owner == content || (retire && owner == id);
    };
    if (owns(s->focus, s->focus_owner)) Focus(0);
    if (owns(editor_.id, editor_.owner)) editor_.id = 0;
    if (owns(closing_editor_.id, closing_editor_.owner)) closing_editor_.id = 0;
    std::erase_if(s->images, [&](const auto& image) { return owns(0, image.owner); });
    if (owns(s->active, s->active_owner)) s->active = 0;
    if (owns(s->pressed, s->active_owner)) s->pressed = 0;
    if (owns(s->released, s->released_owner)) s->released = 0;
    for (auto* stops : {&s->stops, &s->previous_stops})
    {
        std::erase_if(*stops, [&](auto stop) { return owns(stop.id, stop.owner); });
    }
    if (!hide) s->panels.erase(content);
    auto affected = [&](Vec2f point)
    {
        return std::ranges::none_of(keep, [&](Rect area) { return area.Contains(point); });
    };
    std::erase_if(s->wheel_targets, [&](const auto& target) { return target.child == content; });
    if (s->top == id && affected(MousePressPosition(ButtonId::Left))) s->consumed = true;
    for (size_t i = 0; i < s->press_windows.size(); ++i)
    {
        if (s->press_windows[i] != id || !affected(s->press_origin[i])) continue;
        if (s->mouse.pending[i])
        {
            s->mouse.pending[i] = false;
            s->mouse.down[i] = false;
        }
        s->pressed_image[i] = {};
        if (retire) s->overlay_drag[i] = false;
    }
    if (!retire) return;
    std::erase(s->order, id);
    s->panels.erase(id);
    if (s->top == id) s->top = 0;
    if (s->release_top == id) s->release_top = 0;
    // Between BeginFrame and Draw the remaining windows have not yet set visible.
    s->mouse_capture = false;
    s->over_overlay = s->modal != 0;
    for (auto other : s->order)
    {
        const auto& panel = s->panels.at(other);
        if (!panel.painted.Contains(s->pos)) continue;
        s->mouse_capture = true;
        if (panel.layer != Layer::Fixed) s->over_overlay = true;
    }
}

void Context::DiscardPanelPress()
{
    if (MouseClicked(ButtonId::Left) && s->Eligible() && s->layout.clip.Contains(MousePressPosition(ButtonId::Left)))
    {
        s->consumed = true;
    }
}

bool Context::ImagePressed(const ImageRegion& image, ButtonId button) const
{
    if (!MouseClicked(button) || (button == ButtonId::Left && s->consumed)) return false;
    const auto index = static_cast<size_t>(button);
    const auto& displayed = s->pressed_image[index];
    return displayed.window == image.window && displayed.scope == image.scope &&
           displayed.bounds.position == image.bounds.position && displayed.bounds.size == image.bounds.size &&
           !s->grip_press[index] && ImageContains(image, MousePressPosition(button));
}

bool Context::ImageContains(const ImageRegion& image, Vec2f point) const
{
    if (!image.window || (s->modal && s->modal != image.window) || !image.clip.Contains(point)) return false;
    for (auto it = s->order.rbegin(); it != s->order.rend(); ++it)
    {
        const auto& panel = s->panels.at(*it);
        if (panel.Hit(point)) return *it == image.window && !panel.resize_grip.Contains(point);
    }
    return false;
}
ImageRegion Context::Image(TextureId texture, Vec2f size, Vec2f a, Vec2f b)
{
    const auto bounds = Place(size);
    Emit(bounds, {.r = 255, .g = 255, .b = 255}, {}, texture, a, b);
    ImageRegion image{
        .bounds = bounds,
        .clip = Clip(bounds, s->layout.clip),
        .window = s->disabled.back() ? 0 : s->current,
        .scope = Id("##image"),
        .owner = ControlOwner()};
    s->images.push_back(image);
    return image;
}
void Context::BeginChild(View name, Vec2f size)
{
    auto r = Place(size);
    s->stack.push_back(s->layout);
    PushId(name);
    auto& p = s->panels[s->ids.back()];
    p.save = false;
    auto& l = s->layout;
    l.panel = &p;
    if (l.owner == s->current) l.owner = s->ids.back();
    l.clip = Clip(r, l.clip);
    if (p.overflow.y() > 0) s->wheel_targets.push_back({.window = s->current, .child = s->ids.back(), .area = l.clip});
    if (s->wheel_child == s->ids.back() && s->Eligible() && l.clip.Contains(s->pos))
    {
        p.scroll.y() = std::clamp(p.scroll.y() - s->wheel.y() * LineHeight() * 3, 0.f, p.overflow.y());
    }
    l.origin = l.bottom = l.cursor = r.position - p.scroll;
    l.occupied = l.origin.y();
    l.limit = l.origin + size;
}
void Context::EndChild()
{
    auto& l = s->layout;
    l.panel->overflow.y() = std::max(0.f, l.occupied - l.limit.y());
    l.panel->scroll.y() = std::min(l.panel->overflow.y(), l.panel->scroll.y());
    s->layout = s->stack.back();
    s->stack.pop_back();
    PopId();
}
Vec2f Context::ScrollPosition() const
{
    return s->layout.panel->scroll;
}
void Context::SetScrollPosition(Vec2f pos)
{
    auto& l = s->layout;
    l.cursor += l.panel->scroll - pos;
    l.bottom += l.panel->scroll - pos;
    l.limit += l.panel->scroll - pos;
    l.occupied += l.panel->scroll.y() - pos.y();
    l.origin += l.panel->scroll - pos;
    l.panel->scroll = pos;
}
std::string Context::SaveSettings() const
{
    std::ostringstream out;
    out.precision(std::numeric_limits<float>::max_digits10);
    out << "kiki1 " << Scale() << '\n';
    for (auto id : s->order)
    {
        auto& p = s->panels.at(id);
        if (!p.save) continue;
        auto r = p.area;
        out << "w " << id << ' ' << r.position.x() << ' ' << r.position.y() << ' ' << r.size.x() << ' ' << r.size.y()
            << ' ' << p.collapsed << ' ' << p.scroll.y() << '\n';
    }
    for (auto [id, open] : s->expanded) out << "h " << id << ' ' << open << '\n';
    return out.str();
}
void Context::LoadSettings(View text)
{
    std::istringstream in{std::string(text)};
    std::string version;
    float scale{};
    if (!(in >> version >> scale) || version != "kiki1") return;
    SetScale(scale);
    char tag{};
    IdType id{};
    while (in >> tag >> id)
    {
        if (tag == 'h')
        {
            bool open{};
            if (!(in >> open)) return;
            s->expanded[id] = open;
        }
        else if (tag == 'w')
        {
            Panel p;
            Rect& r = p.area;
            if (!(in >> r.position.x() >> r.position.y() >> r.size.x() >> r.size.y() >> p.collapsed >> p.scroll.y()))
            {
                return;
            }
            p.overflow.y() = std::max(0.f, p.scroll.y());
            s->panels[id] = p;
            s->Raise(id);
        }
        else
        {
            return;
        }
    }
}
}  // namespace kiki
