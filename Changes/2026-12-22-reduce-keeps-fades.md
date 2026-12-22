- Under `ThemePalette::reducedMotionForm` set to `Reduce` the controls keep their fades: hover, press and focus looks
  (the `Slider`'s thumb too), selection and row highlights, the tooltip, the sort glyph, the scroll bars' hot color,
  the code copy feedback and an opacity set with `SetOpacity` change as they do with full motion. Everything that moves
  in space (knobs, thumbs, marks, chevrons, indicators, glides, scrolling, a render transform or a clip) is at its
  place at once, and loops rest.
  - An application that does not select `Reduce` sees no change: `Remove`, the default, still lands every motion.
  - `SetRenderTransform` and `SetClip` land under `Reduce` whatever `PropertyMotion` they are given; `SetOpacity`
    fades under each of them but `PropertyMotion::Immediate`, which lands at once.
  - A size or a place that changes with a wash is at its end from the first frame of the fade: the `Toggle`'s knob, the
    `RadioButton`'s dot, a pressed `Button`'s text, the `Slider`'s thumb. It stays there when the theme turns to
    `Remove` during the fade; after a turn from full motion during a wash the next frame shows it at its end.
  - The checked colors of `Toggle`, `Checkbox` and `RadioButton` fade too, on `spring.micro`, while the knob, the dot
    and the marks are at their end from the first frame. A dot, a mark or a dash that appears has its final color at
    once.
  - A child added to a `StackPanel`, `FlexPanel` or `FormPanel` whose layout transition is on fades in at its final
    place and size; the other children are at their places at once, and a removed child is gone at once.
  - Validation: the control motion catalog runs every row under `Reduce` in Light, Dark and High Contrast; the
    `Animation`, `Grid` and `Tree` suites and the embedded glide and render-effects tests cover
    the theme's turns between the modes, scrolling, glides, expansion and the placeholder pulse.
