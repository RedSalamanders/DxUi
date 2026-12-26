- A `TabControl` tab that is dropped, or whose drag is cancelled, no longer jumps to its place: its picture travels
  along the strip from where it was let go to the tab's slot, stops where it first reaches it (it never passes the
  slot, unlike the tabs that glide out of its way), and is then released. The order still changes once, at the
  release, with one callback. After Escape, a lost capture or reordering turned off the picture goes back to the
  slot the tab came from. Under both forms of reduced motion it lands at once.
  - The reorder callback runs in the release's call, while the picture has started to travel. A left press on the
    strip lands the travel, then acts as a press; a right press, or a press on a control of the page, does not. A
    change of the tabs, the selection, the theme's colors, the bounds, the density, the direction or the DPI, a
    disabled or hidden control, a view or window that is hidden, a lost device and reduced motion turned on end it too.
  - `EmbeddedStatistics::pageSnapshotBytes`, `retainedBitmaps` and `retainedBitmapBytes` now count the picture a
    `TabControl` holds while its page change fades, which they left out.
  - Validation: the `Embedded` suite checks the travel after each of these ends in both reading directions at 100, 125,
    150 and 175%, what ends it, a press during it, reduced motion, the cost of its frames, and the control destroyed
    in a request it makes.
