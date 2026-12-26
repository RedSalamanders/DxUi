# TabControl

Tabbed pages with optional close and reorder.

- **Consumer supplies**: populated pages via `AddTab`; selection, close-request, closed and reorder callbacks as needed.
- **Metrics**: strip 32, header padding 12, gap 4, minimum tab width 72, close button 16, overflow button 24, tab radius `radius-tab` (5). Hover `headerHovered`.
- **Motion**: the selected tab's chrome moves between tabs on `spring.spatial` (a press on a tab of an unfocused tab control starts from the tab it showed), and the focus ring fades on `spring.micro`. A second selection retargets the motion in flight. Under the `Remove` form of reduced motion both land at once and ask for no tick; under `Reduce` the focus ring still fades and the selected chrome lands. In High Contrast the focus ring draws at once, with no fade. A selection set before the first paint through the library's paint walk, or while the tab control is disabled, lands at once. A change of the selected page cross-fades the content area on `curve.page` (250 ms): a picture of the page that leaves fades out over the page that arrives, painted live, and only the content area repaints; the selection, focus, hit testing and UI Automation change at once. Under the `Reduce` form of reduced motion that cross-fade runs on `curve.fade` (140 ms). The `Remove` form (the default), a hidden window, a picture over the 16 MiB snapshot budget or a change before the first paint changes the page at once; a structural, size, DPI, device or theme change lands the fade. In High Contrast the page change fades as a `PageHost`'s does.
- **Reorder**: with reordering on, a drag past 6 DIP lifts the tab. An opaque picture of it, in its selected look and
  with the popup shadow, follows the pointer above the other tabs. It stays in the strip's row, inside the strip's
  viewport, and covers no overflow button and no pixel of the page. The slot the tab would drop in shows as a gap: the
  strip's own background. The gap moves past a neighbour when the pointer crosses that neighbour's midpoint, and the
  tabs it passes glide to their new places (`spring.spatial`). Near the edge of an overflowing strip the strip scrolls
  at up to 600 DIP per second. A drag repaints the header band only.
  - **Drop**: the order changes once, with one `SetOnTabReordered(from, to)` call (none when the tab lands where it
    started), and the picture travels to the gap on `spring.spatial`.
  - **Cancel**: Escape, a lost capture or reordering turned off leaves the order as it was, and the picture travels
    back to the tab's slot. A change of the tabs, or the control disabled, hidden or resized, cancels too, and the
    picture goes at once.
  - **Keys**: Ctrl+Shift+Left and Ctrl+Shift+Right move the selected tab one visible place (no wrap, one callback per
    press), with both tabs gliding and no picture.
  - **Reduced motion**, both forms: the picture still follows the pointer; the passed tabs are in their new places at
    once, and at the drop or the cancel the picture goes at once, with no travel.
  - **High Contrast**: the picture has square corners, a full border in `border` and no shadow.
  - **Right-to-left**: the strip, the drag and the keys are mirrored; Ctrl+Shift+Left moves the tab toward the end.
  - Where no picture can be made (over the 16 MiB snapshot budget, for example) the tab is drawn in the slot instead of
    the gap, and the drag works alike.
- **Accessibility**: a Tab element whose children are its tabs, TabItem elements named by their titles; the selected tab
  is its selection, which UI Automation's Select changes as a click does, and each tab reports its place among the
  visible tabs.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
