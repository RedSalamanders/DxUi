# PageHost

Hosts one root page and animates replacement with a connected transition.

- **Consumer supplies**: the new root via `SetPage(unique_ptr<Control>, connectedAnimationKey)`; the containing host advances animation ticks.
- **Motion**: the pages on `curve.page` (250 ms); incoming page from +24 DIP, outgoing to −12 DIP; a connected element flies on `spring.spatial` (UI_ControlsAndLayout.md, "Page transitions"). Reduced motion swaps immediately, or, where the theme selects its `Reduce` form, cross-fades the pages in place on `curve.fade` (140 ms).
- **Don't** keep borrowed pointers into a replaced page.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
