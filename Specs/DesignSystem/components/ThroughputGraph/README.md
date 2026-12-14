# ThroughputGraph

Live history chart of timestamped samples, with an optional band, secondary series, limit and current-value marker.

- **Consumer supplies**: `SetSamples`, optional `SetSecondarySamples` / `SetSecondarySeriesColor`, `SetLimit`, `SetCurrentValueMarker`, `SetOverlayText`, `SetRainbowMode`, `SetPerStreamBands`, `SetTransitionDuration` (kept for source compatibility; it has no effect). Keep history within the configured limits.
- **Colors**: ground `surfaceBackground`; three `gridLine` rules at 0.75 DIP; 2 DIP series in `accent` (rainbow hues per stream outside high contrast); band `accent` at 18% light / 22% dark / 32% high contrast; secondary 1.5 DIP `warningText` by default; limit 1 DIP `disabledText`; labels `text`.
- **Motion**: the newest sample's value and the current-value marker each move to their target on `spring.control`, and a newer value retargets the motion in flight. Reduced motion lands both at once and asks for no tick. High Contrast changes colours only (no rainbow), not the motion. A value set before the graph's first paint through the library's paint walk lands at once.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
