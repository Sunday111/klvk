#include "slang_shader_compiler.hpp"

#include <slang-com-ptr.h>
#include <slang.h>

#include <array>
#include <utility>

#include "klvk/error_handling.hpp"

#if KLVK_ENABLE_VULKAN
#include <slang-tag-version.h>

#include <cstring>
#include <vector>

#include "graphics/shader/shader_reflection_json.hpp"
#include "shader_cache_hash.hpp"
#endif

namespace klvk
{

slang::IGlobalSession& SlangShaderCompiler::GetGlobalSession()
{
    if (!global_session_)
    {
        Slang::ComPtr<slang::IGlobalSession> created;
        ErrorHandling::Ensure(
            SLANG_SUCCEEDED(slang::createGlobalSession(created.writeRef())) && created,
            "Failed to create Slang global session");
        global_session_ = std::move(created);
    }
    return *global_session_;
}

std::string SlangShaderCompiler::GetBlobText(slang::IBlob* blob)
{
    if (blob == nullptr || blob->getBufferSize() == 0) return {};
    return {static_cast<const char*>(blob->getBufferPointer()), blob->getBufferSize()};
}

void SlangShaderCompiler::EnsureSelfContained(slang::IModule& module, const std::filesystem::path& source_path)
{
    const SlangInt32 dependency_count = module.getDependencyFileCount();
    std::string external_dependencies;
    for (SlangInt32 index = 0; index != dependency_count; ++index)
    {
        const char* dependency_path = module.getDependencyFilePath(index);
        if (dependency_path != nullptr &&
            std::filesystem::weakly_canonical(dependency_path) == std::filesystem::weakly_canonical(source_path))
        {
            continue;
        }
        if (!external_dependencies.empty()) external_dependencies += ", ";
        external_dependencies += dependency_path == nullptr ? "<unknown>" : dependency_path;
    }
    ErrorHandling::Ensure(
        external_dependencies.empty(),
        "Slang shader '{}' references external dependency files ({}); imports and includes are unsupported until "
        "shader "
        "cache keys track transitive dependency contents",
        source_path.string(),
        external_dependencies);
}

#if KLVK_ENABLE_VULKAN
u64 SlangShaderCompiler::MakeKey(std::string_view source) noexcept
{
    u64 hash = ShaderCacheHash::String(source);
    constexpr std::string_view toolchain = SLANG_TAG_VERSION;
    hash = ShaderCacheHash::String(hash, toolchain);
    hash = ShaderCacheHash::Value(hash, kTargetFormat);
    hash = ShaderCacheHash::String(hash, kTargetProfile);
    hash = ShaderCacheHash::Value(hash, kTargetFlags);
    hash = ShaderCacheHash::Value(hash, kFloatingPointMode);
    hash = ShaderCacheHash::Value(hash, kLineDirectiveMode);
    hash = ShaderCacheHash::Value(hash, kForceScalarBufferLayout);
    hash = ShaderCacheHash::Value(hash, kSessionFlags);
    hash = ShaderCacheHash::Value(hash, kMatrixLayout);
    hash = ShaderCacheHash::Value(hash, kEnableEffectAnnotations);
    hash = ShaderCacheHash::Value(hash, kAllowGlslSyntax);
    return ShaderCacheHash::Value(hash, kSkipSpirvValidation);
}

std::shared_ptr<const CompiledShader> SlangShaderCompiler::Compile(
    const std::string& source,
    const std::filesystem::path& source_path)
{
    std::scoped_lock lock(mutex_);
    ShaderInterface reflection;
    const auto spirv = Emit(
        source,
        source_path,
        {.format = kTargetFormat, .profile = kTargetProfile.data(), .reflection = &reflection});
    const size_t byte_size = spirv->getBufferSize();
    ErrorHandling::Ensure(
        byte_size != 0 && byte_size % sizeof(u32) == 0,
        "Slang produced an invalid SPIR-V size for '{}'",
        source_path.string());
    auto mutable_spirv_words = std::make_shared<std::vector<u32>>(byte_size / sizeof(u32));
    std::memcpy(mutable_spirv_words->data(), spirv->getBufferPointer(), byte_size);
    ErrorHandling::Ensure(
        !mutable_spirv_words->empty() && mutable_spirv_words->front() == kSpirvMagic,
        "Slang produced invalid SPIR-V for '{}'",
        source_path.string());
    std::shared_ptr<const std::vector<u32>> spirv_words = std::move(mutable_spirv_words);

    return std::make_shared<const CompiledShader>(CompiledShader{
        .spirv = std::move(spirv_words),
        .interface = std::make_shared<const ShaderInterface>(std::move(reflection)),
    });
}
#endif

#if KLVK_ENABLE_OPENGL
std::string SlangShaderCompiler::CompileGlsl(const std::string& source, const std::filesystem::path& source_path)
{
    // Slang normally emits Vulkan vertex/instance builtins or requires GLSL 4.60.
    // OpenGL 4.5 core exposes the corresponding draw IDs directly.
    static constexpr std::string_view preamble = R"slang(#define KLVK_OPENGL 1
__target_intrinsic(glsl, "uint(gl_VertexID)")
uint klvkVertexID();
__target_intrinsic(glsl, "uint(gl_InstanceID)")
uint klvkInstanceID();
#line 1
)slang";
    std::scoped_lock lock(mutex_);
    const auto found = glsl_cache_.find(source_path);
    if (found != glsl_cache_.end() && found->second.source == source) return found->second.glsl;

