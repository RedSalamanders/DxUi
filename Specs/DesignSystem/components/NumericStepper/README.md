# NumericStepper

Numeric input with increment and decrement buttons, labels and units.

- **Consumer supplies**: range, `SetStep` / `SetLargeStep`, `SetDecimals`, optional `SetLabel` / `SetUnit` with widths, and `SetOnChange(NumericStepperChange)`. Typing previews; Enter, focus loss, the buttons and Up/Down (Shift: large step) commit; Escape cancels. `SetValue` is silent.
- **Accessibility**: the step buttons paint glyphs, so they carry names ("Increase" / "Decrease"); supply localized, complete names with `SetStepButtonNames`.
- **Motion**: the two step buttons are icon-only Buttons, so each one's hover and press move on `spring.micro` as the Button's do; the field's focus border is the text field's and does not move yet. Under the `Remove` form of reduced motion every change lands at once and asks for no tick; under `Reduce` the step buttons still fade their hover and press. In High Contrast the buttons use the system colours. A state set before the first paint through the library's paint walk, or while the stepper is disabled, lands at once.
- **Right to left**: label, field, unit and buttons mirror; label and unit read right to left from their start (leading alignment).
- **Metrics**: height 32, buttons 22, gap 4.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
