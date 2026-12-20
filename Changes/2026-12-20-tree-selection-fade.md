- The `Tree`'s selection look fades in and out under `spring.micro` (about 220 ms) through the motion core (W5.4).
  - Each row whose selection changes moves every colour the selection changes (fill, text, icon, chevron, badge,
    focus ring, a placeholder's pill or failed text) by one progress in one of four slots of the `Tree`'s motion block
    with its item; a hovered row that is clicked moves from its hover fill. A selection the application sets moves
    as the user's does.
  - A change counts the rows in view, never the whole selection: a change of more than four rows in view, select
    all, a view of more than about 125 rows, High Contrast, rainbow mode, reduced motion and a model change land at
    once; a row out of view takes no look, so a click that replaces a selection out of view fades the clicked row in.
  - A change of a multiple selection records the rows around the view on its own stack (at most 128) and compares
    those in view after it, the scroll it makes included; it copies nothing. One Ctrl+click in a selection of 100,000
    rows made 61 C++ allocations of 5,063,474 bytes, 4 of them the fade's copy; it makes 57 of 3,463,332, none the
    fade's (Debug build).
  - The first frame of a change repaints the whole `Tree` as before; the later frames repaint the moving rows alone.
    On a `Tree` of 36 rows in view at 1280x720 a move to the next row adds 50,400 pixels on each of 15 frames.
  - At rest the `Tree` holds no byte more. The catalog gains the rows "Tree selection in" and "Tree selection out".
