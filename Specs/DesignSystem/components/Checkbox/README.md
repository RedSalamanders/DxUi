# Checkbox

Two- or three-state check with a caption; shares Toggle's checked-state and event semantics.

- **Consumer supplies**: caption, checked state, `SetOnToggled`. `SetMultiline(true)` wraps long captions — reserve 36 DIP horizontally and 6 DIP vertically around measured Body text.
- **Metrics**: 16 DIP box, `radius-sm`, inset 6, 8 DIP gap to text; indeterminate dash 1.5 DIP stroke inset 4.
- **Colors**: checked and indeterminate fill `selectionFill` with `selectionText` glyph U+E73E (fallback ✓).
- **Motion**: the indicator fill, the check mark and the indeterminate dash each move on `spring.control` toward what they draw, so checking an indeterminate box moves the dash out and the mark in while the fill stays; hover tint, press and the focus ring move on `spring.micro`. A second change retargets the motion in flight. Under the `Remove` form of reduced motion every change lands at once and asks for no tick; under `Reduce` the hover, press and focus washes and the fill's color fade while the check mark and the dash land. In High Contrast hover, press and the focus ring draw at once, with no fade; the mark and dash still move, in their final colors from the first frame. A state set before the first paint through the library's paint walk, or while the checkbox is disabled, lands at once.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