    const auto code = Emit(std::string(preamble) + source, source_path, {.format = SLANG_GLSL, .profile = "glsl_450"});
    auto glsl = GetBlobText(code);
    ErrorHandling::Ensure(!glsl.empty(), "Slang produced empty GLSL for '{}'", source_path.string());
    glsl_cache_.insert_or_assign(source_path, GlslEntry{.source = source, .glsl = glsl});
    return glsl;
}
#endif

Slang::ComPtr<slang::IBlob>
SlangShaderCompiler::Emit(const std::string& source, const std::filesystem::path& source_path, Target output)
{
    slang::IGlobalSession& global = GetGlobalSession();

    slang::TargetDesc target{};
    target.format = output.format;
    target.profile = global.findProfile(output.profile);
    target.flags = kTargetFlags;
    target.floatingPointMode = kFloatingPointMode;
    target.lineDirectiveMode = kLineDirectiveMode;
    target.forceGLSLScalarBufferLayout = kForceScalarBufferLayout;

    slang::SessionDesc session_desc{};
    session_desc.targets = &target;
    session_desc.targetCount = 1;
    session_desc.flags = kSessionFlags;
    session_desc.defaultMatrixLayoutMode = kMatrixLayout;
    session_desc.enableEffectAnnotations = kEnableEffectAnnotations;
    session_desc.allowGLSLSyntax = kAllowGlslSyntax;
    session_desc.skipSPIRVValidation = kSkipSpirvValidation;

    Slang::ComPtr<slang::ISession> session;
    ErrorHandling::Ensure(
        SLANG_SUCCEEDED(global.createSession(session_desc, session.writeRef())) && session,
        "Failed to create Slang session for '{}'",
        source_path.string());

    const std::string module_name = source_path.stem().string();
    Slang::ComPtr<slang::IBlob> diagnostics;
    slang::IModule* module = session->loadModuleFromSourceString(
        module_name.c_str(),
        source_path.string().c_str(),
        source.c_str(),
        diagnostics.writeRef());
    ErrorHandling::Ensure(
        module != nullptr,
        "Failed to compile Slang shader '{}':\n{}",
        source_path.string(),
        GetBlobText(diagnostics));
    EnsureSelfContained(*module, source_path);

    Slang::ComPtr<slang::IEntryPoint> entry_point;
    ErrorHandling::Ensure(
        SLANG_SUCCEEDED(module->findEntryPointByName("main", entry_point.writeRef())) && entry_point,
        "Slang shader '{}' must define an entry point named 'main'",
        source_path.string());

    const std::array<slang::IComponentType*, 2> components{module, entry_point.get()};
    Slang::ComPtr<slang::IComponentType> composed;
    diagnostics.setNull();
    ErrorHandling::Ensure(
        SLANG_SUCCEEDED(session->createCompositeComponentType(
            components.data(),
            components.size(),
            composed.writeRef(),
            diagnostics.writeRef())) &&
            composed,
        "Failed to compose Slang program '{}':\n{}",
        source_path.string(),
        GetBlobText(diagnostics));

    Slang::ComPtr<slang::IComponentType> linked;
    diagnostics.setNull();
    ErrorHandling::Ensure(
        SLANG_SUCCEEDED(composed->link(linked.writeRef(), diagnostics.writeRef())) && linked,
        "Failed to link Slang program '{}':\n{}",
        source_path.string(),
        GetBlobText(diagnostics));

    Slang::ComPtr<slang::IBlob> code;
    diagnostics.setNull();
    ErrorHandling::Ensure(
        SLANG_SUCCEEDED(linked->getEntryPointCode(0, 0, code.writeRef(), diagnostics.writeRef())) && code,
        "Failed to emit code for Slang shader '{}':\n{}",
        source_path.string(),
        GetBlobText(diagnostics));

#if KLVK_ENABLE_VULKAN
    if (output.reflection != nullptr)
    {
        diagnostics.setNull();
        slang::ProgramLayout* layout = linked->getLayout(0, diagnostics.writeRef());
        ErrorHandling::Ensure(
            layout != nullptr,
            "Failed to reflect Slang shader '{}':\n{}",
            source_path.string(),
            GetBlobText(diagnostics));
        *output.reflection = ShaderReflectionJson::Read(*layout);
    }
#endif
    return code;
}

}  // namespace klvk
