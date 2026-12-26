# Toggle

On/off switch with a caption; use for settings that apply immediately.

- **Consumer supplies**: caption, `SetChecked` for initial state, `SetOnToggled(bool)` for user intent.
- **Metrics**: track 34×20 (`radius-pill`), knob 12 at rest / 14 hover / 10 pressed, inset 2; row padding 6, text gap 8; row background radius 8 (7 compact).
- **Colors**: off track outlined in `borderStrong` with `toggleKnobFill`; on track `selectionFill` with `toggleKnobCheckedFill`. Derived knob colors use linear contrast against their painted track. Row hover tint 5% light / 9% dark.
- **Motion**: the knob slides between its two ends and the track fill and border change colour together on `spring.control`; the hover tint, the knob diameter (rest, hover, pressed) and the focus ring move on `spring.micro`. A second change retargets the motion in flight. Under the `Remove` form of reduced motion every change lands at once and asks for no tick; under `Reduce` the hover, press, focus and track colors fade on `spring.micro` while the knob lands, its size too. In High Contrast hover, press and the focus ring draw at once, with no fade; the knob still travels, over a track in its final colors from the first frame. A state set before the first paint through the library's paint walk, or while the toggle is disabled, lands at once.
- **Don't** use a Toggle for choices that need a Save — use Checkbox.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
