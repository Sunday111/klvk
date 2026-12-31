#pragma once

#include <filesystem>

#include "klvk/integral_aliases.hpp"

namespace klvk::os
{
std::filesystem::path GetExecutablePath();
inline std::filesystem::path GetExecutableDir()
{
    return GetExecutablePath().parent_path();
}
u64 GetProcessId();
}  // namespace klvk::os
