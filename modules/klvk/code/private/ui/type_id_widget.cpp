#include <array>
#include <bit>
#include <kiki/ui.hpp>
#include <type_traits>

#include "ass/fixed_unordered_map.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/reflection/matrix_reflect.hpp"  // IWYU pragma: keep
#include "klvk/ui/type_id_widget_minimal.hpp"
#include "refl/get_static_type_info.hpp"
#include "refl/type_registry.hpp"

namespace klvk
{

using namespace edt::lazy_matrix_aliases;  // NOLINT

namespace
{

template <typename T>
bool EditProperty(kiki::Context& ui, std::string_view name, T& value)
{
    if constexpr (std::is_arithmetic_v<T>)
    {
        return ui.Drag(name, value).Apply(value);
    }
    else if constexpr (T::IsVector())
    {
        constexpr std::array labels{"X", "Y", "Z", "W"};
        std::array<float, T::Size()> widths{};
        widths.fill(1.f);
        ui.PushId(name);
        if (!name.empty()) ui.Text(name);
        ui.BeginTable(widths);
        bool changed = false;
        for (size_t index = 0; index < T::Size(); ++index)
        {
            if (index) ui.NextColumn();
            changed |= ui.Drag(labels[index], value[index], 0.01).Apply(value[index]);
        }
        ui.EndTable();
        ui.PopId();
        return changed;
    }
    else
    {
        if (!ui.TreeNode(name)) return false;
        bool changed = false;
        for (size_t row = 0; row < T::NumRows(); ++row)
        {
            auto vector = value.GetRow(row);
            ui.PushId(row);
            if (EditProperty(ui, {}, vector))
            {
                value.SetRow(row, vector);
                changed = true;
            }
            ui.PopId();
        }
        ui.TreePop();
        return changed;
    }
}

struct TypeWidgets
{
    bool (*edit)(kiki::Context&, std::string_view, void*);
    void (*inspect)(kiki::Context&, std::string_view, const void*);
};

template <typename Map>
[[nodiscard]] constexpr size_t CountSlotsWithoutCollisions(const Map& m)
{
    ass::FixedBitset<Map::Capacity()> bits;
    for (const auto& [key, value] : m)
    {
        using Hasher = typename Map::Hasher;
        bits.Set(m.ToIndex(Hasher{}(key)), true);
    }

    return bits.CountOnes();
}

template <int rot1, int rot2>
struct GUIDHasher
{
    [[nodiscard]] static constexpr size_t operator()(const edt::GUID& guid)
    {
        size_t a = guid.part1;
        size_t b = guid.part2;

        if constexpr (rot1)
        {
            a = std::rotr(a, rot1);
        }

        if constexpr (rot2)
        {
            b = std::rotr(b, rot2);
        }

        return a ^ b;
    }
};

using GuidToWidgetHasher = GUIDHasher<6, -6>;
inline constexpr size_t kGuidToWidgetCapacity = 25;
inline constexpr auto kGuidToWidget = []
{
    ass::FixedUnorderedMap<kGuidToWidgetCapacity, edt::GUID, TypeWidgets, GuidToWidgetHasher> map;

    auto add = [&]<typename T>()
    {
        map.Add(
            refl::GetStaticTypeGUID<T>(),
            TypeWidgets{
                .edit = [](kiki::Context& ui, std::string_view name, void* data)
                { return EditProperty(ui, name, *static_cast<T*>(data)); },
                .inspect =
                    [](kiki::Context& ui, std::string_view name, const void* data)
                {
                    auto copy = *static_cast<const T*>(data);
                    ui.BeginDisabled();
                    EditProperty(ui, name, copy);
                    ui.EndDisabled();
                }});
    };
    add.operator()<float>();
    add.operator()<double>();
    add.operator()<i8>();
    add.operator()<i16>();
    add.operator()<i32>();
    add.operator()<i64>();
    add.operator()<u8>();
    add.operator()<u16>();
    add.operator()<u32>();
    add.operator()<u64>();
    add.operator()<Vec2f>();
    add.operator()<Vec3f>();
    add.operator()<Vec4f>();
    add.operator()<Mat3f>();
    add.operator()<Mat4f>();
    return map;
}();

inline constexpr size_t nIndices = CountSlotsWithoutCollisions(kGuidToWidget);
static_assert(nIndices == kGuidToWidget.Size());

const TypeWidgets& GetTypeWidgets(const edt::GUID& guid)
{
    [[likely]] if (kGuidToWidget.Contains(guid))
    {
        return kGuidToWidget.Get(guid);
    }

    const auto type_info = refl::GetTypeRegistry()->FindType(guid);
    if (!type_info)
    {
        const auto char_arr = guid.ToCharArray();
        throw ErrorHandling::RuntimeErrorWithMessage(
            "Could not find a type with guid \"{}\", in the type registry",
            std::string_view{char_arr.data(), char_arr.size()});
    }

    throw ErrorHandling::RuntimeErrorWithMessage(
        "type \"{}\" is not supported by simple type widget feature",
        type_info->GetName());
}

}  // namespace

bool SimpleTypeWidget(kiki::Context& ui, edt::GUID type_guid, std::string_view name, void* value)
{
    return GetTypeWidgets(type_guid).edit(ui, name, value);
}

bool SimpleTypeWidget(kiki::Context& ui, edt::GUID type_guid, std::string_view name, const void* value)
{
    GetTypeWidgets(type_guid).inspect(ui, name, value);
    return false;
}

void TypeIdWidget(kiki::Context& ui, edt::GUID type_guid, void* base, bool& value_changed)
{
    const refl::Type* type_info = refl::GetTypeRegistry()->FindType(type_guid);
    ErrorHandling::Ensure(type_info != nullptr, "Unregistered reflected type");
    for (const refl::Field* field : type_info->GetFields())
    {
        void* pmember = field->GetValue(base);
        value_changed |= SimpleTypeWidget(ui, field->GetType()->GetGuid(), field->GetName(), pmember);
    }
}

}  // namespace klvk
