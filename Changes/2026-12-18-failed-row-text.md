- A failed Grid or Tree row of a model that loads rows later now draws its failed-state text, not bars (W10.3).
  - "Unavailable", or the text set with `SetFailedStateText`, in the row's font, from the first column's content edge
    (the Grid, across the cells) or the label's place (the Tree), with an ellipsis, mirrored right to left.
  - Colour: `errorText`; the row's own text on a selected row or below 4.5:1 (the light theme's hovered Grid row).
  - Drawn at once, never pulsing; its layout is kept per control, so a frame of failed rows allocates nothing.
  - Gallery tiles recaptured; the receipt is under Measurements/PerformanceAndMotionPart2_2026-12-13/W10.3.
