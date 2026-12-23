# RadioButton

Single choice within a mutually exclusive set; place related choices in **RadioButtons**.

- **Consumer supplies**: selection state and `SetOnSelected`.
- **Metrics**: 20 DIP circle; inner dot 8 at rest, 10 hover, 6 pressed.
- **Colors**: selected fill `selectionFill`, dot `selectionText`; group caption in `BodyStrong`.
- **Motion**: the selected dot grows in or shrinks out on `spring.control`; hover tint, press and the focus ring move on `spring.micro`. A second change retargets the motion in flight. Under the `Remove` form of reduced motion every change lands at once and asks for no tick; under `Reduce` the hover, press and focus washes and the circle's colors fade while the dot lands. In High Contrast hover, press and the focus ring draw at once, with no fade; the dot still moves, in its final colors from the first frame. A state set before the first paint through the library's paint walk, or while the button is disabled, lands at once.
- **Accessibility**: a RadioButton element with SelectionItem, selected while checked. UI Automation's Select chooses
  it as a click does; a change of choice raises the selection events whoever made it. In a group it reports its place
  among the group's choices ("2 of 3").

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
