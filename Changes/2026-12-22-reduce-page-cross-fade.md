- Page changes follow the `Reduce` form of reduced motion. With `ThemePalette::reducedMotion` on and
  `ThemePalette::reducedMotionForm` set to `MotionMode::Reduce` before `ControlHost::SetTheme`, a `PageHost` page
  change cross-fades the two pages in place in 140 ms, with no slide and no connected element in flight, and a
  `TabControl` page change keeps its cross-fade, in 140 ms instead of 250 ms. An application that does not set the
  form sees no change: `Remove`, the default, still changes the page at once. Every other motion still lands at once
  under both forms.
  - A page change in flight follows a theme that turns: the next tick lands a slide under `Reduce` and any page change
    under `Remove`.
  - Validation: the `Embedded` suite checks both controls (no offset, no transform and no flight in any frame, the
    opacity on `curve.fade`, the landing at 140 ms, the ticks asked, the pictures made), an interrupted cross-fade
    and a theme that turns in mid-change; the `Animation` suite checks the landing times and the theme that turns on
    the window host.
