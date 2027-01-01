#pragma once

#include <any>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include "kiki/draw.hpp"

namespace kiki
{
enum class StyleImpact : std::uint8_t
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
    [[nodiscard]] const std::any* Find(size_t id) const noexcept;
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

inline const StyleKey<Color> Panel{{.r = 32, .g = 35, .b = 43, .a = 250}, StyleImpact::Paint};
inline const StyleKey<Color> WindowBorder{{.r = 117, .g = 145, .b = 171}, StyleImpact::Paint};
inline const StyleKey<Color> WindowShadow{{.r = 0, .g = 0, .b = 0, .a = 104}, StyleImpact::Paint};
inline const StyleKey<float> WindowBorderWidth{1.f, StyleImpact::Paint, NonNegative};
inline const StyleKey<float> WindowShadowSize{6.f, StyleImpact::Paint, NonNegative};
inline const StyleKey<Color> Bar{{.r = 41, .g = 46, .b = 57}, StyleImpact::Paint};
inline const StyleKey<Color> Field{{.r = 49, .g = 55, .b = 67}, StyleImpact::Paint};
inline const StyleKey<Color> Hover{{.r = 65, .g = 75, .b = 91}, StyleImpact::Paint};
inline const StyleKey<Color> Accent{{.r = 37, .g = 108, .b = 147}, StyleImpact::Paint};
inline const StyleKey<Color> Text{{.r = 230, .g = 233, .b = 240}, StyleImpact::Paint};
inline const StyleKey<Color> Invalid{{.r = 255, .g = 122, .b = 110}, StyleImpact::Paint};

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

inline const StyleKey<Color> Heading{{.r = 100, .g = 210, .b = 225}, StyleImpact::Paint};
inline const StyleKey<Color> Marker{{.r = 100, .g = 210, .b = 225}, StyleImpact::Paint};
inline const StyleKey<Color> Link{{.r = 100, .g = 210, .b = 225}, StyleImpact::Paint};
inline const StyleKey<Color> LinkHover{{.r = 255, .g = 195, .b = 121}, StyleImpact::Paint};
inline const StyleKey<Color> Quote{{.r = 173, .g = 188, .b = 207}, StyleImpact::Paint};
inline const StyleKey<Color> QuoteBar{{.r = 100, .g = 210, .b = 225}, StyleImpact::Paint};
inline const StyleKey<Color> Strong{{.r = 255, .g = 255, .b = 255}, StyleImpact::Paint};
inline const StyleKey<Color> Emphasis{{.r = 255, .g = 195, .b = 121}, StyleImpact::Paint};
inline const StyleKey<Color> Strike{{.r = 173, .g = 188, .b = 207}, StyleImpact::Paint};
inline const StyleKey<Color> Code{{.r = 255, .g = 195, .b = 121}, StyleImpact::Paint};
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
