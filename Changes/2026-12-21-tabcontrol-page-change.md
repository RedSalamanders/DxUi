- A `TabControl`'s page change cross-fades its content area under `curve.page` (250 ms) through the motion core (W5.4).
  - At the change the `TabControl` renders what its content area shows into one picture with the `PageHost`'s
    snapshot function, budget and mode, then fades that picture out over the arriving page, painted live under a
    pooled layer. The selection, callbacks, focus, hit testing, UI Automation, layout and the pages' hidden state
    change at once; the page that leaves is never painted live nor ticked again.
  - Each frame of the fade declares the content rectangle alone; the chrome's band, moving at the same time, touches
    it, so on a 400x120 control a frame repaints the control's 48,000 pixels, never the view. The arriving page is
    painted once per frame (16 frames at 60 Hz), the page that leaves never.
  - The picture of a 1280x720 content area is 3.4 MiB at 100% and 10.3 MiB at 175%, under the 16 MiB budget; it and
    its device context are released at landing, at a cut and when the control is hidden. At rest the `TabControl`
    holds 8 bytes more (the origin its last paint recorded).
  - Reduced motion, a change before the first paint, a hidden or disabled control, a hidden window, a control out of
    view and a picture over the budget change the page at once, as before; a structural, size, DPI, device or theme
    change lands the fade. A change under a fade pictures what the fade shows.
  - The catalog gains the row "TabControl page change"; the chrome row now makes two starts.
