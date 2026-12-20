- The `Tree`'s row hover fill fades in and out under `spring.micro` (about 220 ms) through the motion core (W5.4).
  - The row that gains the hover fades its fill in and the row that loses it fades it out, each in one of four slots
    of the `Tree`'s motion block with its item; a returning row continues from the fill it shows, and a change that
    finds the slots busy lands the fill nearest its landing. Only the fill moves; a selected row shows its selection;
    rainbow mode, reduced motion and a reset of the host's interaction state land the hover at once.
  - Each frame repaints the rows of the moving fills alone. On a `Tree` of 36 rows in view at 1280x720 a move from
    one row to another repaints 50,400 pixels on each of 16 frames over 250 ms where it repainted them once.
  - At rest the `Tree` holds no byte more. The catalog gains the rows "Tree row hover in" and "Tree row hover out".
