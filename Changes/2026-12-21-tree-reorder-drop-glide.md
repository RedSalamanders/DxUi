- After a `Tree` reorder drop, the rows in view glide from where they were drawn to their new places once the application
  publishes the move (`NotifyDataChanged` inside `OnTreeReorder`), instead of jumping there. The
  dragged row is drawn above the rows it crosses and its visible children travel with it; no API was added.
  - The move is published inside the delegate's call, before the tree's next paint, in one notification or several; a
    move published after that paint is drawn at once.
  - A second drop under a glide starts every row from where it is drawn, on a tree of any size; one whose drag painted no
    frame is drawn at once.
  - Only the change that answers a drop glides: any other data change is drawn at once, as before. The hit test, the
    selection, the focus, the scroll offset and UI Automation use the rows at rest from the change on. Under reduced
    motion, and at a resize, a scroll, a DPI, density or row height change, an expand or a collapse, a new model, a hidden
    or disabled tree or a reset of the host, the rows land at once.
  - The rows are drawn live (no picture); the record is read from the drag's own paints, so a drop asks the model nothing
    more. A `Tree` holds a 4,288-byte block from a reorder drag's first paint to the glide's landing, nothing at rest.
  - Each glide frame's repaint and each landing's is declared to UI Automation, so a client listening sees no undeclared
    invalidation and no whole publication, and the repaint is made last, after the glide's state has changed. A landing
    caused by the application (disabling the tree, a new model, a data change, a reset of the host) repaints nothing of
    its own, since the whole tree repaints after it, so an application that retires the tree in `requestPreparation`
    there leaves nothing of it read.
  - Validation: `DxUi.EmbeddedTests.exe --test-tree-reorder-glide all` (drops Before, After and Inside, children, landings,
    the state at the change, region frames against whole frames, allocations, cost, a tree retired in the repaint
    request, a move published in two notifications or after the drop's paint, a second drop on a small tree) and
    `--test-reset-model-calls`.
