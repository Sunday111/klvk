#include "klvk/filesystem/filesystem.hpp"

#include <fmt/format.h>
#include <fmt/std.h>

#include <fstream>
#include <utility>

#include "klvk/error_handling.hpp"

#if (defined(WIN32) || defined(_WIN32) || defined(__WIN32)) && !defined(__CYGWIN__)
#undef APIENTRY
#include <Windows.h>
#endif

namespace klvk
{

size_t Filesystem::FileSize(const std::filesystem::path& path)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    ErrorHandling::Ensure(!error, "Failed to get size of {}: {}", path, error.message());
    ErrorHandling::Ensure(std::in_range<size_t>(size), "File is too large: {}", path);
    return static_cast<size_t>(size);
}

void Filesystem::ReadFile(const std::filesystem::path& path, std::span<u8> buffer)
{
    ErrorHandling::Ensure(std::in_range<std::streamsize>(buffer.size()), "Read buffer is too large for {}", path);
    std::ifstream file(path, std::ios::binary);
    ErrorHandling::Ensure(file.is_open(), "Failed to open {} for reading", path);
    if (!buffer.empty())
    {
        file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
        ErrorHandling::Ensure(file.good(), "Failed to read {} bytes from {}", buffer.size(), path);
    }
    ErrorHandling::Ensure(
        file.peek() == std::char_traits<char>::eof() && !file.bad(),
        "Failed to read all of {}",
        path);
}

void Filesystem::ReadFile(const std::filesystem::path& path, std::vector<u8>& buffer)
{
    std::vector<u8> contents(FileSize(path));
    ReadFile(path, std::span{contents});
    buffer.swap(contents);
}

std::string Filesystem::ReadTextFile(const std::filesystem::path& path)
{
    std::string text(FileSize(path), '\0');
    ReadFile(path, {reinterpret_cast<u8*>(text.data()), text.size()});
    return text;
}

void Filesystem::WriteFile(const std::filesystem::path& path, std::span<const u8> buffer)
{
    ErrorHandling::Ensure(std::in_range<std::streamsize>(buffer.size()), "Write buffer is too large for {}", path);
    std::ofstream file(path, std::ios::binary);
    ErrorHandling::Ensure(file.is_open(), "Failed to open {} for writing", path);
    if (!buffer.empty())
    {
        file.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
    }
    file.close();
    ErrorHandling::Ensure(file.good(), "Failed to write {}", path);
}

void Filesystem::InstallFileAtomically(const std::filesystem::path& source, const std::filesystem::path& destination)
{
#if (defined(WIN32) || defined(_WIN32) || defined(__WIN32)) && !defined(__CYGWIN__)
    const BOOL installed =
        MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    const DWORD last_error = installed != FALSE ? ERROR_SUCCESS : GetLastError();
    ErrorHandling::Ensure(
        installed != FALSE,
        "Failed to install file '{}' as '{}' (Windows error {})",
        source.string(),
        destination.string(),
        last_error);
#else
    std::error_code error;
    std::filesystem::rename(source, destination, error);
    ErrorHandling::Ensure(
        !error,
        "Failed to install file '{}' as '{}': {}",
        source.string(),
        destination.string(),
        error.message());
#endif
}

bool Filesystem::TryInstallNewFileAtomically(
    const std::filesystem::path& source,
    const std::filesystem::path& destination)
{
    std::error_code error;
    std::filesystem::create_hard_link(source, destination, error);
    if (error == std::errc::file_exists) return false;
    ErrorHandling::Ensure(!error, "Failed to install {} as {}: {}", source, destination, error.message());
    std::filesystem::remove(source, error);
    ErrorHandling::Ensure(!error, "Failed to remove temporary file {}: {}", source, error.message());
    return true;
}

std::optional<std::filesystem::path> Filesystem::FindFirstWithExtension(
    std::filesystem::path& directory,
    const std::string_view& extension)
{
    try
    {
        for (const auto& entry : std::filesystem::directory_iterator(directory))
        {
            if (const auto& path = entry.path(); !entry.is_directory())
            {
                const std::string filename = path.filename().string();
                if (auto index = filename.find('.'); index != std::string::npos)
                {
                    if (auto ext = std::string_view(filename).substr(index + 1); ext == extension)
                    {
                        return path;
                    }
                }
            }
        }

        return std::nullopt;
    }
    catch (const std::filesystem::filesystem_error& error)
    {
        ErrorHandling::ThrowWithMessage("Failed to search {}: {}", directory, error.what());
    }
}

}  // namespace klvk
