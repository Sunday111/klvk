#include "klvk/rhi/compute.hpp"

#include <algorithm>
#include <stdexcept>

#include "klvk/application.hpp"
#include "klvk/integral_aliases.hpp"
#if KLVK_ENABLE_OPENGL
#include "klvk/opengl/shader.hpp"
#endif
#if KLVK_ENABLE_VULKAN
#include "klvk/rhi/vulkan.hpp"
#include "klvk/shader/shader_module.hpp"
#include "klvk/vulkan/descriptor_sets.hpp"
#include "klvk/vulkan/device_context.hpp"
#include "klvk/vulkan/pipeline_layout.hpp"
#endif
#include "native.hpp"

namespace klvk::rhi
{
struct ComputePipeline::State
{
    Application& owner;
    NativeBuffer storage;
    u32 bytes;
#if KLVK_ENABLE_OPENGL
    GLuint program{}, uniform{};
#endif
#if KLVK_ENABLE_VULKAN
    DescriptorSets descriptors;
    PipelineLayout layout;
    vk::UniquePipeline pipeline;
#endif

    State(Graphics& graphics, const Buffer& buffer, u32 size)
        : owner(graphics.GetApplication()),
          storage(NativeBuffer::Storage(graphics, buffer)),
          bytes(size)
    {
    }

#if KLVK_ENABLE_OPENGL
    ~State()
    {
        if (uniform) gl::DeleteBuffers(1, &uniform);
        if (program) gl::DeleteProgram(program);
    }
#endif

#if KLVK_ENABLE_VULKAN
    void BuildVulkan(const std::filesystem::path& shader, size_t size)
    {
        auto& device = owner.Vulkan().GetDeviceContext();
        constexpr auto compute = vk::ShaderStageFlagBits::eCompute;
        descriptors = DescriptorSets::Builder(device).Binding(0, vk::DescriptorType::eStorageBuffer, compute).Build();
        descriptors.WriteBuffer(0, 0, storage.handle, size);
        const auto view = descriptors.GetLayoutView();
        const vk::PushConstantRange range{compute, 0, bytes};
        layout = PipelineLayout(device, {&view, 1}, {&range, bytes ? 1u : 0u});
        const auto module = device.LoadShaderModule(shader);
        const ShaderStages stages{compute, module};
        (void)layout.Validate(stages);
        const auto info =
            vk::ComputePipelineCreateInfo{}.setStage(stages.GetCreateInfos().front()).setLayout(layout.GetHandle());
        auto outcome = device.GetDevice().createComputePipelinesUnique(nullptr, std::array{info});
        VulkanCheck(outcome.result);
        pipeline = std::move(outcome.value.front());
    }

    void DispatchVulkan(std::array<u32, 3> groups, const std::byte* data) const
    {
        const auto cmd = owner.Vulkan().GetCurrentCommandBuffer();
        using P = vk::PipelineStageFlagBits2;
        using A = vk::AccessFlagBits2;
        auto barrier = vk::BufferMemoryBarrier2{}
                           .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
                           .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
                           .setBuffer(storage.handle)
                           .setSize(vk::WholeSize)
                           .setSrcStageMask(P::eVertexAttributeInput)
                           .setSrcAccessMask(A::eVertexAttributeRead)
                           .setDstStageMask(P::eComputeShader)
                           .setDstAccessMask(A::eShaderStorageRead | A::eShaderStorageWrite);
        cmd.pipelineBarrier2(vk::DependencyInfo{}.setBufferMemoryBarriers(barrier));
        constexpr auto point = vk::PipelineBindPoint::eCompute;
        cmd.bindPipeline(point, pipeline.get());
        cmd.bindDescriptorSets(point, layout.GetHandle(), 0, std::array{descriptors.Get(0)}, {});
        if (bytes) cmd.pushConstants(layout.GetHandle(), vk::ShaderStageFlagBits::eCompute, 0, bytes, data);
        cmd.dispatch(groups[0], groups[1], groups[2]);
        barrier.setSrcStageMask(P::eComputeShader)
            .setSrcAccessMask(A::eShaderStorageWrite)
            .setDstStageMask(P::eComputeShader | P::eVertexAttributeInput)
            .setDstAccessMask(A::eShaderStorageRead | A::eShaderStorageWrite | A::eVertexAttributeRead);
        cmd.pipelineBarrier2(vk::DependencyInfo{}.setBufferMemoryBarriers(barrier));
    }
#endif
};

ComputePipeline::ComputePipeline(
    Graphics& graphics,
    const std::filesystem::path& shader,
    const Buffer& storage,
    u32 bytes)
    : state_(std::make_shared<State>(graphics, storage, bytes))
{
    if (bytes % 4 || bytes > 128)
    {
        throw std::invalid_argument("Compute constants must be 4-byte aligned and at most 128 bytes");
    }
#if KLVK_ENABLE_OPENGL
    if (state_->owner.IsOpenGL())
    {
        state_->program = gl::BuildProgram(std::array{gl::ShaderStage{.stage = GL_COMPUTE_SHADER, .path = shader}});
        if (bytes) gl::CreateBuffers(1, &state_->uniform);
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    state_->BuildVulkan(shader, storage.Size());
#endif
}

void ComputePipeline::Dispatch(Graphics& graphics, std::array<u32, 3> groups, std::span<const std::byte> constants)
    const
{
    auto& owner = graphics.GetApplication();
    if (!state_ || &owner != &state_->owner || constants.size() != state_->bytes)
    {
        throw std::invalid_argument("Invalid compute pipeline or constants");
    }
    const auto& limits = owner.GetCapabilities().limits.max_dispatch;
    for (size_t i = 0; i < groups.size(); ++i)
    {
        if (!groups[i] || groups[i] > limits[i]) throw std::out_of_range("Invalid compute dispatch dimensions");
    }
#if KLVK_ENABLE_OPENGL
    if (owner.IsOpenGL())
    {
        gl::UseProgram(state_->program);
        gl::BindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, state_->storage.name);
        if (state_->bytes)
        {
            std::array<std::byte, 128> padded{};
            std::ranges::copy(constants, padded.begin());
            gl::NamedBufferData(state_->uniform, (state_->bytes + 15u) & ~15u, padded.data(), GL_STREAM_DRAW);
            gl::BindBufferBase(GL_UNIFORM_BUFFER, 7, state_->uniform);
        }
        gl::DispatchCompute(groups[0], groups[1], groups[2]);
        gl::MemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
        return;
    }
#endif
#if KLVK_ENABLE_VULKAN
    owner.RetainForFrame(state_);
    state_->DispatchVulkan(groups, constants.data());
#endif
}
}  // namespace klvk::rhi
