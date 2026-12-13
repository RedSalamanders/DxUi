# StackPanel

Panel that lays children out along one axis.

- **Consumer supplies**: `SetOrientation`, `SetGap`, `SetPadding`, a `SetChildExtent` for every child, and `ApplyLayout()` after content or bounds change.
- **Layout transition**: off by default; `SetLayoutTransitionEnabled(true)` glides the children a layout moved on `spring.spatial` from where they were drawn, fades in and grows an added child from 92 %, and removes a child at once. Nothing glides at the first layout, after a size, DPI, flow direction or density change, under reduced motion or while hidden ([contract](../../../UI/UI_ControlsAndLayout.md#layout-transitions)).
- **Chrome**: none; the dashed guide in the preview is not painted. Use spacing tokens for gap and padding.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
