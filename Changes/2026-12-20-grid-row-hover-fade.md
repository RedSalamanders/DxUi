- The `Grid`'s row hover fill fades in and out under `spring.micro` (about 220 ms) through the motion core (W5.4).
  - The row that gains the hover fades its fill in and the row that loses it fades it out, each in one of four slots
    of the `Grid`'s motion block with the row's stable id; a returning row continues from the fill it shows, and a
    change that finds the slots busy lands the fill nearest its landing. Only the fill and the colours drawn from it
    move; a selected row shows its selection; rainbow mode, reduced motion, a row not Ready and a reset of the host's
    interaction state land the hover at once.
  - An application's model is now asked for a hovered row's cells at each frame of the fade: each frame repaints the
    rows of the moving fills alone and reads their cells alone. On a `Grid` of 1280x720 (four columns, rows of 20 DIP)
    a move from one row to the next repaints 50,720 pixels and reads 8 cells on each of 16 frames over 250 ms where it
    did so once. The move itself reads no cell more than before. A row that is not Ready is never read for the fade.
  - At rest the `Grid` holds no byte more. The catalog gains the rows "Grid row hover in" and "Grid row hover out".
