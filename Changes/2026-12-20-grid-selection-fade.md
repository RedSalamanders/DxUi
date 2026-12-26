- The `Grid`'s selection look fades in and out under `spring.micro` (about 220 ms) through the motion core (W5.4).
  - Each row in view whose selection changes moves every colour the selection changes (fill, text and captions,
    spinner, marquee, icon glyph, checkbox, swatch, badge, focus ring and current cell ring) by one progress in one of
    four slots of the `Grid`'s motion block with its stable row id, in the standard look and the folder view; a
    hovered row that is clicked moves from its hover fill. A selection the application sets moves as the user's does.
  - A change counts the rows in view, never the whole selection, as the `Tree`'s: a change of more than four rows in
    view, select all, a view of more than 128 rows, High Contrast, rainbow mode, reduced motion, a new model, a model
    change and a group shown or hidden land at once; a row out of view or not Ready takes its look at once.
  - What the model is asked at a change: the same cells as before, and one `GetStableRowId` per Ready row around the
    view (the rows in view and one on each side, recorded on the change's own stack; 36 at 1280x720). During the fade
    each frame asks for the cells of the rows whose look moves, as a repaint of those rows does: 8 cells on each of 15
    frames for a click from one row to the next on four columns.
  - The fade allocates nothing at a change (one Ctrl+click or Shift+Down among 100,000 selected rows included) and
    nothing in its frames (Release); its UI Automation selection events are raised at the change, never at the landing.
  - The first frame of a change repaints the whole `Grid` as before; the later frames repaint the moving rows alone.
    At rest the `Grid` holds no byte more. The catalog gains the rows "Grid selection in" and "Grid selection out".
