# Rendering and Resources

## Building a subset of the backends

Both APIs are enabled by default. To ship an OpenGL-only application, add this top-level setting to the consuming project's `yae_project.json` and run `yae configure` again.

```json
"build_options": {
    "KLVK_ENABLE_VULKAN": false
}
```

For Vulkan alone set `KLVK_ENABLE_OPENGL` to `false` instead. Disabling both is an error. A project setting takes precedence over the CMake cache. Disabling Vulkan here also skips fetching Vulkan-Headers, Vulkan-Hpp and VulkanMemoryAllocator. Vulkan-only tests are omitted.

For local experiments, leave the project defaults in place and use separate CMake caches.

```sh
yae configure --build_dir build-gl -- -DKLVK_ENABLE_VULKAN=OFF
yae build --build_dir build-gl klvk_minimal_quad_example
build-gl/bin/klvk_minimal_quad_example --klvk graphics --json

yae configure --build_dir build-vk -- -DKLVK_ENABLE_OPENGL=OFF
yae build --build_dir build-vk klvk_minimal_quad_example
```

The CMake switch omits the backend from the build. YAE may already have fetched its dependencies by then. Set the switch back to `ON` to restore it in that directory. The public target exports both switches as numeric definitions for native extensions. Use `klvk::rhi::IsBackendBuilt` from `<klvk/rhi/backends.hpp>` to query a concrete API before probing a driver.

## Choosing a backend

Automatic startup tries hardware Vulkan, hardware OpenGL,
software Vulkan and software OpenGL, in that order, skipping omitted APIs. An explicit API selection has no fallback.
A failure after the application starts creating resources ends the run. There is no live backend switch.

```sh
yae run klvk_minimal_quad_example -- --klvk graphics --json
yae run klvk_minimal_quad_example -- --klvk run --api opengl
yae run klvk_minimal_quad_example -- --klvk run --api vulkan --features wireframe=disabled
```

A standalone application can ship `content/rendering/<executable-stem>.json`. Applications can supply a project-specific file through `RunArguments::rendering_path`.

```json
{"version": 1, "backend": "auto", "features": {"depth": "required", "wireframe": "disabled"}}
```

A saved run's rendering block supersedes the project file. `--safe-graphics` ignores both.
Explicit command options apply last. Application requirements always apply. Use
`GetGraphicsRequirements()` for hard constraints such as a CUDA application's Vulkan requirement.
For optional work check `GetResolution().Enabled(feature)` before allocating resources.
`GetCapabilities()` also reports physical support, limits and format use. The standalone
`klvk_rhi` policy module handles settings, resolution and reports without either driver.

## Drawing

Include `<klvk/rhi/graphics.hpp>` and keep a `klvk::rhi::Graphics gpu_{*this};` in the application.
Create pipelines and textures after base initialization. Bind a pipeline before its inputs.
See [minimal quad](../examples/minimal_quad/code/private/minimal_quad_example.cpp) for constants
and [two textures](../examples/two_textures/code/private/two_textures_example.cpp) for sampled inputs.

- Use display pipelines in `Tick`. Enable the corresponding depth and stencil attachments before
  pipeline creation and keep the attachment configuration stable.
- For offscreen passes, use `CreateTarget`, `BeginTarget` and `EndTarget` in
  `BeforeSwapchainRender`. Match the pipeline target format to the texture.
  `RenderTarget` pairs the two calls even when drawing throws. Select `Target::RGBA8Depth`
  for a fresh pass with cleared depth. A preserving pass on an initialised target loads
  colour only and uses `Target::RGBA8` pipelines. Upload Kiki commands with
  `UploadTarget(commands, destination)` outside the pass and call `Render` as the final draw inside it.
  Register the finished texture once and retain its registration through the last UI upload.
- Request `CaptureTarget` after the pass for top-down RGBA8 pixels and the one-based frame
  number. The callback runs on the application thread when the frame slot is recycled or
  at normal shutdown. Keep callback data alive until delivery. Run
  `python3 diagnostics/target_test.py ../../build/bin/klvk_render_to_texture_example`
  from the package directory after building the example to compare both backends.
  Set `application.show_targets` to `true` in a run configuration to display the two
  targets without readback. The diagnostic test additionally supplies
  `application.target_directory` to save the raw target images.
- Use `rhi::VertexStream` for frequently rewritten vertices. Resource retention protects object
  lifetime, not the contents of a buffer rewritten while an earlier draw still needs them.
- `rhi::ComputePipeline` accepts a writable storage/vertex buffer at binding zero. Dispatch before
  the display pass. See the [particle example](../examples/compute_shader).
- Capture coordinates start at the upper left. OpenGL readback is synchronous. Vulkan transfers
  use the frame fences. Raster edges, filtering and floating-point results can differ between drivers.

## Vulkan extension

Include `<klvk/rhi/vulkan.hpp>` for the native device and command buffer. The following
sections describe lower-level facilities used by the Vulkan backend.

## Native Vulkan graphics pipelines

`GraphicsPipelineBuilder` starts with practical dynamic-rendering defaults: triangle-list topology, filled polygons,
no culling, blending, depth, or stencil, dynamic viewport and scissor, and one presentation-format color attachment.
Configure only the differences and call `Build`:

```cpp
pipeline_ = klvk::GraphicsPipelineBuilder(*this)
                .Layout(pipeline_layout_)
                .VertexShaderFile(GetShaderDir() / "scene/scene.vert.slang")
                .FragmentShaderFile(GetShaderDir() / "scene/scene.frag.slang")
                .VertexBinding(0, sizeof(Vertex), vk::VertexInputRate::eVertex)
                .VertexAttribute(0, 0, vk::Format::eR32G32Sfloat, offsetof(Vertex, position))
                .AlphaBlend()
                .Build();
```

