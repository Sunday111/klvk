# Source layout

Each directory under [modules](../modules) matches its YAE target.

| Module | Responsibility |
| --- | --- |
| [klvk](../modules/klvk) | Application host, graphics backends, drawing and diagnostics |
| [klvk_rhi](../modules/klvk_rhi) | Device capabilities, feature policy and rendering settings |
| [klvk_image](../modules/klvk_image) | Image decoding and PNG encoding |
| [kiki](../modules/kiki) | UI widgets, layout, input and draw lists |

The [public headers](../modules/klvk/code/public/klvk) follow their include paths.
In the [implementation](../modules/klvk/code/private), `graphics/` owns the portable API, shaders and
native backends. `rendering/` contains cameras, meshes, textures, text and 2D renderers.
The Kiki integration lives in `ui/kiki/`. The application loads its [assets](../modules/klvk/content)
from the staged `content/` directory.

[Examples](../examples) and [tests](../tests) are separate build targets.
[Diagnostics](../diagnostics) contains the external smoke runner and video presets.
