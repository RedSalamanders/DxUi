- The control gallery shows the `Expander` (W5.15) in three tiles at the end of the sheet: collapsed at rest, toggled open
  and frozen half way through its reveal, and open at rest, each above a sibling in a `StackPanel` that glides.
  - At half way the content is clipped to half its height and faded to half, the chevron is half turned and the sibling
    is half way between its two places. The gallery's themes reduce motion, which lands a reveal at once: a
    diagnostics-only seam (`Detail::SetExpanderRevealFrozenForTest`) paints one Expander's reveal at a chosen progress
    for the capture alone; release builds without diagnostics are unchanged.
  - Captures at 100, 125, 150 and 175% in the light, dark and high-contrast themes on WARP, identical over two runs, are
    kept under `Measurements/PerformanceAndMotionPart2_2026-12-13/W5.15/gallery-tiles`. The published gallery is not
    republished here.
