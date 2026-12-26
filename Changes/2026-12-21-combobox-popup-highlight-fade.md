- The `ComboBox` popup's item highlight fades from row to row under `spring.micro` through the motion core (W5.4).
  - The row that gains the highlight fades its fill and text in and the row that loses it fades them out, in four slots
    of the box's motion block chosen as the `Tree`'s row hover chooses; rows beyond the slots land the one nearest
    rest.
  - Each frame repaints at most the Solid popup with its shadow reach, never the whole view: in a 640 by 480 view a
    move of one row takes 15 frames of at most 77,559 pixels where it repainted the whole view's 307,200 once.
  - The highlight lands at once in High Contrast (as the `Tree` and `Grid` row hover does), in rainbow mode, under
    reduced motion and under a blurred popup material (Mica, MicaAlt, Acrylic), whose repaint reaches the whole view.
  - The control's size is unchanged; the catalog gains three popup item highlight rows.
