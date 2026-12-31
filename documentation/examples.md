# Examples

Every directory under `examples/` is a YAE executable module. A project consuming the klvk package discovers these
targets automatically. Run `yae list --all` from that project to see the exact set available in its checkout.

Each example uses the same executable for Vulkan and OpenGL 4.5 Core. Start with `minimal_quad`, then try
`textured_quad` for resource binding or `minimal_cube` for 3D. The examples use `klvk::rhi::Graphics`
for buffers, textures, pipelines and draw calls. The backend translates shader constants into Vulkan push
constants or an OpenGL uniform buffer.

## Fundamentals

| Target | Demonstrates |
| --- | --- |
| `klvk_minimal_quad_example` | A pipeline, per-draw constants and a quad generated from vertex IDs. |
| `klvk_textured_quad_example` | Procedural `R8` texture creation, sampling and alpha blending. |
| `klvk_two_textures_example` | Two sampled textures with one binding changing between draws. |
| `klvk_minimal_cube_example` | Indexed drawing, face culling, transforms and `Camera3d`. |
| `klvk_simple_lit_cube_example` | 441 lit cubes in one indexed instanced draw, depth testing and Kiki camera controls. |

## Rendering techniques

| Target | Demonstrates |
| --- | --- |
| `klvk_compute_shader_example` | Compute and graphics pipelines sharing buffers, dispatch barriers, and mouse input. |
| `klvk_geometry_shader_example` | Point expansion into quads and triangles with a geometry shader. |
| `klvk_render_to_texture_example` | A custom offscreen color image rendered before and sampled by the presentation pass. |
| `klvk_post_processing_example` | A scene pass into an offscreen texture and an adjustable Gaussian blur pass. |
| `klvk_stencil_example` | Independent stencil attachment use and non-zero/even-odd stencil-then-cover filling. |

## 2D rendering and applications

| Target | Demonstrates |
| --- | --- |
| `klvk_curve_example` | Curve control points, thickness, subdivision, colors, and composition modes. |
| `klvk_curve_fractal_example` | Batched curves accumulated into a persistent floating-point target. |
| `klvk_painter2d_example` | Instanced sprites, procedural masks, shapes, and 2D composition. |
| `klvk_kiki_example` | [Orbit editor](kiki-gallery.md), a persistent Kiki inspector with live preview and undo. |
| `klvk_markdown_example` | [Kiki Markdown editor](kiki.md#markdown) with a live preview, linked pages and switchable styles. |
| `klvk_falling_sand_example` | Grid simulation, `Camera2d`, pointer interaction, and instanced rendering. |
| `klvk_pendulum_example` | A small simulation combining sprites and curve trails. |
| `klvk_tetris_example` | A complete keyboard-driven application using instanced sprites and timers. |
| `klvk_text_example` | FreeType glyphs, per-size atlases, incremental texture updates, and atlas inspection. |
| `klvk_fractal_example` | CPU and GPU fractal rendering, palette editing and diagnostics. |

## Running examples

Build and run from a consumer project. Automatic selection tries hardware Vulkan, hardware OpenGL,
software Vulkan and software OpenGL in that order. An explicit API choice stays on that API.

```sh
yae run klvk_minimal_quad_example
yae run klvk_minimal_quad_example -- --klvk run --api opengl
yae run klvk_minimal_quad_example -- --klvk run --api vulkan
```

Some examples declare required features through `GetGraphicsRequirements()`. The lit cubes need `depth`,
the geometry example needs `geometry`, the compute example needs `compute` and `large_points`, the stars need `stencil`
and the curve fractal needs `float_accumulation`. A disabled or unavailable requirement prevents startup.
Use `graphics` to check support and selection reasons before launching.

Arguments after `--` go to the executable. These [klvk commands](diagnostics.md) inspect available options,
run a version 2 configuration and capture frames without a display.

```sh
yae run klvk_stencil_example -- --klvk graphics --api opengl --json
yae run klvk_text_example -- --klvk help
yae run klvk_text_example -- --klvk run /absolute/path/to/run.json
yae run klvk_text_example -- --klvk run --api opengl --presentation offscreen --size 640x480 --frames 1 --capture text-gl.png
yae run klvk_text_example -- --klvk run --api vulkan --presentation offscreen --size 640x480 --frames 1 --capture text-vk.png
```

Runtime assets are staged according to what the selected target links. Rebuild after changing a shader, font, image,
or other file under `content/`. No CMake regeneration is needed for content-only changes.

For automated rendering coverage, use the repository's [diagnostic smoke suite](../diagnostics/smoke/readme.md). Its
suite definition intentionally excludes examples whose output is not deterministic.
