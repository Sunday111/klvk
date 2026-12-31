#pragma once

#include <string_view>

#include "edt/guid.hpp"

namespace kiki
{
class Context;
}

namespace klvk
{

bool SimpleTypeWidget(kiki::Context& ui, edt::GUID type_guid, std::string_view name, void* value);
bool SimpleTypeWidget(kiki::Context& ui, edt::GUID type_guid, std::string_view name, const void* value);
void TypeIdWidget(kiki::Context& ui, edt::GUID type_guid, void* base, bool& value_changed);

}  // namespace klvk
