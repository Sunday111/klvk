#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "klvk/integral_aliases.hpp"

namespace klvk
{

[[nodiscard]] inline std::span<const u8> AsBytes(std::string_view text)
{
    return {reinterpret_cast<const u8*>(text.data()), text.size()};
}

class Filesystem
{
public:
    [[nodiscard]] static size_t FileSize(const std::filesystem::path& path);
    // The destination span must match the file size.
    static void ReadFile(const std::filesystem::path& path, std::span<u8> buffer);
    static void ReadFile(const std::filesystem::path& path, std::vector<u8>& buffer);
    [[nodiscard]] static std::string ReadTextFile(const std::filesystem::path& path);
    static void WriteFile(const std::filesystem::path& path, std::span<const u8> buffer);

    // Atomically replaces destination with an already-written file. Source and
    // destination must be in the same filesystem; source no longer exists on success.
    static void InstallFileAtomically(const std::filesystem::path& source, const std::filesystem::path& destination);

    // Returns false only when the destination is already occupied.
    [[nodiscard]] static bool TryInstallNewFileAtomically(
        const std::filesystem::path& source,
        const std::filesystem::path& destination);

    // Note: this one is not recursive
    static std::optional<std::filesystem::path> FindFirstWithExtension(
        std::filesystem::path& directory,
        const std::string_view& extension);
};

}  // namespace klvk
