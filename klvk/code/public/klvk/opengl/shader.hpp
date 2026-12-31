#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "klvk/opengl/loader.hpp"

namespace klvk::gl
{
struct ShaderDefine
{
    std::string name;
    int value;
};

struct ShaderStage
{
    GLenum stage;
    std::filesystem::path path;
    std::vector<ShaderDefine> defines{};
};

// Caller owns the returned program and destroys it on the current context.
[[nodiscard]] GLuint BuildProgram(std::span<const ShaderStage> stages);
[[nodiscard]] GLuint BuildProgram(
    const std::filesystem::path& vertex,
    const std::filesystem::path& fragment,
    const std::filesystem::path& geometry = {});
}  // namespace klvk::gl
