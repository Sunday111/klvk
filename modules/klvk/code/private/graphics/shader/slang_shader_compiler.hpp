#pragma once

#include <slang-com-ptr.h>
#include <slang.h>

#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

#if KLVK_ENABLE_OPENGL
#include <map>
#endif

#if KLVK_ENABLE_VULKAN
#include <memory>

#include "klvk/shader/shader_interface.hpp"
#endif

namespace klvk
{

class SlangShaderCompiler
{
public:
    SlangShaderCompiler() = default;
    SlangShaderCompiler(const SlangShaderCompiler&) = delete;
    SlangShaderCompiler(SlangShaderCompiler&&) = delete;
    SlangShaderCompiler& operator=(const SlangShaderCompiler&) = delete;
    SlangShaderCompiler& operator=(SlangShaderCompiler&&) = delete;

#if KLVK_ENABLE_VULKAN
    [[nodiscard]] static u64 MakeKey(std::string_view source) noexcept;
    [[nodiscard]] std::shared_ptr<const CompiledShader> Compile(
        const std::string& source,
        const std::filesystem::path& source_path);
#endif
#if KLVK_ENABLE_OPENGL
    [[nodiscard]] std::string CompileGlsl(const std::string& source, const std::filesystem::path& source_path);
#endif

private:
    struct Target
    {
        SlangCompileTarget format{};
        const char* profile{};
#if KLVK_ENABLE_VULKAN
        ShaderInterface* reflection = nullptr;
#endif
    };

#if KLVK_ENABLE_OPENGL
    struct GlslEntry
    {
        std::string source;
        std::string glsl;
    };

    std::map<std::filesystem::path, GlslEntry> glsl_cache_;
#endif

    [[nodiscard]] Slang::ComPtr<slang::IBlob>
    Emit(const std::string& source, const std::filesystem::path& source_path, Target output);

#if KLVK_ENABLE_VULKAN
    static constexpr u32 kSpirvMagic = 0x07230203;
    static constexpr std::string_view kTargetProfile = "spirv_1_6";
    static constexpr SlangCompileTarget kTargetFormat = SLANG_SPIRV;
#endif
    static constexpr SlangTargetFlags kTargetFlags = kDefaultTargetFlags;
    static constexpr SlangFloatingPointMode kFloatingPointMode = SLANG_FLOATING_POINT_MODE_DEFAULT;
    static constexpr SlangLineDirectiveMode kLineDirectiveMode = SLANG_LINE_DIRECTIVE_MODE_DEFAULT;
    static constexpr bool kForceScalarBufferLayout = false;
    static constexpr slang::SessionFlags kSessionFlags = slang::kSessionFlags_None;
    static constexpr SlangMatrixLayoutMode kMatrixLayout = SLANG_MATRIX_LAYOUT_COLUMN_MAJOR;
    static constexpr bool kEnableEffectAnnotations = false;
    static constexpr bool kAllowGlslSyntax = false;
    static constexpr bool kSkipSpirvValidation = false;

    [[nodiscard]] slang::IGlobalSession& GetGlobalSession();
    [[nodiscard]] static std::string GetBlobText(slang::IBlob* blob);
    static void EnsureSelfContained(slang::IModule& module, const std::filesystem::path& source_path);

    std::mutex mutex_;
    Slang::ComPtr<slang::IGlobalSession> global_session_;
};

}  // namespace klvk
