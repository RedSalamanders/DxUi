- Under `ThemePalette::reducedMotionForm` set to `Reduce` the controls keep their fades: hover, press and focus looks,
  selection and row highlights, the tooltip, the sort glyph, the scroll bars' hot color, the code copy feedback and an
  opacity set with `SetOpacity` change as they do with full motion. Everything that moves in space (knobs, thumbs,
  marks, chevrons, indicators, glides, scrolling, a render transform or a clip) is at its place at once,
  and loops rest.
  - An application that does not select `Reduce` sees no change: `Remove`, the default, still lands every motion.
  - `SetRenderTransform` and `SetClip` land under `Reduce` whatever `PropertyMotion` they are given, and `SetOpacity`
    fades whatever it is given.
  - Validation: the control motion catalog runs every row under `Reduce` in Light, Dark and High Contrast; the
    `Animation`, `Grid` and `Tree` suites and the embedded glide and render-effects tests cover
    the theme's turns between the modes, scrolling, glides, expansion and the placeholder pulse.
