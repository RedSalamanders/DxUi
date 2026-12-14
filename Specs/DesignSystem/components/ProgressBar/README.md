# ProgressBar

Linear progress, determinate or indeterminate.

- **Consumer supplies**: minimum, maximum and value; `SetIndeterminate(true)` requires host animation ticks unless reduced motion or explicit animation pause is on.
- **Metrics**: 2 DIP track, 4 DIP when indeterminate; the indeterminate segment is 40% of the width.
- **Motion**: a determinate value moves the fill on `spring.control`, and a second value retargets it in flight; the indeterminate segment sweeps across the track every 2 s on `curve.loop`, in phase with the host's clock. Reduced motion lands the value at once and rests the sweep centered, from 30% to 70% of the track, with no ticks; the gallery sheets show this resting state. High Contrast changes colours only, not the motion. A value set before the bar's first paint through the library's paint walk lands at once.
- **Colors** (`ResolveProgressBarVisualStyle`): fill `selectionFill`, except in a high-contrast theme where that colour does not reach 4.5 to 1 against `windowBackground`: there the accent when it does, `text` otherwise; track = Blend(`windowBackground`, `inputFill`, 0.14 light · 0.20 dark). In the built-in light theme both are white, so the track is invisible and only the fill reads — keep a caption or percentage beside it.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.

`SetAnimationPaused(true)` holds the indeterminate segment at its current phase without requesting ticks. The control stays enabled and indeterminate. Resume retains that phase and starts a new animation clock. Keep a localized status caption beside a paused bar. Reduced motion still uses the centered resting segment. The existing gallery uses reduced motion, so this adds no change to its static pixels or default appearance.
