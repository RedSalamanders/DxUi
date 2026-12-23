# TextField

Single- or multi-line editable text with IME, selection and clipboard support.

- **Consumer supplies**: text and editing options; `SetOnTextChanged`, `SetOnSubmitted`, `SetOnBlur`. `SetFontRole` selects a shared host typography role (Body by default); use `Monospace` for source or equation entry. Measurement, paint, caret/hit-test geometry and text services use that same role. Full IME/native text needs the host bridge.
- **Metrics**: padding 8 left/right, 4 top/bottom; `radius-sm`; clear (U+E711) and reveal (U+E7B3) buttons 30 DIP wide; caret blink at the user's blink time (530 ms by default) until the caret timeout; a read-only field's caret is steady.
- **Colors**: `inputFill` with `inputBorder`; hover blends the border 24% (light) / 32% (dark) toward `focusStroke`; focus paints `focusStroke`. Both changes move under `spring.micro` (the border and fill between their resting looks, the focus accent bar by its opacity); in High Contrast hover and focus show and leave at once, and hover mixes nothing: the fill stays `inputFill` and the border takes `selectionFill` whole, or the accent or `text` where that does not reach 4.5:1 on the window.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
