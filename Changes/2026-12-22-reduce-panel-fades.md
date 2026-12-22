- Under `ThemePalette::reducedMotionForm` set to `Reduce` a child added to a `StackPanel`, `FlexPanel` or `FormPanel`
  whose layout transition is on fades in at its final place and size; before, it appeared at once.
  - The other children are at their new places in the frame of the change, and a child removed is gone in that frame,
    with no picture made. Frames are asked until the fade lands (140 ms), then none.
  - A theme that turns to `Reduce` in mid-glide shows every child at its place and size, and no removed child's
    picture, from the next frame, even one painted before any tick; the fades in flight go on.
  - `Remove`, the default form, is unchanged, and so is full motion with one exception: after a turn from `Reduce`
    back to it, for as long as each new change comes before the last fade has ended, added children fade in with no
    growth and removed ones fade out with no shrinking.
  - Validation: the panel glide group covers the fade's pixels, hit testing, UI Automation, the theme's turns and the
    frames painted before the tick that follows one, every cause that lands a glide, region against whole frames,
    allocations and a panel destroyed inside a repaint request.
