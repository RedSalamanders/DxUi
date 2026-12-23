# PageIndicator

A strip of dots showing the current page of a paged surface.

- **Consumer supplies**: `SetPageCount`, `SetSelectedIndex`, `SetOnSelected` (clicks and Left/Right/Home/End). Hidden and not hittable with fewer than two pages.
- **Metrics**: strip 20 DIP (`kStripHeightDip`), dot radius 3 (4 selected), gap 14.
- **Motion**: the selected dot travels between pages on `spring.spatial`, and a second selection retargets it from where it is; the focus ring fades on `spring.micro`. Under the `Remove` form of reduced motion both land at once and ask for no tick; under `Reduce` the focus ring still fades and the dot lands. In High Contrast the focus ring draws at once, with no fade, and the dots move in their final colors from the first frame. A selection set before the first paint through the library's paint walk, or while the indicator is disabled, lands at once.
- **Accessibility**: a Slider element whose value is the page, from 1 to the page count. Supply its accessible name;
  the control adds no text of its own.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
