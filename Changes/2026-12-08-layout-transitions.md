- Glide moved items after a layout change from one shared recorder (plan item W5.5, first slice: the Tree). A `Tree`'s
  expand and collapse now move its rows on `spring.spatial` instead of the 320 ms eased slide, and look different: on
  an expand the new rows slide down as one block from under the parent row, clipped at its bottom edge and fading in,
  with the rows below them, instead of spreading out from a stack under the parent; on a collapse one picture of the
  leaving rows the viewport shows, made as the collapse starts, slides up under the parent and fades out while the rows
  below follow it. The rows move like a drawer that stops at its place: the spring's overshoot is not drawn, and the
  glide lands at the first frame that draws them within half a device pixel of it, about 283 ms at any row count, with
  no frame asked after that; a second toggle mid-glide continues the rows from where they are drawn, with their speed.
  Row offsets are drawn on whole device pixels, so text does not blur while it moves.
  - The glide no longer copies or keeps any row record, sorts nothing and has no row cap (the 4,096-row limit is gone):
    it holds one 536-byte block whatever the model's size, plus the collapse's picture (354,432 bytes for a folder that
    fills `FX11`'s tree at 100 %), counted with the page transition snapshots in
    `EmbeddedStatistics::pageSnapshotBytes`. A `Tree` hidden mid-glide (itself or an ancestor) lands it at once and
    releases the picture, instead of holding it until shown again. No animated frame allocates except to lay out a row new to the view, and
    none measures or arranges.
  - `Tree::DebugGetExpansionRecords` now always returns an empty span, and `Tree::DebugGetExpansionProgress` reports
    how far the rows have travelled. A collapse requested at the very instant of the expand it reverses (before any
    frame moved the rows) no longer animates, since the rows are already where the collapse leaves them.
  - Fixed: a `Tree` asked for one more animation tick after any of its motions (chevron, expansion) had landed.
