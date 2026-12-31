#pragma once

#include <any>
#include <cmath>
#include <concepts>
#include <functional>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include "kiki/draw.hpp"

namespace kiki
{
enum class StyleImpact
{
    Paint,
    Layout
};

namespace detail
{
size_t NextStyleId() noexcept;
}

// Declare a key once and share it across callers. Copies refer to the same property.
template <class T>
class StyleKey
{
    static_assert(std::copy_constructible<T> && std::equality_comparable<T>);
    friend class Style;
    friend class Context;

public:
    explicit StyleKey(T fallback, StyleImpact impact = StyleImpact::Layout, bool (*valid)(const T&) = nullptr)
        : fallback_(std::move(fallback)),
          impact_(impact),
          valid_(valid)
    {
        Validate(fallback_);
    }

private:
    void Validate(const T& value) const
    {
        if (valid_ && !valid_(value)) throw std::invalid_argument("Invalid style value");
    }
    size_t id_ = detail::NextStyleId();
    T fallback_;
    StyleImpact impact_;
    bool (*valid_)(const T&);
};

// Sparse, copy-on-write snapshots. Only properties set here shadow inherited values.
class Style
{
    friend class Context;
    using Equal = bool (*)(const std::any&, const std::any&);
    struct Entry
    {
        size_t id;
        std::any value;
        Equal equal_layout;
    };
    using Entries = std::vector<Entry>;
    std::shared_ptr<Entries> entries_;
    Entries& Edit();
    void Assign(Entry entry);
    void Erase(size_t id);
    const std::any* Find(size_t id) const noexcept;
    void Apply(std::vector<std::any>& values) const;

public:
    template <class T>
    Style& Set(const StyleKey<T>& key, std::type_identity_t<T> value)
    {
        key.Validate(value);
        constexpr Equal equal = [](const std::any& a, const std::any& b)
        {
            return std::equal_to<T>{}(std::any_cast<const T&>(a), std::any_cast<const T&>(b));
        };
        Assign({key.id_, std::move(value), key.impact_ == StyleImpact::Layout ? equal : nullptr});
        return *this;
    }
    template <class T>
    Style& Unset(const StyleKey<T>& key)
    {
        Erase(key.id_);
        return *this;
    }
    template <class T>
    [[nodiscard]] const T* Find(const StyleKey<T>& key) const noexcept
    {
        return std::any_cast<T>(Find(key.id_));
    }
    [[nodiscard]] bool Empty() const noexcept { return !entries_ || entries_->empty(); }
    [[nodiscard]] bool SameLayout(const Style& other) const;
};

namespace style
{
inline bool Positive(const float& value)
{
    return value > 0 && std::isfinite(value);
}
inline bool NonNegative(const float& value)
{
    return value >= 0 && std::isfinite(value);
}
inline bool Fraction(const float& value)
{
    return value >= 0 && value <= 1;
}

inline const StyleKey<Color> Panel{{32, 35, 43, 250}, StyleImpact::Paint};
inline const StyleKey<Color> WindowBorder{{117, 145, 171}, StyleImpact::Paint};
inline const StyleKey<Color> WindowShadow{{0, 0, 0, 104}, StyleImpact::Paint};
inline const StyleKey<float> WindowBorderWidth{1.f, StyleImpact::Paint, NonNegative};
inline const StyleKey<float> WindowShadowSize{6.f, StyleImpact::Paint, NonNegative};
inline const StyleKey<Color> Bar{{41, 46, 57}, StyleImpact::Paint};
inline const StyleKey<Color> Field{{49, 55, 67}, StyleImpact::Paint};
inline const StyleKey<Color> Hover{{65, 75, 91}, StyleImpact::Paint};
inline const StyleKey<Color> Accent{{37, 108, 147}, StyleImpact::Paint};
inline const StyleKey<Color> Text{{230, 233, 240}, StyleImpact::Paint};
inline const StyleKey<Color> Invalid{{255, 122, 110}, StyleImpact::Paint};

inline const StyleKey<float> FontSize{16.0f, StyleImpact::Layout, Positive};
inline const StyleKey<float> LineHeight{1.65f, StyleImpact::Layout, Positive};
inline const StyleKey<float> WindowPadding{6.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> LabelPadding{5.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> ButtonPadding{9.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> RowGap{3.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> ColumnGap{4.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> TreeIndent{14.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> ScrollbarWidth{6.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> ResizeGrip{12.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> HeaderIndent{20.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> CheckboxPadding{8.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> FieldLabelPadding{15.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> FieldLabelFraction{0.62f, StyleImpact::Layout, Fraction};
inline const StyleKey<float> DisabledOpacity{0.5f, StyleImpact::Paint, Fraction};
inline const StyleKey<float> SeparatorThickness{1.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> FocusThickness{2.0f, StyleImpact::Paint, NonNegative};

inline const StyleKey<Color> Heading{{100, 210, 225}, StyleImpact::Paint};
inline const StyleKey<Color> Marker{{100, 210, 225}, StyleImpact::Paint};
inline const StyleKey<Color> Link{{100, 210, 225}, StyleImpact::Paint};
inline const StyleKey<Color> LinkHover{{255, 195, 121}, StyleImpact::Paint};
inline const StyleKey<Color> Quote{{173, 188, 207}, StyleImpact::Paint};
inline const StyleKey<Color> QuoteBar{{100, 210, 225}, StyleImpact::Paint};
inline const StyleKey<Color> Strong{{255, 255, 255}, StyleImpact::Paint};
inline const StyleKey<Color> Emphasis{{255, 195, 121}, StyleImpact::Paint};
inline const StyleKey<Color> Strike{{173, 188, 207}, StyleImpact::Paint};
inline const StyleKey<Color> Code{{255, 195, 121}, StyleImpact::Paint};
inline const StyleKey<float> Heading1{1.8f, StyleImpact::Layout, Positive};
inline const StyleKey<float> Heading2{1.4f, StyleImpact::Layout, Positive};
inline const StyleKey<float> Heading3{1.22f, StyleImpact::Layout, Positive};
inline const StyleKey<float> Heading4{1.15f, StyleImpact::Layout, Positive};
inline const StyleKey<float> Heading5{1.08f, StyleImpact::Layout, Positive};
inline const StyleKey<float> Heading6{1.0f, StyleImpact::Layout, Positive};
inline const StyleKey<float> BlockGap{10.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> ListGap{2.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> CodePadding{10.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> MarkerGap{10.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> QuoteIndent{16.0f, StyleImpact::Layout, NonNegative};
inline const StyleKey<float> QuoteThickness{3.0f, StyleImpact::Paint, NonNegative};
inline const StyleKey<float> StrongOffset{1.0f, StyleImpact::Paint, NonNegative};
inline const StyleKey<float> DecorationThickness{1.0f, StyleImpact::Paint, NonNegative};
}  // namespace style
}  // namespace kiki
