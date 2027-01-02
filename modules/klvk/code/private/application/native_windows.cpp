#include "native_windows.hpp"

#include <algorithm>
#include <chrono>
#include <thread>

#include "klvk/kiki/renderer.hpp"
#include "platform/glfw/glfw_state.hpp"
#if KLVK_ENABLE_VULKAN
#include "graphics/vulkan/glfw_surface.hpp"
#include "klvk/rhi/vulkan.hpp"
#include "klvk/vulkan/device_context.hpp"
#endif

namespace klvk
{
NativeWindows::NativeWindows(Application& app) : app_(app)
{
    views_.emplace_back().window = &app.GetWindow();
}

Window& NativeWindows::Open(std::string_view title, edt::Vec2<u32> size)
{
    if (!size.Min() || size.Max() > static_cast<u32>(std::numeric_limits<int>::max()))
    {
        throw std::invalid_argument("Invalid window dimensions");
    }
    View view;
    view.secondary = std::unique_ptr<Window>(new Window(app_, size.x(), size.y(), Window::Backend::Secondary));
    auto& window = *view.secondary;
    view.window = &window;
    window.SetTitle(std::string(title).c_str());
    auto& ui = window.GetUi();
    ui.SetFont(app_.GetUiRenderer());
    ui.SetDefaultStyle(app_.GetUi().DefaultStyle());
    GlfwState::ConnectClipboard(window);
#if KLVK_ENABLE_OPENGL
    if (app_.IsOpenGL())
    {
        view.shared = std::make_unique<gl::Context>(window);
        view.gl = view.shared.get();
    }
#endif
#if KLVK_ENABLE_VULKAN
    if (!app_.IsOpenGL())
    {
        auto& device = app_.Vulkan().GetDeviceContext();
        view.surface = CreateVulkanSurface(window, device.GetInstance());
        if (!device.GetPhysicalDevice().getSurfaceSupportKHR(device.GetGraphicsQueueFamily(), view.surface.get()))
        {
            throw std::runtime_error("The graphics queue cannot present this surface");
        }
        view.owned = std::make_unique<Swapchain>(device, view.surface.get(), window.GetFramebufferSize());
        view.chain = view.owned.get();
        if (view.chain->GetFormat() != app_.Vulkan().GetSwapchainFormat())
        {
            throw std::runtime_error("Incompatible secondary surface format");
        }
        view.Initialize(device);
    }
#endif
    views_.push_back(std::move(view));
    return window;
}

void NativeWindows::Close(Window& window)
{
    const auto it = std::ranges::find(views_, &window, &View::window);
    if (it == views_.end() || !it->secondary) throw std::invalid_argument("Not a secondary window");
#if KLVK_ENABLE_VULKAN
    if (!app_.IsOpenGL()) app_.Vulkan().GetDeviceContext().WaitIdle();
#endif
    views_.erase(it);
}

edt::Vec2<u32> NativeWindows::Begin()
{
    edt::Vec2<u32> primary{};
    bool any = false;
    for (auto& view : views_)
    {
        auto& window = *view.window;
        auto size = window.GetFramebufferSize();
        window.drawable_ = !window.Minimized() && size.Min() > 0;
        // Keep layout and input live even if no swapchain image is free this frame.
        view.ready = window.drawable_ && !window.WaitingForFrame();
#if KLVK_ENABLE_VULKAN
        if (view.ready && view.chain)
        {
            view.ready = view.Acquire(app_.Vulkan().GetDeviceContext(), app_.GetFrameInFlightIndex(), size);
            const auto extent = view.chain->GetExtent();
            size = {extent.width, extent.height};
        }
#endif
        any |= view.ready;
        if (window.drawable_) GlfwState::UpdateScale(window);
        if (!view.secondary)
        {
            primary = size;
        }
        else if (window.drawable_)
        {
            window.GetUi().BeginFrame(size.Cast<float>(), app_.GetLastFrameDurationSeconds());
        }
    }
    if (!any) std::this_thread::sleep_for(std::chrono::milliseconds(8));
    return primary;
}

void NativeWindows::Present(edt::Vec4f clear)
{
    auto& renderer = app_.GetUiRenderer();
    for (auto& view : views_)
    {
        if (!view.window->Drawable()) continue;
        auto& ui = view.window->GetUi();
        const auto& drawings = ui.EndFrame();
        if (!view.ready) continue;
        renderer.Upload(drawings, ui.Size());
#if KLVK_ENABLE_OPENGL
        if (view.gl)
        {
            view.gl->BeginFrame(ui.Size().Cast<u32>(), clear);
            renderer.Render();
            view.window->RequestFrame();
            view.gl->EndFrame();
        }
#endif
#if KLVK_ENABLE_VULKAN
        if (view.chain) view.Record(app_.Vulkan().GetCurrentCommandBuffer(), renderer, clear);
#endif
    }
}

#if KLVK_ENABLE_OPENGL
void NativeWindows::Attach(gl::Context& context)
{
    views_.front().gl = &context;
}
#endif

#if KLVK_ENABLE_VULKAN
void NativeWindows::Attach(Swapchain& chain)
{
    auto& view = views_.front();
    view.chain = &chain;
    view.Initialize(app_.Vulkan().GetDeviceContext());
}

void NativeWindows::View::Initialize(DeviceContext& device)
{
    auto semaphore = [&]
    {
        return device.GetDevice().createSemaphoreUnique(vk::SemaphoreCreateInfo{});
    };
    for (auto& entry : available) entry = semaphore();
    finished.resize(chain->GetImageCount());
    for (auto& done : finished) done = semaphore();
}

bool NativeWindows::View::Acquire(DeviceContext& device, size_t slot, edt::Vec2<u32> size)
{
    const auto extent = chain->GetExtent();
    if (outdated || extent.width != size.x() || extent.height != size.y())
    {
        auto format = chain->GetFormat();
        chain->Recreate(size);
        if (chain->GetFormat() != format) throw std::runtime_error("Surface format changed during resize");
        Initialize(device);
        outdated = false;
    }
    const auto result = device.GetDevice().acquireNextImageKHR(chain->GetHandle(), 0, available.at(slot).get());
    switch (result.result)
    {
    case vk::Result::eNotReady:
    case vk::Result::eTimeout:
        return false;
    case vk::Result::eErrorOutOfDateKHR:
        outdated = true;
        return false;
    case vk::Result::eSuboptimalKHR:
        outdated = true;
        break;
    default:
        VulkanCheck(result.result);
    }
    index = result.value;
    return true;
}

void NativeWindows::View::Record(vk::CommandBuffer command, KikiRenderer& renderer, edt::Vec4f clear)
{
    const auto color = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
    const auto write = vk::AccessFlagBits2::eColorAttachmentWrite;
    const auto layout = vk::ImageLayout::eColorAttachmentOptimal;
    auto barrier = vk::ImageMemoryBarrier2{}
                       .setImage(chain->GetImage(index))
                       .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
                       .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
                       .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1})
                       .setSrcStageMask(color)
                       .setDstStageMask(color)
                       .setDstAccessMask(write)
                       .setOldLayout(vk::ImageLayout::eUndefined)
                       .setNewLayout(layout);
    command.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
    const auto attachment =
        vk::RenderingAttachmentInfo{}
            .setImageView(chain->GetImageView(index))
            .setImageLayout(layout)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(vk::AttachmentStoreOp::eStore)
            .setClearValue(vk::ClearValue{vk::ClearColorValue{std::array{clear.x(), clear.y(), clear.z(), clear.w()}}});
    command.beginRendering(
        vk::RenderingInfo{}
            .setRenderArea({{0, 0}, chain->GetExtent()})
            .setLayerCount(1)
            .setColorAttachments(attachment));
    renderer.Render();
    command.endRendering();
    barrier.setOldLayout(layout)
        .setNewLayout(vk::ImageLayout::ePresentSrcKHR)
        .setSrcAccessMask(write)
        .setDstStageMask(vk::PipelineStageFlagBits2::eNone)
        .setDstAccessMask({});
    command.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
}

