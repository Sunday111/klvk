#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kiki/style.hpp"

namespace kiki
{
class Context;
class Tree;
struct WindowOptions;
template <class T>
struct EditResult;

template <class T>
class Handle
{
    friend class Tree;

public:
    Handle() = default;
    bool operator==(const Handle&) const = default;

private:
    Handle(uint64_t owner, size_t index, uint64_t generation) : owner_(owner), index_(index), generation_(generation) {}
    uint64_t owner_{};
    size_t index_{};
    uint64_t generation_{};
};

class Widget
{
    friend class Container;
    friend class Grid;
    friend class Tree;

public:
    explicit Widget(std::string_view name = {}) : label_(name) {}
    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;
    virtual ~Widget() = default;
    void SetVisible(bool visible);
    void SetEnabled(bool enabled) { enabled_ = enabled; }
    void SetLabel(std::string_view text);
    void SetWidth(float pixels);
    void SetStyleOverride(Style);
    [[nodiscard]] Style StyleOverride() const { return style_; }
    [[nodiscard]] std::string_view GetLabel() const noexcept { return label_; }
    [[nodiscard]] bool Visible() const noexcept { return visible_; }
    [[nodiscard]] bool Enabled() const noexcept { return enabled_; }
    [[nodiscard]] Vec2f PreferredSize() const noexcept { return measured_; }

protected:
    virtual Vec2f Measure(Context& ui);
    virtual void Paint(Context& ui) = 0;
    void InvalidateLayout();
    void UpdatePreferredSize(Vec2f size);

private:
    Style style_;
    Tree* tree_{};
    Widget* parent_{};
    std::vector<size_t> children_;
    size_t slot_{};
    std::string label_;
    Vec2f measured_{};
    float width_{};
    bool visible_ = true, enabled_ = true, dirty_ = true;
};

class Container : public Widget
{
public:
    using Widget::Widget;
    template <std::derived_from<Widget> T, class... Args>
    Handle<T> Add(Args&&... args);
    [[nodiscard]] Tree& GetTree();

protected:
    void Paint(Context& ui) override;
    void DrawChildren(Context& ui, bool horizontal = false, float gap = 0);
    Vec2f Measure(Context& ui) override;
    Vec2f MeasureChildren(bool horizontal = false, float gap = 0);
};
class Window final : public Container
{
public:
    explicit Window(std::string_view label);
    Window(std::string_view label, const WindowOptions& options);
    ~Window() override;
    WindowOptions& Options() noexcept;
    void ScrollToTop() noexcept { reset_scroll_ = true; }

private:
    void Paint(Context& ui) override;
    std::unique_ptr<WindowOptions> options_;
    bool reset_scroll_{};
};
class Row final : public Container
{
public:
    using Container::Container;

private:
    Vec2f Measure(Context&) override { return MeasureChildren(true); }
    void Paint(Context& ui) override { DrawChildren(ui, true); }
};
class Column final : public Container
{
public:
    using Container::Container;
    explicit Column(StyleKey<float> gap) : gap_(gap) {}

private:
    std::optional<StyleKey<float>> gap_;
    Vec2f Measure(Context& ui) override;
    void Paint(Context& ui) override;
};
class Separator final : public Widget
{
private:
    Vec2f Measure(Context& ui) override;
    void Paint(Context& ui) override;
};
class Grid final : public Container
{
public:
    explicit Grid(std::vector<float> column_weights);

private:
    Vec2f Measure(Context&) override;
    void Paint(Context& ui) override;
    std::vector<float> weights_;
};
class Button final : public Widget
{
public:
    using Widget::Widget;
    void OnClick(std::function<void()> click) { click_ = std::move(click); }

private:
    void Paint(Context& ui) override;
    std::function<void()> click_;
};
class Label final : public Widget
{
public:
    using Widget::Widget;

private:
    void Paint(Context& ui) override;
};

template <class T>
class ValueWidget : public Widget
{
public:
    using Widget::Widget;
    void SetValue(T value) { value_ = std::move(value); }
    [[nodiscard]] const T& Value() const noexcept { return value_; }
    void OnEdit(std::function<void(const EditResult<T>&)> edit) { edit_ = std::move(edit); }

protected:
    void Apply(const EditResult<T>& result)
    {
        if (result.changed) value_ = result.value;
        if (edit_ && (result.began || result.changed || result.committed || result.cancelled)) edit_(result);
    }

private:
    T value_{};
    std::function<void(const EditResult<T>&)> edit_;
};

class Checkbox final : public ValueWidget<bool>
{
public:
    using ValueWidget::ValueWidget;

private:
    void Paint(Context& ui) override;
};
class TextInput final : public ValueWidget<std::string>
{
public:
    using ValueWidget::ValueWidget;

private:
    void Paint(Context& ui) override;
};

template <class T>
concept SliderValue =
    std::same_as<T, float> || std::same_as<T, double> || std::same_as<T, signed char> ||
    std::same_as<T, unsigned char> || std::same_as<T, short> || std::same_as<T, unsigned short> ||
    std::same_as<T, int> || std::same_as<T, unsigned int> || std::same_as<T, long> || std::same_as<T, unsigned long> ||
    std::same_as<T, long long> || std::same_as<T, unsigned long long>;

template <SliderValue T>
class Slider final : public ValueWidget<T>
{
public:
    using ValueWidget<T>::ValueWidget;
    struct Range
    {
        T min, max;
    };
    void SetRange(Range range)
    {
        if (!(range.min < range.max) || !std::isfinite(range.min) || !std::isfinite(range.max))
        {
            throw std::invalid_argument("Invalid slider range");
        }
        range_ = range;
        SetValue(this->Value());
    }
    void SetValue(T value)
    {
        if (!std::isfinite(value)) throw std::invalid_argument("Non-finite slider value");
        ValueWidget<T>::SetValue(std::clamp(value, range_.min, range_.max));
    }

private:
    void Paint(Context& ui) override;
    Range range_{0, 1};
};

class VirtualList final : public Widget
{
public:
    using RowPainter = std::function<void(Context&, size_t)>;
    VirtualList(std::string_view label, size_t count, Vec2f size, float row_height, RowPainter paint);
    void SetCount(size_t count) { count_ = count; }

private:
    Vec2f Measure(Context&) override { return size_; }
    void Paint(Context& ui) override;
    size_t count_;
    Vec2f size_;
    float height_;
    RowPainter paint_;
};

struct TreeStats
{
    size_t measured{}, painted{};
};

class Tree
{
    friend class Container;
    friend class Grid;

public:
    Tree();
    Tree(const Tree&) = delete;
    Tree& operator=(const Tree&) = delete;
    template <std::derived_from<Widget> T, class... Args>
    Handle<T> Create(Args&&... args)
    {
        return Attach<T>(nullptr, std::forward<Args>(args)...);
    }
    template <class T>
    [[nodiscard]] const T* Find(Handle<T> h) const noexcept
    {
        if (h.owner_ != identity_ || h.index_ >= slots_.size()) return nullptr;
        auto& entry = slots_[h.index_];
        if (entry.generation != h.generation_) return nullptr;
        return static_cast<T*>(entry.value.get());
    }
    template <class T>
    [[nodiscard]] T* Find(Handle<T> h) noexcept
    {
        return const_cast<T*>(std::as_const(*this).Find(h));
    }
    template <class T>
    [[nodiscard]] const T& Get(Handle<T> h) const
    {
        if (auto* p = Find(h)) return *p;
        throw std::out_of_range("Stale or foreign widget handle");
    }
    template <class T>
    T& Get(Handle<T> h)
    {
        return const_cast<T&>(std::as_const(*this).Get(h));
    }
    template <class T>
    bool Destroy(Handle<T> h)
    {
        auto* p = Find(h);
        if (!p) return false;
        Retire(*p);
        if (!drawing_) Collect();
        return true;
    }
    void InvalidateLayout();
    void UpdateAndDraw(Context& ui);
    [[nodiscard]] TreeStats Stats() const noexcept { return stats_; }

private:
    struct Slot
    {
        std::unique_ptr<Widget> value;
        uint64_t generation = 1;
        bool retired = false;
    };
    template <class T, class... Args>
    Handle<T> Attach(Widget* parent, Args&&... args)
    {
        auto index = Insert(parent, std::make_unique<T>(std::forward<Args>(args)...));
        return Handle<T>(identity_, index, slots_[index].generation);
    }
    size_t Insert(Widget* parent, std::unique_ptr<Widget> value);
    void Retire(Widget& widget);
    void Collect();
    friend class Widget;
    void InvalidateSubtree(Widget& widget);
    void Measure(Context& ui, Widget& widget);
    Vec2f MeasureChildren(Widget& parent, bool horizontal, std::span<const float> weights = {}, float gap = 0);
    void Draw(Context& ui, Widget& widget, bool horizontal, bool table = false, float gap = 0);
    uint64_t identity_;
    std::vector<Slot> slots_;
    std::vector<size_t> roots_, free_, retired_;
    TreeStats stats_;
    Vec2f extent_{};
    float line_height_{}, pixel_size_{};
    std::vector<Style> outer_styles_;
    bool drawing_{};
};

template <std::derived_from<Widget> T, class... Args>
Handle<T> Container::Add(Args&&... args)
{
    return GetTree().Attach<T>(this, std::forward<Args>(args)...);
}
}  // namespace kiki
