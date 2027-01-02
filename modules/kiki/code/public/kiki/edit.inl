private:
struct EditorState
{
    uint64_t id{}, owner{};
    std::string original;
    std::string buffer;
    size_t caret{};
    size_t anchor{};
    size_t first{};
    float start_x{};
    bool typing{};
    bool seen{};
    bool cancelled{};
};

EditorState editor_{};
EditorState closing_editor_{};

void EndEditingFrame();
void CancelEditing();
void StartEdit(uint64_t id, std::string_view text, bool typing);
void EditString(EditorState& state, Rect bounds, bool started);
Rect DrawEditBackground(uint64_t id, Rect bounds, std::string_view label, float fraction);
void DrawBuffer(EditorState& state, Rect bounds, bool valid);
using SliderScalar = long double;  // NOLINT(google-runtime-float): preserve wide integer slider precision.
static SliderScalar
SliderPosition(SliderScalar input, SliderScalar low, SliderScalar high, bool logarithmic, bool inverse);

enum class NumericMode : std::uint8_t
{
    Input,
    Slider,
    Drag
};

template <typename T>
EditResult<T> Number(std::string_view label, T value, NumericMode mode, T low, T high, double speed, bool logarithmic)
{
    if (high < low) std::swap(low, high);
    const auto minimum = static_cast<SliderScalar>(low);
    const auto maximum = static_cast<SliderScalar>(high);
    const auto rate = static_cast<SliderScalar>(speed);
    const uint64_t id = Id(label);
    const Rect bounds = Item(label);
    Interact(id, bounds);
    const bool ctrl = KeyDown(Key::LeftCtrl) || KeyDown(Key::RightCtrl);
    const bool arrows = Focused(id) && (KeyPressed(Key::LeftArrow) || KeyPressed(Key::RightArrow));
    const bool enter = KeyPressed(Key::Enter) || KeyPressed(Key::KeypadEnter);
    const bool wants_text = mode == NumericMode::Input || ctrl || MouseDoubleClicked(ButtonId::Left) || enter;
    EditResult<T> result{value};
    std::array<char, 96> buffer{};
    auto format = [&buffer](T current)
    {
        const auto converted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), current);
        return std::string_view(buffer.data(), static_cast<size_t>(converted.ptr - buffer.data()));
    };
    auto parse = [](std::string_view text, T& parsed)
    {
        auto end = text.data() + text.size();
        auto r = std::from_chars(text.data(), end, parsed);
        if (r.ec != std::errc{} || r.ptr != end) return false;
        if constexpr (std::floating_point<T>) return std::isfinite(parsed);
        return true;
    };
    auto convert = [low, high](SliderScalar x) -> T
    {
        if constexpr (std::integral<T>) x = std::round(x);
        if (!(x > static_cast<SliderScalar>(low))) return low;
        if (x >= static_cast<SliderScalar>(high)) return high;
        return static_cast<T>(x);
    };
    if (editor_.id != id &&
        (Pressed(id) || (Focused(id) && (enter || KeyPressed(Key::Space) || mode == NumericMode::Input))))
    {
        StartEdit(id, format(value), wants_text || !Pressed(id));
        result.began = true;
    }
    EditorState* state = editor_.id == id ? &editor_ : closing_editor_.id == id ? &closing_editor_ : nullptr;
    const bool typing = state && state->typing;
    bool valid = true;
    if (state)
    {
        state->seen = true;
        T start = value;
        parse(state->original, start);
        result.cancelled = state->cancelled || (Focused(id) && KeyPressed(Key::Escape));
        if (!typing && !result.cancelled)
        {
            if (mode == NumericMode::Slider)
            {
                SliderScalar t = static_cast<SliderScalar>(
                    (MousePosition().x() - bounds.position.x()) / std::max(bounds.size.x(), 1.f));
                result.value = convert(SliderPosition(t, minimum, maximum, logarithmic, true));
            }
            else
            {
                result.value = convert(
                    static_cast<SliderScalar>(start) +
                    static_cast<SliderScalar>(MousePosition().x() - state->start_x) * rate);
            }
            result.committed = Released(id) || !Held(id);
        }
        if (result.cancelled) result.value = start;
    }
    else if (arrows)
    {
        const int direction = KeyPressed(Key::RightArrow) ? 1 : -1;
        SliderScalar step = rate;
        if (mode == NumericMode::Slider)
        {
            step = (maximum - minimum) / 100;
            if constexpr (std::integral<T>) step = 1;
        }
        result.value = convert(static_cast<SliderScalar>(value) + step * direction);
        result.began = result.committed = true;
    }
    float fraction =
        mode == NumericMode::Slider
            ? static_cast<float>(
                  SliderPosition(static_cast<SliderScalar>(result.value), minimum, maximum, logarithmic, false))
            : 0.f;
    Rect field = DrawEditBackground(id, bounds, label, fraction);
    if (typing && !result.cancelled)
    {
        if (Focused(id)) EditString(*state, field, result.began);
        T parsed{};
        valid = parse(state->buffer, parsed);
        if (valid) result.value = std::clamp(parsed, low, high);
        if (!Focused(id) || (!result.began && enter))
        {
            result.committed = valid;
            result.cancelled = !valid;
            if (!valid) parse(state->original, result.value);
        }
    }
    if (state && (result.cancelled || result.committed))
    {
        state->id = 0;
        if (typing && Focused(id)) Focus(0);
    }
    if (typing && state->id)
    {
        DrawBuffer(*state, field, valid);
    }
    else
    {
        Label(field, format(result.value), Get(style::Text));
    }
    result.changed = (result.value < value || result.value > value);
    return result;
}

public:
template <SliderValue T>
EditResult<T> Slider(
    std::string_view label,
    T value,
    std::type_identity_t<T> min,
    std::type_identity_t<T> max,
    bool logarithmic = false)
{
    return Number(label, value, NumericMode::Slider, min, max, 1, logarithmic);
}
template <SliderValue T, SliderValue Speed = double>
EditResult<T> Drag(
    std::string_view label,
    T value,
    Speed speed = 1,
    std::type_identity_t<T> min = std::numeric_limits<T>::lowest(),
    std::type_identity_t<T> max = std::numeric_limits<T>::max())
{
    return Number(label, value, NumericMode::Drag, min, max, static_cast<double>(speed), false);
}
template <SliderValue T>
EditResult<T> Input(std::string_view label, T value)
{
    return Number(
        label,
        value,
        NumericMode::Input,
        std::numeric_limits<T>::lowest(),
        std::numeric_limits<T>::max(),
        1,
        false);
}
EditResult<std::string> InputText(std::string_view label, std::string_view value);
EditResult<edt::Vec3f> ColorEdit(std::string_view label, edt::Vec3f value);
