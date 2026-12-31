# Shaders

klvk compiles self-contained Slang stage files at runtime. Vulkan uses reflected SPIR-V. OpenGL uses GLSL 4.50
compiled and linked by the active driver. Both targets use column-major matrices.

## Source layout

Put shader files below the application's shader directory, which defaults to `<content>/shaders`. Stage is inferred
from the filename suffix:

| Suffix | Stage |
| --- | --- |
| `.vert.slang` | Vertex |
| `.tesc.slang` | Tessellation control |
| `.tese.slang` | Tessellation evaluation |
| `.geom.slang` | Geometry |
| `.frag.slang` | Fragment |
| `.comp.slang` | Compute |

Shader files must currently be self-contained. Imports and includes fail explicitly because a persistent cache entry
does not yet track transitive source dependencies.

On Vulkan, `Application::Initialize` initializes the device shader cache with `GetShaderDir()` as its source root. Paths passed to
pipeline builders and `DeviceContext::LoadShaderModule` must remain below that root.

## Portable stages

Pass stage paths to `klvk::rhi::PipelineDesc`. Use explicit `[[vk::location(n)]]` attributes for vertex data and
varyings, and `[[vk::binding(n, 0)]] Sampler2D` for textures. Match the binding numbers in the pipeline. The OpenGL
compiler defines `KLVK_OPENGL` and supplies `klvkVertexID()` and `klvkInstanceID()` so generated vertices can use
the core OpenGL built-ins without requiring GLSL 4.60. See [Kiki's vertex stage](../modules/klvk/content/shaders/kiki/quad.vert.slang).

`Graphics::SetConstants` uploads the same bytes as Vulkan push constants or an OpenGL uniform buffer at binding 7.
Use matching field offsets in both layouts. In particular, OpenGL's std140 layout aligns arrays of scalars to
16-byte strides. Prefer explicit four-component vectors for shared arrays.

```slang
struct Draw { float4 color; };
#ifdef KLVK_OPENGL
[[vk::binding(7, 0)]] ConstantBuffer<Draw> draw;
#else
[[vk::push_constant]] Draw draw;
#endif
```

## OpenGL programs

When writing a native extension, include `klvk/opengl/shader.hpp`. `klvk::gl::BuildProgram` returns a linked program
owned by the caller. Delete it on the current context. Each `ShaderStage` accepts optional integer preprocessor
definitions for variants. See [compute_shader](../examples/compute_shader/content/shaders/compute_shader/particles.vert.slang)
for a stage that uses a definition on OpenGL and a specialization constant on Vulkan.

The process caches the latest generated GLSL per path. A change to the source or definitions triggers Slang
compilation on the next program build. OpenGL objects stay local to the owning context. Compile and link errors
include the stage paths and driver log.

## Vulkan compilation and caching

`ShaderCacheManager` serializes Slang work on one background thread. Concurrent requests for the same source are
coalesced, compiled SPIR-V remains available in process memory, and validated content-addressed entries are flushed to
disk periodically. By default the persistent `shader_cache` directory sits beside the executable's `content`
directory. Embedders that initialize a `DeviceContext` themselves can provide another cache root.

Changing a staged shader requires rebuilding the executable target so YAE copies the new content, then restarting the
application. It does not require reconfiguring CMake.

## Vulkan reflection and validation

Every compiled stage produces a `ShaderInterface` describing entry-point inputs and outputs, descriptors, memory
layouts, push constants, and specialization constants. `ShaderStages::MergeInterfaces` validates stage-to-stage
compatibility and produces a program interface.

Reflected pipeline construction validates:

- vertex attributes against vertex-stage inputs;
- stage outputs against the next stage's inputs;
- descriptor set, binding, type, count, and stage visibility;
- buffer member offsets, sizes, scalar types, vectors, matrices, and matrix layout;
- push-constant ranges and specialization constants.

Use reflected `PipelineLayout` and `GraphicsPipelineBuilder::Stages` wherever possible. The `Unchecked` APIs exist for
foreign SPIR-V or manually described interfaces and intentionally give up these checks.

## Loading individual Vulkan stages

The direct path is useful when stage filenames are unrelated:

```cpp
klvk::DeviceContext& context = Vulkan().GetDeviceContext();
klvk::ShaderModule vertex = context.LoadShaderModule(GetShaderDir() / "scene/scene.vert.slang");
klvk::ShaderModule fragment = context.LoadShaderModule(GetShaderDir() / "scene/scene.frag.slang");

klvk::ShaderStages stages(vk::ShaderStageFlagBits::eVertex, vertex);
stages.Append(klvk::ShaderStages(vk::ShaderStageFlagBits::eFragment, fragment));
```

`ShaderStages` owns its Vulkan create-info and specialization backing storage but borrows module handles. Keep the
`ShaderModule` objects alive until pipeline creation completes.

For the common one-off graphics pipeline, the `VertexShaderFile`, `FragmentShaderFile`, and other stage helpers on
`GraphicsPipelineBuilder` own the temporary modules through `Build`.

## Named Vulkan shader programs and definitions

`klvk::Shader` loads all present `<name>.<stage>.slang` files with a shared base name and an optional
`<name>.shader.json`. Set `Shader::shaders_dir_` before constructing one. The configuration maps reflected Vulkan
specialization-constant names to initial overrides, changing values at pipeline creation without recompiling SPIR-V.

```json
{
    "specialization_constants": {
        "USE_GRID": true,
        "ITERATION_COUNT": 200
    }
}
```

Use `GetDefine` or `FindDefine`, then `SetDefineValue` with `bool`, `i32`, `u32`, or `float`. A changed override
increments `GetVersion`; a renderer can compare that version with the one used for its current pipeline and rebuild
from `MakeStages` when needed. The shader object must outlive pipelines being constructed from its stages.

See the `compute_shader` example for specialization-driven pipeline rebuilding and compute dispatch.
