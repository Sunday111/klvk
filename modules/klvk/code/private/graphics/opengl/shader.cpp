#include "klvk/opengl/shader.hpp"

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "edt/functional/on_scope_leave.hpp"
#include "graphics/shader/slang_shader_compiler.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/filesystem/filesystem.hpp"

namespace klvk::gl
{
namespace
{
std::string CompilerLog(GLuint object, auto query, auto read)
{
    GLint length = 0;
    query(object, GL_INFO_LOG_LENGTH, &length);
    if (length <= 0) return {};
    std::string message(static_cast<size_t>(length), '\0');
    GLsizei written = 0;
    read(object, length, &written, message.data());
    message.resize(static_cast<size_t>(written));
    return message;
}

GLuint CompileStage(const ShaderStage& stage)
{
    static SlangShaderCompiler compiler;
    std::string slang;
    for (const auto& [name, value] : stage.defines)
    {
        static constexpr std::string_view identifiers = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
        ErrorHandling::Ensure(
            !name.empty() && identifiers.contains(name.front()) &&
                name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") ==
                    std::string::npos,
            "Invalid shader define '{}' for '{}'",
            name,
            stage.path.string());
        slang += "#define " + name + " " + std::to_string(value) + "\n";
    }
    if (!slang.empty()) slang += "#line 1\n";
    slang += Filesystem::ReadTextFile(stage.path);
    const auto source = compiler.CompileGlsl(slang, stage.path);
    const auto shader = CreateShader(stage.stage);
    ErrorHandling::Ensure(shader != 0, "Could not allocate OpenGL shader for '{}'", stage.path.string());
    const char* text = source.c_str();
    ShaderSource(shader, 1, &text, nullptr);
    CompileShader(shader);
    GLint compiled = 0;
    GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled)
    {
        [[maybe_unused]] auto cleanup = edt::OnScopeLeave([&] { DeleteShader(shader); });
        ErrorHandling::ThrowWithMessage(
            "OpenGL compilation failed for '{}':\n{}",
            stage.path.string(),
            CompilerLog(shader, GetShaderiv, GetShaderInfoLog));
    }
    return shader;
}
}  // namespace

GLuint BuildProgram(std::span<const ShaderStage> stages)
{
    ErrorHandling::Ensure(!stages.empty(), "An OpenGL program needs at least one shader");
    std::vector<GLuint> shaders;
    shaders.reserve(stages.size());
    auto program = CreateProgram();
    ErrorHandling::Ensure(program != 0, "Could not allocate OpenGL program");
    auto cleanup = edt::OnScopeLeave(
        [&]
        {
            if (program) DeleteProgram(program);
            for (const auto shader : shaders) DeleteShader(shader);
        });
    for (const auto& stage : stages)
    {
        shaders.push_back(CompileStage(stage));
        AttachShader(program, shaders.back());
    }
    LinkProgram(program);
    GLint linked = 0;
    GetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked)
    {
        std::string paths;
        for (const auto& stage : stages) paths += stage.path.string() + "\n";
        ErrorHandling::ThrowWithMessage(
            "OpenGL link failed for:\n{}{}",
            paths,
            CompilerLog(program, GetProgramiv, GetProgramInfoLog));
    }
    for (const auto shader : shaders) DetachShader(program, shader);
    return std::exchange(program, 0u);
}

GLuint BuildProgram(
    const std::filesystem::path& vertex,
    const std::filesystem::path& fragment,
    const std::filesystem::path& geometry)
{
    const std::array stages{
        ShaderStage{.stage = GL_VERTEX_SHADER, .path = vertex},
        ShaderStage{.stage = GL_FRAGMENT_SHADER, .path = fragment},
        ShaderStage{.stage = GL_GEOMETRY_SHADER, .path = geometry}};
    return BuildProgram(std::span(stages).first(geometry.empty() ? 2 : 3));
}
}  // namespace klvk::gl
