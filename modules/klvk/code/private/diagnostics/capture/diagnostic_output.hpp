#pragma once

#include <fmt/format.h>

#include <atomic>
#include <filesystem>
#include <random>
#include <string_view>

#include "klvk/filesystem/filesystem.hpp"
#include "klvk/platform/os/os.hpp"

namespace klvk::diagnostic_output
{
struct Naming
{
    std::string_view prefix;
    std::string_view extension;

    [[nodiscard]] std::filesystem::path Generate(const std::filesystem::path& directory) const
    {
        std::random_device random;
        std::filesystem::path path;
        do
        {
            path = directory / fmt::format("{}_{:08x}{:08x}{}", prefix, random(), random(), extension);
        } while (std::filesystem::exists(std::filesystem::symlink_status(path)));
        return path;
    }

    void Install(const std::filesystem::path& temporary, std::filesystem::path& path) const
    {
        while (!Filesystem::TryInstallNewFileAtomically(temporary, path)) path = Generate(path.parent_path());
    }
};

inline constexpr Naming kScreenshot{.prefix = "screenshot", .extension = ".png"};
inline constexpr Naming kRecording{.prefix = "record", .extension = ".json"};
inline constexpr Naming kVideo{.prefix = "replay", .extension = ".mp4"};

[[nodiscard]] inline std::filesystem::path TemporaryPath(std::filesystem::path path)
{
    static std::atomic<u64> sequence = 0;
    path += fmt::format(".tmp.{}.{}", os::GetProcessId(), sequence.fetch_add(1, std::memory_order_relaxed));
    return path;
}
}  // namespace klvk::diagnostic_output
