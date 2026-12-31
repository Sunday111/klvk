# klvk

klvk is a C++23 library for interactive graphics applications on Vulkan 1.3 and desktop OpenGL 4.5 Core.
One executable can draw to a window or render offscreen. A shared API covers pipelines, resources and
Slang shaders, with explicit extensions for native graphics access.

The application host handles input, timing and rendering. Kiki supplies typed UI widgets, and the
diagnostic tools record input, replay sessions, capture frames and export video. Kiki and the image
codecs can also run independently on the CPU.

[Get started with YAE](documentation/getting-started.md) · [Browse examples](documentation/examples.md) · [Explore the source](documentation/source-layout.md)

## Guides

- **Applications** — [Lifecycle and windows](documentation/application.md), [input, events and timers](documentation/input-events-timers.md)
- **Graphics** — [Rendering and resources](documentation/rendering.md), [shaders](documentation/shaders.md), [Vulkan conventions](documentation/vulkan.md)
- **Drawing** — [Kiki UI](documentation/kiki.md), [widget gallery](documentation/kiki-gallery.md), [text and utilities](documentation/text-and-utilities.md), [image codecs](documentation/image-decoding.md)
- **Diagnostics** — [Recording, replay and profiling](documentation/diagnostics.md), [rendering regression tests](diagnostics/smoke/readme.md)
