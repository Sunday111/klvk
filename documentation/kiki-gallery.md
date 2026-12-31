# Kiki gallery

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
