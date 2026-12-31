# Getting Started

klvk is a YAE package rather than a standalone YAE project. Add it to a project that contains `yae_project.json`, then
link its `klvk` module from an executable or library. The package also contributes all executables under `examples/`.

## Requirements

- A C++23 compiler, CMake, Ninja, Python 3, and [YAE](https://github.com/Sunday111/yae).
- The platform development libraries required to build GLFW. Include Linux GL and EGL development headers when building OpenGL.
- A Vulkan 1.3 driver and loader or desktop OpenGL 4.5 Core. Offscreen OpenGL uses EGL 1.5.
  Mesa software drivers work for headless tests.
- FFmpeg development packages exposing `libavcodec`, `libavformat`, `libavutil`, and `libswscale` through `pkg-config`.
- Linux x86-64 for the binary Slang package currently pinned by klvk. Other hosts require a corresponding artifact in
  the Slang package.

YAE fetches GLFW, FreeType and the other package dependencies. Both graphics backends are enabled by default.
[Choose which APIs to build](rendering.md#building-a-subset-of-the-backends) to omit a backend and its headers.

## Add the package

In the consumer's `*.package.json`, declare klvk:

```json
{
    "modules_dir": "src",
    "dependencies": {
        "packages": [
            {
                "link": "https://github.com/Sunday111/klvk main",
                "packages": ["klvk"]
            }
        ]
    }
}
```

Then add `klvk` to the relevant module's dependencies:

```json
{
    "ModuleType": "Executable",
    "Dependencies": {
        "Private": ["klvk"]
    },
    "CopyDirectoriesAfterBuild": ["content"]
}
```

Put runtime assets under the module's `content/` directory. YAE stages linked content into `<build>/bin/content`.
klvk resolves its default shader and cache paths relative to the executable, so applications do not depend on the
directory from which they are launched.

## A minimal application

Derive from `klvk::Application`, initialize resources after the base application, and record drawing commands in
`Tick`:

```cpp
#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/window.hpp"

class ExampleApp final : public klvk::Application
{
    void Initialize() override
    {
        klvk::Application::Initialize();
        GetWindow().SetTitle("Example");
        SetClearColor({0.08f, 0.1f, 0.14f, 1.f});
    }

    void Tick() override
    {
        klvk::Application::Tick();
        // Bind a pipeline and draw with klvk::rhi::Graphics.
    }
};

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(
        [](int app_argc, char** app_argv)
        {
            ExampleApp app;
            app.RunWithArguments(app_argc, app_argv);
        },
        argc,
        argv);
}
```

The base lifecycle methods manage frame recording and [Kiki UI](kiki.md). Use `RunWithArguments` to accept
[run, record, and replay commands](diagnostics.md).

## Build and run

Run YAE from the consumer project in your [YAE workspace](https://github.com/Sunday111/yae).
The klvk sources used by that project live in `deps/klvk` under the workspace root.

```sh
yae lock
yae workspace sync
yae build my_application
yae run my_application
```

Because klvk has no `yae_project.json`, it cannot configure or build itself. Its examples are discovered through the
package, so a consumer can list and run them by target name:

```sh
yae list --all
yae run klvk_minimal_quad_example
```

The target name is the `*.module.json` filename without the suffix. For example, `examples/curve` produces
`klvk_curve_example`, not `curve`.

Continue with the [application model](application.md), then the [rendering guide](rendering.md). The
[`minimal_quad`](../examples/minimal_quad/code/private/minimal_quad_example.cpp) example is the shortest complete
graphics pipeline.
