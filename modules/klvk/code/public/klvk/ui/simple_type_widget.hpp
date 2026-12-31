#pragma once

#include <refl/get_type_info.hpp>

#include "klvk/reflection/matrix_reflect.hpp"  // IWYU pragma: keep
#include "type_id_widget_minimal.hpp"

namespace klvk
{
template <typename T>
inline bool SimpleTypeWidget(kiki::Context& ui, std::string_view name, T& value)
{
    return klvk::SimpleTypeWidget(ui, refl::GetTypeInfo<std::remove_const_t<T>>()->GetGuid(), name, &value);
}

}  // namespace klvk