The application constructor supplies presentation and depth formats. Construct the builder from `DeviceContext`
instead when building for a custom target, then specify `ColorFormat`, `DepthFormat`, or `StencilFormat` as needed.

Shader-file helpers load reflected stages through the device cache. `Stages` accepts externally owned reflected stages;
`UncheckedStages` and `UncheckedLayout` are explicit escape hatches for raw Vulkan structures that cannot be validated.

## Pipeline layouts and descriptor sets

`DescriptorSets::Builder` creates one descriptor set layout, its pool, and any number of identical sets. One set is
enough for immutable resources; use `Application::kFramesInFlight` sets when each points at frame-local buffers.

```cpp
descriptors_ = klvk::DescriptorSets::Builder(Vulkan().GetDeviceContext())
                   .Binding(0, vk::DescriptorType::eUniformBuffer, vk::ShaderStageFlagBits::eVertex)
                   .Binding(1, vk::DescriptorType::eCombinedImageSampler, vk::ShaderStageFlagBits::eFragment)
                   .Build(klvk::Application::kFramesInFlight);

const auto layout_view = descriptors_.GetLayoutView();
pipeline_layout_ = klvk::PipelineLayout(Vulkan().GetDeviceContext(), std::span{&layout_view, 1});
```

`WriteBuffer` and `WriteImage` update bindings using the type declared by the builder. Image arrays select their slot
with `array_element`. `PipelineLayout::Validate`, pipeline creation with reflected stages, and
`DescriptorSets::ValidateAgainst` catch mismatched descriptor types, stage visibility, array sizes, push constants,
and shader interfaces before the driver sees an invalid combination.

Push constants are passed as ordinary `vk::PushConstantRange` values when constructing `PipelineLayout` and are
recorded with `vk::CommandBuffer::pushConstants`.

## Buffers

`GpuBuffer` owns a `vk::Buffer` and its VMA allocation. Choose access according to the data flow:

| Host access | Use |
| --- | --- |
| `None` | Device-local data populated by GPU operations. |
| `SequentialWrite` | Persistently mapped data written in order, such as per-frame uniforms or staging. |
| `Random` | Persistently mapped data requiring arbitrary host reads or writes. |

`Write` and `Read` validate the range and operate on host-visible storage. They do not insert Vulkan synchronization;
the caller still controls when the GPU may read or write the buffer. Keep dynamic buffers per frame in flight or wait
for the relevant fence before overwriting them.

## Textures

`Texture` owns a sampled 2D image, VMA allocation, image view, and sampler. Factory functions create single-channel
`R8`, linear four-channel `RGBA8`, encoded-image, or initially empty `R8` textures. The [image decoder](image-decoding.md) reads PNG, JPEG and binary PPM.
Texture creation requests RGBA8 and returns null on decoding failure.

`RecordRegionUpdates` batches rectangular writes from a staging buffer under one transition pair. It is safe only when
the updated regions are not still sampled by unfinished frames. Append-only allocation, as used by `GlyphAtlas`, meets
that condition; overwriting a live region requires explicit cross-frame synchronization.

## Custom render targets

`RenderTarget` is the image/view interface used by the application pass. `Swapchain` implements it for presentation,
and `OffscreenRenderTarget` implements it with ordinary VMA-backed images. The latter uses
`vk::Format::eR8G8B8A8Unorm` and is the basis of headless diagnostic rendering.

Examples that render into their own texture create the image and attachments, begin a separate dynamic-rendering pass
before the application pass, transition the result for sampling, and then draw it to the presentation target. See
[`render_to_texture`](../examples/render_to_texture/code/private/render_to_texture_example.cpp) for a single pass and
[`post_processing`](../examples/post_processing/code/private/post_processing_example.cpp) for a multi-pass chain.

## Depth and stencil

The render target chooses an optimally tiled depth-stencil format supported by the device, preferring
`D32_SFLOAT_S8_UINT`, then `D24_UNORM_S8_UINT`, then depth-only `D32_SFLOAT`. `GetDepthFormat` reports that choice;
helpers in `klvk/vulkan/depth_stencil_format.hpp` report whether it has stencil and which image aspects it uses.

Depth and stencil are enabled independently:

- `Application::SetDepthBufferEnabled` attaches and clears depth.
- `GraphicsPipelineBuilder::DepthTest` enables depth testing and writing.
- `Application::SetStencilBufferEnabled` attaches and clears stencil without enabling depth.
- `GraphicsPipelineBuilder::StencilTest` configures front and back operations.
- `DynamicStencilMasks` makes compare mask, write mask, and reference command-buffer state.
- `ColorWriteMask({})` creates a pass that changes stencil without changing color.

The [`stencil`](../examples/stencil/code/private/stencil_example.cpp) example implements non-zero and even-odd fills
with stencil-then-cover passes.

## Higher-level renderers

Construct `InstancedSpriteRenderer2d` with a `rhi::Graphics&` for solid quads, or supply dimensions and
an R8 coverage mask. Add instances with `Add`, then call `Render` with the world-to-view transform.
`Clear` resets the CPU list for the next batch. The [painter](../examples/painter2d/code/private/painter2d_example.cpp)
shows how to combine several masks.

`CurveRenderer2d` subdivides Catmull–Rom curves on the CPU according to projected segment length. Each
segment becomes one instanced quad with distance-based coverage. `Union` uses maximum blending over black,
while `Accumulate` uses premultiplied alpha over the current target. `DrawBatch` preserves curve order
in one draw. Use the same graphics object to begin the target and submit the curves, as in
[curve fractal](../examples/curve_fractal/code/private/curve_fractal_example.cpp).
