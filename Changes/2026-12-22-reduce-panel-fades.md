- Under `ThemePalette::reducedMotionForm` set to `Reduce` a child added to a `StackPanel`, `FlexPanel` or `FormPanel`
  whose layout transition is on fades in at its final place and size; before, it appeared at once.
  - The other children are at their new places in the frame of the change, and a child removed is gone in that frame,
    with no picture made. Frames are asked until the fade lands (140 ms), then none.
  - A theme that turns to `Reduce` in mid-glide lands every place, size and removed child's picture at the next tick;
    the fades in flight go on. `Remove`, the default form, and full motion are unchanged.
  - Validation: the panel glide group covers the fade's pixels, hit testing, UI Automation, the theme's turns, every
    cause that lands a glide, region against whole frames, allocations and a panel destroyed inside a repaint request.