void NativeWindows::Submit(vk::Fence fence)
{
    auto& device = app_.Vulkan().GetDeviceContext();
    auto queue = device.GetGraphicsQueue();
    auto command = app_.Vulkan().GetCurrentCommandBuffer();
    command.end();
    // One submission owns the shared passes and every acquired image. The
    // frame fence protects all acquisition semaphores in this slot. Presentation
    // semaphores belong to individual images until they are acquired again.
    std::vector<vk::SemaphoreSubmitInfo> waits, signals;
    for (const auto& view : views_)
    {
        if (!view.ready) continue;
        waits.push_back(
            vk::SemaphoreSubmitInfo{}
                .setSemaphore(view.available[app_.GetFrameInFlightIndex()].get())
                .setStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput));
        signals.push_back(
            vk::SemaphoreSubmitInfo{}
                .setSemaphore(view.finished[view.index].get())
                .setStageMask(vk::PipelineStageFlagBits2::eAllCommands));
    }
    const auto buffer = vk::CommandBufferSubmitInfo{}.setCommandBuffer(command);
    const auto submit =
        vk::SubmitInfo2{}.setWaitSemaphoreInfos(waits).setCommandBufferInfos(buffer).setSignalSemaphoreInfos(signals);
    device.GetDevice().resetFences(fence);
    queue.submit2(submit, fence);
    for (auto& view : views_)
    {
        if (!view.ready) continue;
        const auto chain = view.chain->GetHandle();
        const auto done = view.finished[view.index].get();
        view.window->RequestFrame();
        const auto result = queue.presentKHR(
            vk::PresentInfoKHR{}.setWaitSemaphores(done).setSwapchains(chain).setPImageIndices(&view.index));
        if (result == vk::Result::eErrorOutOfDateKHR || result == vk::Result::eSuboptimalKHR)
        {
            if (result == vk::Result::eErrorOutOfDateKHR) view.window->CancelFrame();
            view.outdated = true;
        }
        else
        {
            VulkanCheck(result);
        }
    }
}
#endif
}  // namespace klvk
