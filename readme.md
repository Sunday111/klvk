# klvk

klvk is a C++23 Vulkan and OpenGL rendering library for compact interactive applications, visualizations, and experiments. It
provides an application loop, window and input events, dynamic rendering, resource ownership, shader compilation and
reflection, Kiki UI, cameras, text, and focused 2D renderers with native access through explicit extensions.

## Highlights

- **A useful application layer.** `Application` owns the window or offscreen target, graphics device, frame resources,
  dynamic-rendering pass, Kiki context, event manager, and engine-thread timer manager.
- **Portable rendering.** Use [typed pipelines and resources](documentation/rendering.md) with Vulkan 1.3 or desktop OpenGL 4.5 Core. Check available features with `--klvk graphics --json`.
- **Vulkan extensions.** Move-only buffers, textures, pipeline layouts, descriptor sets, render targets, and a
  fluent graphics-pipeline builder remove repetitive ownership and setup code while retaining Vulkan-Hpp types.
- **Reflected Slang shaders.** Shader stages compile to SPIR-V or GLSL on demand, cache in memory and on disk, and expose their
  reflected interfaces for descriptor, push-constant, and stage validation.
- **Recording and replay.** Use `--klvk record` for measured or fixed-step sessions, `--klvk replay` for playback
  and video export, and `--klvk run` for scripted input, offscreen captures, and framebuffer checkpoints.
- **Ready-made rendering tools.** Cameras, procedural meshes and textures, curve and sprite renderers, font outlines,
  and an incrementally updated glyph atlas cover common small-application needs.
- **Kiki UI.** Use typed widgets for application controls and inspectors. The CPU module produces draw commands
  independently of Vulkan, and klvk renders them in a color-only overlay pass.
- **Traceable failures.** Vulkan-Hpp exceptions retain their `vk::Result` and carry cpptrace stack traces.

klvk is distributed as a [YAE](https://github.com/Sunday111/yae) package. Applications declare the package and link
the `klvk` module; the repository's examples are available to any YAE project that consumes the package.

## Source layout

Each directory under [modules](modules) matches its YAE target.

| Module | Responsibility |
| --- | --- |
| [klvk](modules/klvk) | Application host, graphics backends, drawing and diagnostics |
| [klvk_rhi](modules/klvk_rhi) | Device capabilities, feature policy and rendering settings |
| [klvk_image](modules/klvk_image) | Image decoding and PNG encoding |
| [kiki](modules/kiki) | UI widgets, layout, input and draw lists |

The [public headers](modules/klvk/code/public/klvk) follow their include paths.
In the [implementation](modules/klvk/code/private), `graphics/` owns the portable API, shaders and
native backends. `rendering/` contains cameras, meshes, textures, text and 2D renderers.
The Kiki integration lives in `ui/kiki/`. The application loads its [assets](modules/klvk/content)
from the staged `content/` directory.

[Examples](examples), [tests](tests) and [benchmarks](benchmarks) are separate build targets.
[Diagnostics](diagnostics) contains the external smoke runner and video presets.

## Documentation

| Topic | What's in it |
| --- | --- |
| [Getting started](documentation/getting-started.md) | Requirements, adding the package, building, and running examples. |
| [Application model](documentation/application.md) | Lifecycle, frame recording, windows, content paths, and frame pacing. |
| [Rendering and resources](documentation/rendering.md) | Pipelines, descriptors, buffers, textures, render targets, depth, and stencil. |
| [Image processing](documentation/image-decoding.md) | CPU decoding of PNG, JPEG and diagnostic PPM images, plus PNG encoding. |
| [Shaders](documentation/shaders.md) | Slang source layout, compilation cache, reflection, and specialization constants. |
| [Input, events, and timers](documentation/input-events-timers.md) | Typed events, subscription lifetime, input vocabulary, and scheduling. |
| [Kiki UI](documentation/kiki.md) | Widgets, [default style](modules/klvk/content/kiki/style.json), [live Markdown editor](documentation/kiki.md#markdown), layout and rendering. |
| [Text and utilities](documentation/text-and-utilities.md) | Fonts, glyph atlases, cameras, procedural data, and numeric aliases. |
| [Run commands and diagnostics](documentation/diagnostics.md) | Deterministic runs, input recording and replay, captures, video, checkpoints, and profiling. |
| [Examples](documentation/examples.md) | What each example demonstrates and how to choose a starting point. |
| [Vulkan conventions](documentation/vulkan.md) | Vulkan-Hpp configuration, ownership, errors, and synchronization boundaries. |

The rendering regression suite has its own [smoke-test guide](diagnostics/smoke/readme.md).
