- Control motion, third slice (W5.4): a `TextField`'s hover and focus looks move under `spring.micro` instead of snapping.
  - The frame's border and fill move between their resting looks, and the focus accent bar fades by its opacity, in a
    motion block the field holds only while a look moves (the control grows by one pointer). Two rows of the control
    motion catalog cover it. The resting looks are unchanged; in High Contrast focus still shows and leaves at once. A
    `NumericStepper`'s field moves the same way; the `RichTextEditor`'s frame still snaps.
  - A focus change from one field to another ticks both fields for about 220 ms. The `FX1` performance fixture plays its
    focus changes to the read-only and to the multiline field in phases of their own (`readonly-focus`,
    `multiline-focus`), so its idle phases still measure their field at rest.
