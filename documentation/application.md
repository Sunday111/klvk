# Application Model

`klvk::Application` owns the long-lived runtime state and presents one stable place for application code to configure
the window, create GPU resources, record a frame, and access input, events, timers, and diagnostics.

## Lifecycle

Override only the stages an application needs and call the corresponding base implementation:

| Stage | Purpose |
| --- | --- |
| `Initialize` | Create the window backend, graphics device, render target, frame resources, shader cache and Kiki context before application resources. |
| `PreTick` | Begin the frame and prepare the display target. |
| `BeforeSwapchainRender` | Record work immediately before the presentation target pass. Useful for transfers or offscreen passes. |
| `Tick` | Update [Kiki widgets](kiki.md) and record application drawing commands inside the active presentation pass. |
| `PostTick` | Finish UI and frame recording. |
| `MainLoop` | Drive frames until `WantsToClose`; rarely overridden. |

`RunWithArguments(argc, argv)` accepts [klvk commands](diagnostics.md) and rejects unhandled application arguments.
Help and validation run before graphics initialization. A derived `Run` can customize startup, but most applications
only override `Initialize` and `Tick`.

## Multiple native windows

For an interactive application that displays Kiki panels and shared render targets, call
`OpenWindow("Preview", {640, 360})` after base initialisation or in `BetweenFrames()`. Check
`CanOpenWindows()` first. Offscreen and hidden runs, input recording, replay and capture
use the single-window path. Creation returns a reference owned by the application and
throws on failure. Existing windows remain usable.

The first successful open selects multi-window presentation for the rest of the run.
Use `BetweenFrames()` to check each secondary's `ShouldClose()` and either call
`CancelClose()` or pass it to `CloseWindow()`. Discard references and event subscriptions
before closing a window. The primary still controls application exit.

In `BeforeSwapchainRender()`, gather layout and input from each drawable window, update
the shared model once, then render any shared textures. Use `window.GetUi()` for that
window's Kiki context, `ui.Size()` for its current framebuffer extent and
`window.GetEventManager()` to subscribe to events from that window only. Application
accessors still refer to the primary. A single `GetUiRenderer()` owns texture IDs for
all windows. Keep registrations alive until every view has finished with the image.

When a window is minimised or has zero area, `Drawable()` is false. Skip its UI and
skip shared rendering if all windows are unavailable. Continue the shared update.
Temporary swapchain unavailability skips presentation while keeping input live.
Wayland builds link the system Wayland client library. A compositor that stops
issuing surface frame callbacks for 250 ms marks that view idle until the next callback.
This also covers obscured surfaces when the compositor pauses them. Vulkan waits for
the device during swapchain replacement or window destruction to retire resources safely.
Timers and `Tick()` run once per loop. In this mode `Tick()` has no active display
pass. klvk composites the Kiki draw lists in `PostTick()`.

## Application arguments

Register application options with a function that takes a `clip::Command&`. klvk adds its own namespace
and parses both groups once. Bare `--help` lists both groups, while `--klvk --help` lists engine commands.

```cpp
void ConfigureOptions(clip::Command& app)
{
    app.Option("--preset", "FILE", "Load a simulation preset.");
}
```

In the entry point, include `<klvk/run_config.hpp>` and read the parsed application options before startup.

```cpp
auto args = klvk::ParseRunArguments(argc, argv, ConfigureOptions);
if (args.help.empty())
{
    if (auto preset = args.application_arguments.Get("--preset")) app.SetPreset(*preset);
}
app.RunWithArguments(std::move(args));
```

Here the application supplies `SetPreset`. The resolved `args.config` is an optional `klvk::RunConfig`.
During initialization, `GetRunApplicationConfig()` exposes its application JSON object and `GetRunExitFrame()`
returns the optional frame limit. To read or serialize a configuration independently, use
`klvk::LoadRunConfig(path, executable_directory)` and `klvk::RunConfigToJson(config)`.

## Recording a frame

During the interval from `PreTick` through `PostTick`:

- `Vulkan().GetCurrentCommandBuffer()` returns the primary command buffer currently being recorded.
- `GetFrameInFlightIndex()` selects the current copy of per-frame resources.
- `Tick` runs inside a dynamic-rendering pass targeting the current presentation image.
- The viewport and scissor cover the current framebuffer unless application code changes them.

klvk permits two CPU-recorded frames in flight (`Application::kFramesInFlight`). Dynamic uniform or staging data that
can still be consumed by the GPU therefore needs one copy per frame-in-flight slot. Persistent scene resources do not.

Use `BeforeSwapchainRender` for commands that cannot execute inside the presentation pass—for example, rendering to an
offscreen target, image transitions, or texture uploads. End any custom pass before returning so klvk can begin its own
pass.

## Window and presentation

`GetWindow()` exposes framebuffer size, aspect ratio, cursor position, title, and resize control. klvk converts native
cursor positions into framebuffer pixels, so `GetSize`, resize events, and pointer coordinates share one space even on
scaled displays. `GetFramebufferSize` reads that size directly from the platform when a resize event may not yet have
arrived.

Interactive runs create a GLFW window and swapchain. Diagnostic runs can instead choose a hidden window or a fully
offscreen render target. Application code uses the same `Window` and frame APIs in all three modes.

Presentation behavior is configured with:

- `SetSwapchainPresentMode` for low-latency or synchronized presentation preferences.
- `SetTargetFramerate` for optional CPU frame pacing.
- `WantsToClose` and `OnApplicationQuitRequested` events for termination.

## Frame state

The application reports time relative to startup:

- `GetTimeSeconds()` is the current logical time.
- `GetCurrentFrameStartTime()` is the logical start of the active frame.
- `GetLastFrameDurationSeconds()` and `GetFramerate()` report recent frame behavior.

These floating-point accessors are convenient for animation. Use exact `TimerDuration` values and diagnostic
nanoseconds when a deadline must round-trip precisely.

`SetClearColor` controls the presentation color clear. Depth and stencil attachment use is opt-in through
`SetDepthBufferEnabled` and `SetStencilBufferEnabled`; see [depth and stencil](rendering.md#depth-and-stencil).

## Runtime paths

`GetExecutableDir()` is independent of the process working directory. By default:

- `GetContentDir()` returns `<executable-dir>/content`.
- `GetShaderDir()` returns `<content-dir>/shaders`.
- the persistent shader cache is a sibling named `shader_cache` beside `content`.

Override the content or shader accessor when an embedding application uses another asset layout. Prefer these APIs to
constructing paths from the current working directory.

## Device access

Use `GetCapabilities()` for driver support and `GetResolution()` for permitted features. Include
`<klvk/rhi/vulkan.hpp>` only for native Vulkan work. Require that backend through
`GetGraphicsRequirements()` before calling `Vulkan()`.

`Vulkan().GetDeviceContext()` exposes the Vulkan instance, physical and logical devices, graphics queue, queue family, and VMA
allocator. It also owns shader compilation and one-time command submission. `Vulkan().GetSwapchainFormat()` returns the current
presentation color format, including the fixed offscreen format in offscreen mode; `Vulkan().GetDepthFormat()` returns the
chosen depth-stencil format.

Application code owns every resource it creates and must keep it alive for as long as submitted commands can use it.
Member declaration order is useful here: derived members are destroyed before the base tears down the device.

## File dialogs and deterministic runs

Use `Application::OpenFileDialog` and `SaveFileDialog` instead of constructing `FileDialog` directly. Ordinary runs
show the platform dialog, input recordings preserve the answer, and diagnostic replays return the recorded answer
without opening a native UI. This keeps workflows that load or save data replayable.
