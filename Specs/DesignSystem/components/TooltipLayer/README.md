# TooltipLayer

Host-managed tooltip overlay.

- **Consumer supplies**: nothing directly — use `ControlHost::SetTooltip`, `SetTooltipDelayed`, hide delay and `ClearTooltip`. Delayed behavior needs host ticks.
- **Timing**: show delay is the user's mouse hover time, clamped to 100–2500 ms (500 ms when the system reports none); display 5000 ms. Both are host deadlines: nothing ticks the tooltip between them. The host's tooltip fades in at the show and out at the hide under `curve.fade` (140 ms); the state changes at once, and under reduced motion it shows and hides at once, unless the theme selects `Reduce`, which keeps the fade.
- **Metrics**: offset 14,18 from the pointer, screen margin 8, padding 10×6, width 96–280, minimum height 28, `radius-sm`. Colors invert the theme: `tooltipBackground` / `tooltipText`.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
