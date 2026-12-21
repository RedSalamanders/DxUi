- After a `Tree` reorder drop, the rows in view glide from where they were drawn to their new places once the application
  publishes the move (`NotifyDataChanged` in `OnTreeReorder` or before the next frame), instead of jumping there. The
  dragged row is drawn above the rows it crosses and its visible children travel with it; no API was added.
  - Only the change that answers a drop glides: any other data change is drawn at once, as before. The hit test, the
    selection, the focus, the scroll offset and UI Automation use the rows at rest from the change on. Under reduced
    motion, and at a resize, a scroll, a DPI, density or row height change, an expand or a collapse, a new model, a hidden
    or disabled tree or a reset of the host, the rows land at once.
  - The rows are drawn live (no picture); the record is read from the drag's own paints, so a drop asks the model nothing
    more. A `Tree` holds a 4,288-byte block from a reorder drag's first paint to the glide's landing, nothing at rest.
  - Each glide frame's repaint and each landing's is declared to UI Automation, so a client listening sees no undeclared
    invalidation and no whole publication, and the repaint is made last, after the glide's state has changed.
  - Validation: `DxUi.EmbeddedTests.exe --test-tree-reorder-glide all` (drops Before, After and Inside, children, landings,
    the state at the change, region frames against whole frames, allocations, cost) and `--test-reset-model-calls`.
