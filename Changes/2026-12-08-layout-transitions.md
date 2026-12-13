- Glide moved items after a layout change from one shared recorder (plan item W5.5, first slice: the Tree). A `Tree`'s
  expand and collapse now move its rows on `spring.spatial` instead of the 320 ms eased slide, and look different: on
  an expand the new rows slide down as one block from under the parent row, clipped at its bottom edge and fading in,
  with the rows below them, instead of spreading out from a stack under the parent; on a collapse one picture of the
  leaving rows the viewport shows, made as the collapse starts, slides up under the parent and fades out while the rows
  below follow it. The rows move like a drawer that stops at its place: the spring's overshoot is not drawn, and the
  glide lands one frame after the first frame that draws them within half a device pixel of it, at the same time at
  any row count (333 ms at 30 Hz, 300 ms and 18 frames at 60 Hz, 292 ms at 144 Hz, 283 to 288 ms at 240 Hz), with no
  frame asked after that; a second toggle mid-glide continues the rows from where they are drawn, with their speed.
  Row offsets are drawn on whole device pixels, so text does not blur while it moves.
  - The glide no longer copies or keeps any row record, sorts nothing and has no row cap (the 4,096-row limit is gone):
    it holds one 584-byte block whatever the model's size, plus the collapse's picture (354,432 bytes for a folder that
    fills `FX11`'s tree at 100 %), counted with the page transition snapshots in
    `EmbeddedStatistics::pageSnapshotBytes`. A `Tree` hidden mid-glide (itself or an ancestor) lands it at once and
    releases the picture, instead of holding it until shown again; a toggle while the `Tree` is not shown (hidden,
    under a hidden ancestor, or on the page a `PageHost` is leaving) starts no glide and makes no picture. No animated
    frame allocates except to lay out a row new to the view (the host's table of transition brushes is sized at the
    end of its first painted frame, not at the first fading one), and none measures or arranges.
  - A fifth band of rows while four are in flight puts the earlier band nearest its rest at its layout at once, never
    the band the change makes; the scroll a change makes has a band of its own beside them.
  - A model that keeps the default lookup has its id index built from all visible rows on a toggle whose delegate
    publishes the change (animated or not), from the `Tree`'s second lookup on; the collapse's picture has a budget of
    its own, not shared with the page snapshots.
  - A toggle that does not glide and changes no row (an empty folder, a delegate that loads the children later, a
    refused toggle) leaves a glide in flight and its picture as they are; a published toggle that keeps the row count
    but may have changed the rows (an accordion) lands it. A collapse of rows still fading in (its folder's own
    expansion reversed, an inner folder's too) keeps the fade they show. A collapse near the end of the content, whose
    scroll offset clamps, glides every row from where it was drawn, also beside four bands in flight and when a later
    toggle scrolls the other way; a clamp larger than the viewport lands at once.
  - Toggling the last child of a folder whose rows are still sliding in no longer makes the folder's rows jump by the
    child's rows and lose their fade (and a collapse there no longer shows its picture at 0): two bands merge only when
    they move the same rows, so two appends in a row keep the first one's place and fade too.
  - A folder expanded again while its collapse still slides, whose delegate reloads fewer rows, no longer makes the rows
    below jump up and shows the reloaded rows at the collapse picture's fade instead of at once: each band is drawn on
    the side it started from.
  - A toggle whose delegate also changes other rows (an accordion, a list that keeps one folder open) lands the glide
    instead of sliding the wrong rows; it reads the row after the item once before and, on an expansion, once after.
  - `Tree::DebugGetExpansionRecords` now always returns an empty span, and `Tree::DebugGetExpansionProgress` reports
    how far the rows have travelled. A collapse requested at the very instant of the expand it reverses (before any
    frame moved the rows) no longer animates, since the rows are already where the collapse leaves them.
  - Fixed: a `Tree` asked for one more animation tick after any of its motions (chevron, expansion) had landed.
  - New: `StackPanel::SetLayoutTransitionEnabled(true)` (off by default) glides the children an `ApplyLayout` moved from
    where they were drawn on `spring.spatial`, fades in and grows an added child from 0.92, and removes a child at once;
    hit testing, focus and UI Automation use the final layout at once. Nothing glides at the first layout, after a
    size, DPI or flow direction change, under reduced motion or while hidden; off, nothing changes and nothing is held.
    `FlexPanel` and `FormPanel` have the same two functions with the same contract (a wrapped child glides in X and in
    Y; in a `FormPanel` the fields after a field that grows glide, by rows when it has columns).
