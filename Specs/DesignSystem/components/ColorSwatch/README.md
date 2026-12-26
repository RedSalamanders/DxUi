# ColorSwatch

Clickable color chip that launches the consumer's color flow (for example ColorPicker).

- **Consumer supplies**: the displayed color and `SetOnClick`.
- **Motion**: hover, press, and the focus (selection) border and ring move on `spring.micro`; a swatch has no other state of its own. A second change retargets the motion in flight. Under the `Remove` form of reduced motion every change lands at once and asks for no tick; under `Reduce` these fades still run. In High Contrast hover, press and focus, border and ring, draw at once, with no fade. A state set before the first paint through the library's paint walk, or while the swatch is disabled, lands at once.
- **Metrics**: outer radius 4 (`radius-sm`), inner radius 2.5, 1 DIP `borderDefault` frame.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
