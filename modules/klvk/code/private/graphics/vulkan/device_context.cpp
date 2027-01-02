#include "klvk/vulkan/device_context.hpp"

#include <fmt/core.h>
#include <vk_mem_alloc.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <vector>

#include "graphics/vulkan/glfw_surface.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/shader/shader_cache_manager.hpp"
#include "klvk/shader/shader_module.hpp"
#include "klvk/vulkan/vulkan_common.hpp"

namespace klvk
{
namespace
{

VKAPI_ATTR vk::Bool32 VKAPI_CALL DebugMessengerCallback(
    vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
    [[maybe_unused]] vk::DebugUtilsMessageTypeFlagsEXT type,
    const vk::DebugUtilsMessengerCallbackDataEXT* callback_data,
    [[maybe_unused]] void* user_data)
{
    const auto style = severity >= vk::DebugUtilsMessageSeverityFlagBitsEXT::eError ? fmt::fg(fmt::rgb(255, 0, 0))
                                                                                    : fmt::fg(fmt::rgb(255, 255, 0));
    fmt::print(stderr, style, "[vulkan] {}\n", callback_data->pMessage);
    return vk::False;
}

vk::DebugUtilsMessengerCreateInfoEXT MakeDebugMessengerCreateInfo()
{
    return vk::DebugUtilsMessengerCreateInfoEXT{}
        .setMessageSeverity(
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning | vk::DebugUtilsMessageSeverityFlagBitsEXT::eError)
        .setMessageType(
            vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral | vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
            vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance)
        .setPfnUserCallback(DebugMessengerCallback);
}

bool HasLayer(std::string_view name)
{
    const auto layers = vk::enumerateInstanceLayerProperties();
    for (const auto& layer : layers)
    {
        if (name == layer.layerName) return true;
    }
    return false;
}

bool HasDeviceExtension(vk::PhysicalDevice device, std::string_view name)
{
    const auto extensions = device.enumerateDeviceExtensionProperties();
    for (const auto& extension : extensions)
    {
        if (name == extension.extensionName) return true;
    }
    return false;
}

rhi::FormatSupport QueryFormat(vk::PhysicalDevice device, vk::Format format, bool depth = false)
{
    const auto features = device.getFormatProperties(format).optimalTilingFeatures;
    using Flags = vk::FormatFeatureFlagBits;
    rhi::FormatSupport result;
    result.sampled = static_cast<bool>(features & Flags::eSampledImage);
    result.attachment =
        static_cast<bool>(features & (depth ? Flags::eDepthStencilAttachment : Flags::eColorAttachment));
    result.blend = static_cast<bool>(features & Flags::eColorAttachmentBlend);
    result.readback = static_cast<bool>(features & Flags::eTransferSrc);
    if (result.attachment)
    {
        const auto usage =
            depth ? vk::ImageUsageFlagBits::eDepthStencilAttachment : vk::ImageUsageFlagBits::eColorAttachment;
        vk::ImageFormatProperties properties;
        if (device.getImageFormatProperties(
                format,
                vk::ImageType::e2D,
                vk::ImageTiling::eOptimal,
                usage,
                {},
                &properties) == vk::Result::eSuccess)
        {
            result.sample_counts = static_cast<u32>(properties.sampleCounts);
        }
    }
    return result;
}

bool SupportsCudaExport(vk::PhysicalDevice device)
{
    if (!HasDeviceExtension(device, vk::KHRExternalMemoryFdExtensionName)) return false;

    constexpr auto type = vk::ExternalMemoryHandleTypeFlagBits::eOpaqueFd;
    const auto info = vk::PhysicalDeviceExternalBufferInfo{}
                          .setUsage(vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eTransferDst)
                          .setHandleType(type);
    const auto properties = device.getExternalBufferProperties(info).externalMemoryProperties;
    return (properties.externalMemoryFeatures & vk::ExternalMemoryFeatureFlagBits::eExportable) &&
           (properties.compatibleHandleTypes & type);
}

rhi::DeviceCapabilities
QueryCapabilities(vk::PhysicalDevice device, vk::QueueFlags queue_flags, const vk::PhysicalDeviceFeatures& features)
{
    const auto chain = device.getProperties2<
        vk::PhysicalDeviceProperties2,
        vk::PhysicalDeviceIDProperties,
        vk::PhysicalDeviceDriverProperties>();
    const auto& props = chain.get<vk::PhysicalDeviceProperties2>().properties;
    const auto& driver = chain.get<vk::PhysicalDeviceDriverProperties>();
    const auto& limits = props.limits;
    rhi::DeviceCapabilities caps;
    caps.backend = rhi::Backend::Vulkan;
    caps.name = props.deviceName.data();
    caps.software = props.deviceType == vk::PhysicalDeviceType::eCpu;
    caps.driver = fmt::format("{} {}", driver.driverName.data(), driver.driverInfo.data());
    caps.version = fmt::format(
        "{}.{}.{}",
        VK_API_VERSION_MAJOR(props.apiVersion),
        VK_API_VERSION_MINOR(props.apiVersion),
        VK_API_VERSION_PATCH(props.apiVersion));
    std::ranges::copy(chain.get<vk::PhysicalDeviceIDProperties>().deviceUUID, caps.device_uuid.begin());
    caps.limits.max_texture_size = limits.maxImageDimension2D;
    caps.limits.max_sampled_textures =
        std::min(limits.maxPerStageDescriptorSampledImages, limits.maxPerStageDescriptorSamplers);
    caps.limits.max_vertex_attributes = limits.maxVertexInputAttributes;
    caps.limits.uniform_alignment = limits.minUniformBufferOffsetAlignment;
    caps.limits.storage_alignment = limits.minStorageBufferOffsetAlignment;
    caps.limits.max_uniform_range = limits.maxUniformBufferRange;
    caps.limits.max_storage_range = limits.maxStorageBufferRange;
    std::ranges::copy(limits.maxComputeWorkGroupCount, caps.limits.max_dispatch.begin());

    using rhi::Format;
    caps[Format::R8Unorm] = QueryFormat(device, vk::Format::eR8Unorm);
    caps[Format::RGBA8Unorm] = QueryFormat(device, vk::Format::eR8G8B8A8Unorm);
    caps[Format::RGBA32Float] = QueryFormat(device, vk::Format::eR32G32B32A32Sfloat);
    caps[Format::DepthStencil] = QueryFormat(device, vk::Format::eD32SfloatS8Uint, true);
    if (!caps[Format::DepthStencil].attachment)
    {
        caps[Format::DepthStencil] = QueryFormat(device, vk::Format::eD24UnormS8Uint, true);
    }
    caps[Format::Depth] = caps[Format::DepthStencil].attachment ? caps[Format::DepthStencil]
                                                                : QueryFormat(device, vk::Format::eD32Sfloat, true);

    using rhi::Feature;
    caps[Feature::Depth] = caps[Format::Depth].attachment;
    caps[Feature::Stencil] = caps[Format::DepthStencil].attachment;
    caps[Feature::Wireframe] = features.fillModeNonSolid;
    caps[Feature::Compute] = static_cast<bool>(queue_flags & vk::QueueFlagBits::eCompute);
    caps[Feature::Geometry] = features.geometryShader;
    caps[Feature::LargePoints] = features.largePoints && limits.pointSizeRange[1] >= 15.f;
    caps[Feature::Tessellation] = features.tessellationShader;
    const auto& accumulation = caps[Format::RGBA32Float];
    const auto float_features = device.getFormatProperties(vk::Format::eR32G32B32A32Sfloat).optimalTilingFeatures;
    caps[Feature::FloatAccumulation] = accumulation.attachment && accumulation.blend && accumulation.sampled &&
                                       (float_features & vk::FormatFeatureFlagBits::eSampledImageFilterLinear);
    // The CUDA application additionally checks runtime visibility and matches device UUIDs.
    constexpr u32 kNvidiaVendorId = 0x10de;
    caps[Feature::CudaInterop] = props.vendorID == kNvidiaVendorId && SupportsCudaExport(device);
    return caps;
}

}  // namespace

DeviceContext::DeviceContext(Window* presentation_window) : DeviceContext(presentation_window, Settings{}) {}

DeviceContext::DeviceContext(Window* presentation_window, const Settings& settings)
{
    InitializeVulkanDispatcher();
    presentation_enabled_ = presentation_window != nullptr;
    CreateInstance(settings, presentation_window);
    if (presentation_window) surface_ = CreateVulkanSurface(*presentation_window, instance_.get());
    PickPhysicalDevice(settings);
    CreateDevice();
    CreateAllocator();

    const auto pool_info = vk::CommandPoolCreateInfo{}
                               .setFlags(vk::CommandPoolCreateFlagBits::eTransient)
                               .setQueueFamilyIndex(graphics_queue_family_);
    one_time_pool_ = GetDevice().createCommandPoolUnique(pool_info);
}

DeviceContext::~DeviceContext()
{
    shader_cache_.reset();
    WaitIdleNoexcept();
    one_time_pool_.reset();
    if (allocator_) vmaDestroyAllocator(allocator_);
    allocator_ = nullptr;
    device_.reset();
    surface_.reset();
    debug_messenger_.reset();
    instance_.reset();
}

void DeviceContext::InitializeShaderCache(
    const std::filesystem::path& source_root,
    const std::filesystem::path& cache_root)
{
    ErrorHandling::Ensure(!shader_cache_, "Shader cache is already initialized");
    shader_cache_ = std::make_unique<ShaderCacheManager>(source_root, cache_root);
}

ShaderCacheManager& DeviceContext::GetShaderCacheManager() const
{
    ErrorHandling::Ensure(shader_cache_ != nullptr, "Shader cache is not initialized");
    return *shader_cache_;
}

ShaderModule DeviceContext::LoadShaderModule(const std::filesystem::path& source_path) const
{
    const auto shader = GetShaderCacheManager().GetOrCompile(source_path);
    ErrorHandling::Ensure(
        shader->interface != nullptr,
        "Shader '{}' has no reflection; use CreateShaderModuleFromSourceUnchecked for legacy GLSL",
        source_path.string());
    vk::UniqueShaderModule module = CreateShaderModule(
        std::string_view(reinterpret_cast<const char*>(shader->spirv->data()), shader->spirv->size() * sizeof(u32)),
        source_path.filename().string());
    return ShaderModule{std::move(module), shader->interface};
}

vk::UniqueShaderModule DeviceContext::CreateShaderModuleFromSourceUnchecked(
    const std::filesystem::path& source_path) const
{
    const auto shader = GetShaderCacheManager().GetOrCompile(source_path);
    return CreateShaderModule(
        std::string_view(reinterpret_cast<const char*>(shader->spirv->data()), shader->spirv->size() * sizeof(u32)),
        source_path.filename().string());
}

void DeviceContext::CreateInstance(const Settings& settings, const Window* presentation_window)
{
    const auto app_info = vk::ApplicationInfo{}
                              .setPApplicationName(settings.app_name.c_str())
                              .setPEngineName("klvk")
                              .setApiVersion(vk::ApiVersion13);

    std::vector<const char*> extensions;
    if (presentation_window)
    {
        extensions = GetRequiredVulkanInstanceExtensions(*presentation_window);
    }

    std::vector<const char*> layers;
    const bool validation = settings.enable_validation && HasLayer("VK_LAYER_KHRONOS_validation");
    if (settings.enable_validation && !validation)
    {
        fmt::print(stderr, "klvk: VK_LAYER_KHRONOS_validation requested but is not available\n");
    }

    auto create_info = vk::InstanceCreateInfo{}.setPApplicationInfo(&app_info);
    const auto messenger_info = MakeDebugMessengerCreateInfo();
    if (validation)
    {
        layers.push_back("VK_LAYER_KHRONOS_validation");
        extensions.push_back(vk::EXTDebugUtilsExtensionName);
        const std::array synchronization_validation{vk::ValidationFeatureEnableEXT::eSynchronizationValidation};
        auto validation_features = vk::ValidationFeaturesEXT{};
        if (settings.enable_synchronization_validation)
        {
            validation_features.setEnabledValidationFeatures(synchronization_validation);
        }
        vk::StructureChain<vk::InstanceCreateInfo, vk::DebugUtilsMessengerCreateInfoEXT, vk::ValidationFeaturesEXT>
            chain{create_info, messenger_info, validation_features};
        chain.get<vk::InstanceCreateInfo>().setPEnabledLayerNames(layers).setPEnabledExtensionNames(extensions);
        instance_ = vk::createInstanceUnique(chain.get<vk::InstanceCreateInfo>());
    }
    else
    {
        create_info.setPEnabledLayerNames(layers).setPEnabledExtensionNames(extensions);
        instance_ = vk::createInstanceUnique(create_info);
    }
    InitializeVulkanDispatcher(instance_.get());

    if (validation)
    {
        debug_messenger_ = instance_->createDebugUtilsMessengerEXTUnique(messenger_info);
    }
}

void DeviceContext::PickPhysicalDevice(const Settings& settings)
{
    const auto devices = instance_->enumeratePhysicalDevices();
    ErrorHandling::Ensure(!devices.empty(), "No Vulkan devices found");

    struct Adapter
    {
        vk::PhysicalDevice device;
        u32 graphics_family;
    };
    std::vector<Adapter> adapters;
    std::vector<rhi::DeviceCapabilities> candidates;
    std::string rejected;
    for (vk::PhysicalDevice device : devices)
    {
        const vk::PhysicalDeviceProperties properties = device.getProperties();
        if (properties.apiVersion < vk::ApiVersion13) continue;
        if (presentation_enabled_ && !HasDeviceExtension(device, vk::KHRSwapchainExtensionName)) continue;

        auto features = device.getFeatures2<
            vk::PhysicalDeviceFeatures2,
            vk::PhysicalDeviceVulkan11Features,
            vk::PhysicalDeviceVulkan13Features>();
        if (!features.get<vk::PhysicalDeviceVulkan11Features>().shaderDrawParameters ||
            !features.get<vk::PhysicalDeviceVulkan13Features>().dynamicRendering ||
            !features.get<vk::PhysicalDeviceVulkan13Features>().synchronization2)
        {
            continue;
        }

        const auto families = device.getQueueFamilyProperties();
        std::optional<u32> graphics_family;
        for (u32 family = 0; family != static_cast<u32>(families.size()); ++family)
        {
            if (!(families[family].queueFlags & vk::QueueFlagBits::eGraphics)) continue;
            if (!presentation_enabled_ || device.getSurfaceSupportKHR(family, surface_.get()))
            {
                graphics_family = family;
                if (families[family].queueFlags & vk::QueueFlagBits::eCompute) break;
            }
        }
        if (!graphics_family) continue;

        auto capabilities = QueryCapabilities(
            device,
            families[*graphics_family].queueFlags,
            features.get<vk::PhysicalDeviceFeatures2>().features);
        if (settings.accept_adapter && !settings.accept_adapter(capabilities))
        {
            if (!rejected.empty()) rejected += ", ";
            rejected += capabilities.name;
            continue;
        }

        adapters.push_back({.device = device, .graphics_family = *graphics_family});
        candidates.push_back(std::move(capabilities));
    }

    const auto ranked = rhi::Rank(candidates, settings.rendering, settings.requirements);
    if (!ranked.empty())
    {
        const auto index = ranked.front();
        capabilities_ = std::move(candidates.at(index));
        resolution_ = rhi::Resolve(capabilities_, settings.rendering, settings.requirements);
        physical_device_ = adapters.at(index).device;
        graphics_queue_family_ = adapters.at(index).graphics_family;
    }
    else if (!candidates.empty())
    {
        throw std::runtime_error(rhi::Resolve(candidates.front(), settings.rendering, settings.requirements).error);
    }

    // Policy rejections are an expected step of automatic backend selection.
    if (!physical_device_ && !rejected.empty())
    {
        throw std::runtime_error(
            "No Vulkan adapter matched the requested graphics configuration. Rejected devices: " + rejected);
    }
    if (presentation_enabled_)
    {
        ErrorHandling::Ensure(
            physical_device_ != nullptr,
            "No Vulkan device with shader draw parameters, 1.3 dynamic rendering, synchronization2, and a "
            "graphics+present queue found");
    }
    else
    {
        ErrorHandling::Ensure(
            physical_device_ != nullptr,
            "No Vulkan device with shader draw parameters, 1.3 dynamic rendering, synchronization2, and a graphics "
            "queue found");
    }

    fmt::print(stderr, "klvk: using device {}\n", physical_device_.getProperties().deviceName.data());
}

void DeviceContext::CreateDevice()
{
    const std::array priorities{1.f};
    const std::array queue_infos{
        vk::DeviceQueueCreateInfo{}.setQueueFamilyIndex(graphics_queue_family_).setQueuePriorities(priorities)};

    auto features2 = vk::PhysicalDeviceFeatures2{}.setFeatures(
        vk::PhysicalDeviceFeatures{}
            .setGeometryShader(IsGeometryShaderEnabled())
            .setTessellationShader(IsTessellationShaderEnabled())
            .setLargePoints(resolution_.Enabled(rhi::Feature::LargePoints))
            .setFillModeNonSolid(IsFillModeNonSolidEnabled()));
    auto features11 = vk::PhysicalDeviceVulkan11Features{}.setShaderDrawParameters(true);
    auto features13 = vk::PhysicalDeviceVulkan13Features{}.setSynchronization2(true).setDynamicRendering(true);
    // Slang emits DemoteToHelperInvocation for fragment shader discard.
    const auto supported =
        physical_device_.getFeatures2<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan13Features>();
    features13.setShaderDemoteToHelperInvocation(
        supported.get<vk::PhysicalDeviceVulkan13Features>().shaderDemoteToHelperInvocation);

    std::vector<const char*> extensions;
    if (presentation_enabled_) extensions.push_back(vk::KHRSwapchainExtensionName);
    if (HasDeviceExtension(physical_device_, vk::KHRDynamicRenderingExtensionName))
    {
        extensions.push_back(vk::KHRDynamicRenderingExtensionName);
    }
    if (HasDeviceExtension(physical_device_, vk::KHRExternalMemoryFdExtensionName))
    {
        extensions.push_back(vk::KHRExternalMemoryFdExtensionName);
        external_memory_fd_enabled_ = true;
    }

    auto create_info = vk::DeviceCreateInfo{}.setQueueCreateInfos(queue_infos).setPEnabledExtensionNames(extensions);
    vk::StructureChain<
        vk::DeviceCreateInfo,
        vk::PhysicalDeviceFeatures2,
        vk::PhysicalDeviceVulkan11Features,
        vk::PhysicalDeviceVulkan13Features>
        chain{create_info, features2, features11, features13};

    device_ = physical_device_.createDeviceUnique(chain.get<vk::DeviceCreateInfo>());
    InitializeVulkanDispatcher(device_.get());
    graphics_queue_ = device_->getQueue(graphics_queue_family_, 0);
}

void DeviceContext::CreateAllocator()
{
    VmaVulkanFunctions functions{};
    functions.vkGetInstanceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr;
    functions.vkGetDeviceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo create_info{};
    create_info.physicalDevice = static_cast<VkPhysicalDevice>(physical_device_);
    create_info.device = static_cast<VkDevice>(device_.get());
    create_info.pVulkanFunctions = &functions;
    create_info.instance = static_cast<VkInstance>(instance_.get());
    create_info.vulkanApiVersion = vk::ApiVersion13;
    VulkanCheck(static_cast<vk::Result>(vmaCreateAllocator(&create_info, &allocator_)));
}

void DeviceContext::WaitIdle() const
{
    GetDevice().waitIdle();
}

void DeviceContext::WaitIdleNoexcept() const noexcept
{
    if (device_) (void)VULKAN_HPP_DEFAULT_DISPATCHER.vkDeviceWaitIdle(static_cast<VkDevice>(GetDevice()));
}

vk::CommandBuffer DeviceContext::BeginOneTimeCommands() const
{
    const auto allocate_info = vk::CommandBufferAllocateInfo{}
                                   .setCommandPool(one_time_pool_.get())
                                   .setLevel(vk::CommandBufferLevel::ePrimary)
                                   .setCommandBufferCount(1);
    const auto command_buffers = GetDevice().allocateCommandBuffers(allocate_info);
    const vk::CommandBuffer command_buffer = command_buffers.front();

    const auto begin_info = vk::CommandBufferBeginInfo{}.setFlags(vk::CommandBufferUsageFlagBits::eOneTimeSubmit);
    command_buffer.begin(begin_info);
    return command_buffer;
}

void DeviceContext::EndOneTimeCommands(vk::CommandBuffer command_buffer) const
{
    command_buffer.end();

    const std::array command_buffer_infos{vk::CommandBufferSubmitInfo{}.setCommandBuffer(command_buffer)};
    const std::array submit_infos{vk::SubmitInfo2{}.setCommandBufferInfos(command_buffer_infos)};
    graphics_queue_.submit2(submit_infos);
    graphics_queue_.waitIdle();
    const std::array command_buffers{command_buffer};
    GetDevice().freeCommandBuffers(one_time_pool_.get(), command_buffers);
}

vk::UniqueShaderModule DeviceContext::CreateShaderModule(std::string_view spirv_bytes, std::string_view debug_name)
    const
{
    ErrorHandling::Ensure(
        spirv_bytes.size() % sizeof(u32) == 0 && !spirv_bytes.empty(),
        "Shader '{}': SPIR-V size {} is not a multiple of 4",
        debug_name,
        spirv_bytes.size());

    const auto create_info = vk::ShaderModuleCreateInfo{}
                                 .setCodeSize(spirv_bytes.size())
                                 .setPCode(reinterpret_cast<const u32*>(spirv_bytes.data()));  // NOLINT
    return GetDevice().createShaderModuleUnique(create_info);
}

}  // namespace klvk
