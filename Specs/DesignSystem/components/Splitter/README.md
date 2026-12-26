# Splitter

Resizable divider between two panes.

`SetSubtle(true)` paints a one-DIP idle seam while retaining the full six-DIP separator and hit slop. Hover,
dragging, keyboard focus and high contrast retain the ordinary handle and grip; resize semantics do not change.

- **Consumer supplies**: orientation, pane minimums, `SetPosition`; place panes from `GetFirstPaneBounds` / `GetSecondPaneBounds` inside `SetOnChange(SplitterChange)` (preview while dragging, commit on release or keyboard, cancel on Escape or capture loss). The persisted position is consumer state.
- **Motion**: hover, the drag grip (press) and the focus ring move on `spring.micro`, and a subtle separator's handle fades in over its idle seam on hover. A second change retargets the motion in flight. Under the `Remove` form of reduced motion every change lands at once and asks for no tick; under `Reduce` these fades still run. In High Contrast hover, dragging and the focus ring draw at once, with no fade, and a subtle separator is never subtle, so its handle does not fade in. A state set before the first paint through the library's paint walk, or while the splitter is disabled, lands at once.
- **Metrics**: thickness 6, minimum pane 48, keyboard step 8 (32 large), hit slop 2. Grip in `borderStrong`.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
