# Kiki gallery and CPU benchmark

## Orbit editor

From a YAE project that consumes klvk, run:

```sh
yae run klvk_kiki_example
```

Select Ember, Tide, or Iris in the inspector. Drag **Orbit radius**, **Angle**, or **Diameter** and watch the
selected planet move in the preview. **Visible** toggles both the planet and its orbit. **Reset planet**
restores the selected planet's original properties. **Undo** returns to the planet that was edited and restores
its previous state. Each completed drag adds at most one entry to the history. Press Escape during a drag to
cancel it.

The [example](../examples/kiki/code/private/kiki_example.cpp) creates its widget tree once in `Initialize`.
The application owns the planets and the undo history. Typed edit callbacks update the preview, and selecting
a different planet updates the existing widgets through their handles. Programmatic updates do not add edits
to the history.

To capture the inspector and preview without opening a window:

```sh
yae run klvk_kiki_example -- --klvk run --presentation offscreen --size 1120x700 --frames 3 --capture gallery.png --capture-frame 3
```

## CPU benchmark

Run this explicitly in an optimized build:

```sh
yae run kiki_benchmark
```

The [benchmark](../benchmarks/kiki/code/private/kiki_benchmark.cpp) uses a fixed-width font stub and stops at
the CPU draw list. It runs 40 warm-up frames and 200 measured frames for each workload at 100, 1,000 and
10,000 rows.

| Workload | Frame activity |
| --- | --- |
| `idle` | Leave a window of checkboxes unchanged. |
| `interaction` | Move the pointer and alternate presses and releases on visible rows. |
| `relayout` | Invalidate the entire tree before each frame. |
| `scroll` | Scroll a virtual list of labels, reversing direction every 20 frames. |

CSV columns after the workload name are per-frame averages for elapsed microseconds, ordinary scalar C++
`operator new` calls, widgets measured, widgets painted and CPU draw commands. The scroll case counts logical
rows, with only the visible rows submitted by the virtual list. CPU draw commands precede renderer batching.
Use the same compiler, optimization settings and machine for comparisons.
