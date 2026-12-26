# ColorPicker

Color selection sheet: saturation/value field, hue strip, new/current swatches, RGB and hex entry.

- **Consumer supplies**: size `kDefaultWidthDip` × `kDefaultHeightDip` (316 × 236), captions via `SetLabels`, `SetColor` to open, `SetOnChange(ColorPickerChange)`; feed eyedropper results through `SampleColor`. OK or Enter commit; Cancel or Escape restore.
- **Translation**: `Labels` sizes the R/G/B caption slot (14), the hex caption slot (26) and the swatches (44), each at most 4,096 DIPs, and names the channel step buttons as whole phrases (`increaseRed` … `decreaseBlue`); widen the picker for wider swatches.
- **Motion**: only the picker's own focus ring moves, fading on `spring.micro`; the field and hue markers draw their value with no motion token, and its buttons and channel steppers move as a Button and a NumericStepper do. Under the `Remove` form of reduced motion the ring lands at once and asks for no tick; under `Reduce` it still fades. In High Contrast the ring draws at once, with no fade. A focus set before the first paint through the library's paint walk lands at once.
- **Right to left**: the sheet mirrors; the hex caption reads right to left from the start of its slot.
- **Metrics**: field 160, hue strip 20, gap 8, swatch 44×28, rows 28, buttons 72. The field and strip paint literal color ramps; all chrome uses palette roles.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
