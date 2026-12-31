#include "kiki/tree.hpp"

#include <atomic>
#include <numeric>

#include "kiki/ui.hpp"

namespace kiki
{
Tree::Tree()
{
    static std::atomic<uint64_t> next{1};
    identity_ = next.fetch_add(1, std::memory_order_relaxed);
}

void Widget::InvalidateLayout()
{
    for (auto* node = this; node && !node->dirty_; node = node->parent_) node->dirty_ = true;
}

void Widget::SetVisible(bool visible)
{
    if (visible_ == visible) return;
    visible_ = visible;
    // A hidden child may still be dirty from a previous layout.
    dirty_ = false;
    InvalidateLayout();
}

void Widget::SetWidth(float pixels)
{
    if (!(pixels >= 0.f) || !std::isfinite(pixels)) throw std::invalid_argument("Invalid widget width");
    if (std::equal_to<float>{}(width_, pixels)) return;
    width_ = pixels;
    InvalidateLayout();
}
void Widget::SetLabel(std::string_view text)
{
    if (label_ == text) return;
    label_ = text;
    InvalidateLayout();
}
Vec2f Widget::Measure(Context& ui)
{
    return {ui.Measure(kiki::Visible(label_)).x(), ui.LineHeight()};
}

void Container::Paint(Context& ui)
{
    DrawChildren(ui);
}
void Container::DrawChildren(Context& ui, bool horizontal)
{
    tree_->Draw(ui, *this, horizontal);
}
Vec2f Container::Measure(Context&)
{
    return MeasureChildren();
}
Vec2f Container::MeasureChildren(bool horizontal)
{
    return tree_->MeasureChildren(*this, horizontal);
}

Window::Window(std::string_view label) : Window(label, WindowOptions{}) {}
Window::Window(std::string_view label, const WindowOptions& options)
    : Container(label),
      options_(std::make_unique<WindowOptions>(options))
{
}
Window::~Window() = default;
WindowOptions& Window::Options() noexcept
{
    return *options_;
}
void Window::Paint(Context& ui)
{
    if (ui.BeginWindow(GetLabel(), *options_)) DrawChildren(ui);
    ui.EndWindow();
}
Grid::Grid(std::vector<float> column_weights) : weights_(std::move(column_weights))
{
    if (weights_.empty() || std::ranges::any_of(weights_, [](float w) { return !(w > 0.f) || !std::isfinite(w); }))
        throw std::invalid_argument("Grid columns require positive finite weights");
}
Vec2f Grid::Measure(Context&)
{
    return tree_->MeasureChildren(*this, false, weights_);
}
void Grid::Paint(Context& ui)
{
    ui.BeginTable(weights_);
    tree_->Draw(ui, *this, false, true);
    ui.EndTable();
}
void Label::Paint(Context& ui)
{
    ui.Text(GetLabel());
}
void Button::Paint(Context& ui)
{
    if (ui.Button(GetLabel()) && click_) click_();
}
void Checkbox::Paint(Context& ui)
{
    Apply(ui.Checkbox(GetLabel(), Value()));
}
void TextInput::Paint(Context& ui)
{
    Apply(ui.InputText(GetLabel(), Value()));
}

template <SliderValue T>
void Slider<T>::Paint(Context& ui)
{
    this->Apply(ui.Slider(this->GetLabel(), this->Value(), range_.min, range_.max));
}

template class Slider<float>;
template class Slider<double>;
template class Slider<signed char>;
template class Slider<unsigned char>;
template class Slider<short>;
template class Slider<unsigned short>;
template class Slider<int>;
template class Slider<unsigned int>;
template class Slider<long>;
template class Slider<unsigned long>;
template class Slider<long long>;
template class Slider<unsigned long long>;

VirtualList::VirtualList(std::string_view label, size_t count, Vec2f size, float row_height, RowPainter paint)
    : Widget(label),
      count_(count),
      size_(size),
      height_(row_height),
      paint_(std::move(paint))
{
    if (!(height_ > 0.f) || !std::isfinite(height_) || !(size_.y() > 0.f) || !std::isfinite(size_.y()) || !paint_)
        throw std::invalid_argument("Invalid virtual list geometry or row painter");
}

void VirtualList::Paint(Context& ui)
{
    ui.BeginChild(GetLabel(), size_);
    const auto row = [this](float offset)
    {
        const double index = std::floor(static_cast<double>(std::max(0.f, offset)) / static_cast<double>(height_));
        return index >= static_cast<double>(count_) ? count_ : static_cast<size_t>(index);
    };
    const float y = ui.ScrollPosition().y();
    const size_t first = row(y);
    const size_t last = row(y + size_.y());
    const size_t end = last == count_ ? last : last + 1;
    ui.Space(static_cast<float>(first) * height_);
    for (size_t i = first; i < end; ++i)
    {
        const float top = ui.Cursor().y();
        ui.PushId(i);
        paint_(ui, i);
        ui.PopId();
        ui.Space(std::max(0.f, top + height_ - ui.Cursor().y()));
    }
    if (end < count_) ui.Space(static_cast<float>(count_ - end) * height_);
    ui.EndChild();
}

size_t Tree::Insert(Widget* parent, std::unique_ptr<Widget> value)
{
    if (parent && slots_[parent->slot_].retired) throw std::logic_error("Adding to a destroyed container");
    if (free_.empty())
    {
        free_.push_back(slots_.size());
        try
        {
            slots_.emplace_back();
        }
        catch (...)
        {
            free_.pop_back();
            throw;
        }
    }
    const size_t index = free_.back();
    (parent ? parent->children_ : roots_).push_back(index);
    free_.pop_back();
    value->parent_ = parent;
    value->tree_ = this;
    value->slot_ = index;
    slots_[index].value = std::move(value);
    if (parent) parent->InvalidateLayout();
    return index;
}

void Tree::Retire(Widget& widget)
{
    auto& slot = slots_[widget.slot_];
    if (slot.retired) return;
    retired_.push_back(widget.slot_);
    slot.retired = true;
    ++slot.generation;
    for (size_t child : widget.children_) Retire(*slots_[child].value);
}

void Tree::Collect()
{
    for (size_t index : retired_)
    {
        auto* parent = slots_[index].value->parent_;
        if (!parent)
            std::erase(roots_, index);
        else if (!slots_[parent->slot_].retired)
        {
            std::erase(parent->children_, index);
            parent->InvalidateLayout();
        }
    }
    for (size_t index : retired_)
    {
        auto& slot = slots_[index];
        slot.value.reset();
        slot.retired = false;
        free_.push_back(index);
    }
    retired_.clear();
}

void Tree::InvalidateLayout()
{
    for (auto& slot : slots_)
        if (slot.value) slot.value->dirty_ = true;
}

void Tree::Measure(Context& ui, Widget& widget)
{
    if (!widget.dirty_ || !widget.visible_ || slots_[widget.slot_].retired) return;
    // Measure callbacks may append children. Defer those children and preserve the resulting invalidation.
    widget.dirty_ = false;
    const size_t count = widget.children_.size();
    for (size_t i = 0; i < count; ++i) Measure(ui, *slots_[widget.children_[i]].value);
    if (slots_[widget.slot_].retired || !widget.visible_) return;
    widget.measured_ = widget.Measure(ui);
    if (widget.width_ > 0.f) widget.measured_.x() = widget.width_;
    ++stats_.measured;
}

Vec2f Tree::MeasureChildren(Widget& parent, bool horizontal, std::span<const float> weights)
{
    Vec2f result{};
    float row_height = 0;
    size_t column = 0;
    for (auto index : parent.children_)
    {
        const auto& child = *slots_[index].value;
        if (!child.visible_ || slots_[index].retired) continue;
        const Vec2f size = child.PreferredSize();
        if (!weights.empty())
        {
            result.x() = std::max(result.x(), size.x() / weights[column]);
            row_height = std::max(row_height, size.y());
            if (++column == weights.size())
            {
                result.y() += row_height;
                row_height = 0;
                column = 0;
            }
            continue;
        }
        result.x() = horizontal ? result.x() + size.x() : std::max(result.x(), size.x());
        result.y() = horizontal ? std::max(result.y(), size.y()) : result.y() + size.y();
    }
    if (!weights.empty())
    {
        result.x() *= std::accumulate(weights.begin(), weights.end(), 0.f);
        result.y() += row_height;
    }
    return result;
}
void Tree::Draw(Context& ui, Widget& parent, bool horizontal, bool table)
{
    const size_t count = parent.children_.size();
    bool first = true;
    for (size_t i = 0; i < count; ++i)
    {
        const auto index = parent.children_[i];
        auto& slot = slots_[index];
        Widget& child = *slot.value;
        if (slot.retired || !child.visible_) continue;
        if (horizontal && !first) ui.SameLine();
        if (table && !first) ui.NextColumn();
        first = false;
        ui.PushId(index);
        ui.PushId(slot.generation);
        const bool disabled = !child.enabled_;
        if (disabled) ui.BeginDisabled();
        if (child.width_ > 0.f) ui.SetNextWidth(child.width_);
        child.Paint(ui);
        ++stats_.painted;
        if (disabled) ui.EndDisabled();
        ui.PopId();
        ui.PopId();
    }
}
void Tree::UpdateAndDraw(Context& ui)
{
    if (drawing_) throw std::logic_error("Recursive tree update");
    stats_ = {};
    if (roots_.empty()) return;
    if (extent_ != ui.Size() || !std::equal_to<float>{}(line_height_, ui.LineHeight()))
    {
        extent_ = ui.Size();
        line_height_ = ui.LineHeight();
        InvalidateLayout();
    }
    drawing_ = true;
    try
    {
        const size_t count = roots_.size();
        for (size_t i = 0; i < count; ++i)
        {
            auto& slot = slots_[roots_[i]];
            Widget& root = *slot.value;
            if (slot.retired || !root.visible_) continue;
            Measure(ui, root);
            if (slots_[root.slot_].retired || !root.visible_) continue;
            const bool disabled = !root.enabled_;
            if (disabled) ui.BeginDisabled();
            root.Paint(ui);
            if (disabled) ui.EndDisabled();
            ++stats_.painted;
        }
    }
    catch (...)
    {
        drawing_ = false;
        InvalidateLayout();
        Collect();
        throw;
    }
    drawing_ = false;
    Collect();
}
}  // namespace kiki
