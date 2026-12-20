- The `Tree`'s selection look fades in and out under `spring.micro` (about 220 ms) through the motion core (W5.4).
  - Each row whose selection changes moves every colour the selection changes (fill, text, icon, chevron, badge,
    focus ring, a placeholder's pill or failed text) by one progress in one of four slots of the `Tree`'s motion block
    with its item; a hovered row that is clicked moves from its hover fill. A selection the application sets moves
    as the user's does.
  - A change of more rows than slots, High Contrast, rainbow mode, reduced motion and a model change land at once.
  - The first frame of a change repaints the whole `Tree` as before; the later frames repaint the moving rows alone.
    On a `Tree` of 36 rows in view at 1280x720 a move to the next row adds 50,400 pixels on each of 15 frames.
  - At rest the `Tree` holds no byte more. The catalog gains the rows "Tree selection in" and "Tree selection out".
