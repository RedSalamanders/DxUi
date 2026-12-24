- A `ComboBox`'s hover, focus and open looks land at once when `ControlHost::ResetInteractionState` takes its hover or
  its focus, instead of fading out for about 220 ms after it. A `TagPicker`'s frame lands with its inner box, also when
  the pointer had just left it. A box the reset takes nothing from finishes a fade it had started.
  - Validation: the `Animation` suite (a box reset with its looks in flight is not ticked again) and the `Embedded`
    suite (a `TagPicker` whose box is hovered or focused at a reset starts nothing, with its frame at rest or moving).
