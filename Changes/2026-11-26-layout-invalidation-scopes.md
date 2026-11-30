- Layout now runs only where something changed (performance and motion plan item W6.3,
  [layout invalidation scopes](../Specs/UI/UI_ControlsAndLayout.md#layout-invalidation-scopes)). A host preparation pass
  enters only the branches marked as holding layout, content or visual preparation work, and tells a `PageHost` apart by
  its painted-extent kind instead of a type test per control. A layout-affecting property assignment (a `Label`'s text,
  a `FlexPanel`'s gap) re-measures its control under the constraints the current layout consumed from it: when every
  result is unchanged, its ancestors keep their measurements and are not laid out again; otherwise the check moves up one parent at
  a time. A child a `FlexPanel` arranges at `FlexChildOptions::explicitSizeDip` stops propagation. After an independent
  review the check is sound and bounded: only a child of an exact `FlexPanel` is a cutoff point (below a `FormPanel` an
  application's measure of a `FormField` no longer lets a label edit keep the old label column); each cache slot records
  whether its parent's arrangement or a live parent measure read it, the check re-measures only those (it measured every
  recorded width, 40 against 10 for four widths), least recently used first, and drops every ancestor slot the current
  layout does not use (a check that finds a change ran 110 against 100 calls of the eager pass over ten edits in a chain of
  four `FlexPanel`s, and as many as the eager pass on the measured chains of 1 to 16 now, which is measured, not
  guaranteed: after an application's own measure of the root at another width it makes one measurement more, 11 against 10
  over ten edits); a slot that answered every maximum no longer stops a flip to wrapping (a `Label`, `Button`,
  `Checkbox` or `TextField` made multiline after a resize kept its single-line bounds); a queued control moved to another
  host keeps the deferral its new host queued (it kept its old width); and a control whose content preparation failed is
  visited by every pass again, so a gesture on it is still cancelled. The failure paths were unsound,
  and they now follow one rule: records are erased before the computation that replaces them, so one that ends without its
  result leaves nothing servable behind. A parent measurement that failed (a child's failure, the application's text budget)
  or was superseded left its oldest slot answering with a size from before a child's edit (a `FlexPanel` measured 20 high
  against 60, 44.6 against 84.6 with `Label`s only); it now drops that slot. After an arrangement that failed (a child's
  failure, or two 40,000-character `Label`s over the 65,536-unit budget), a child's edit was cut off with nothing checked and
  the owner kept the old width (800 against 700); now nothing below an owner whose layout did not succeed is a cutoff point, so
  the edit lays it out again as before W6.3, also for a child the failed arrangement read before it failed and below an
  application owner. The Debug verification also compares every servable
  cache slot and `FlexPanel` content size, sets `FormPanel`'s column memo aside, leaves the pruned pass's bounds in place,
  and fails the native test that produced a mismatch. It no longer cancels a capture the pass without it keeps (a press on a
  control the application moved, then a pass that only prepares content), adds nothing to the host's layout-failure count
  and emits no warning of its own. An owner whose layout failed now excludes only what it places from the comparison, and a
  verified pass counts the owners it excluded; one failed owner anywhere used to leave the whole tree unchecked (a stale
  `Label` elsewhere went unreported: 0 verified, 2 passes not verified). A pass whose whole layout does not complete, or that
  leaves nothing to compare, counts as not verified, printed beside the verified passes. The check runs before
  the next preparation and before any measurement or measure revision is read, so a measurement made right after a
  setter sees the new size; an assignment made during a preparation (an application control's content preparation setting a
  `Label`'s text elsewhere) left the view reporting nothing more to prepare and the `Label` at its old width (30.8 against
  232.8); the pass during which it is made now asks for another, as before W6.3, on both hosts; direct `InvalidateMeasure` calls, visibility, attachment and detached controls stay eager.
  `FlexPanel::ApplyLayout` checks its siblings once per pass instead of after every child, and a `Label` keeps its
  prepared layout on a position-only move. On `FX12` form-layout a same-size `Label` text change went from 1,205
  preparation visits, 3 ancestor arrangements and 107 arranged children per frame to 1 visit and none (x64 Debug, WARP,
  window host); 1,000
  position-only moves of typed `Label`s on `FX12` typography-120 went from 1,000 text layouts created to 0. New work
  counters `frame.treeVisitsPreparation`, `layout.intrinsicArrangements`, `layout.measureCutoffs` and the Debug
  verification counter `layout.scopeVerifyMismatches` (a whole layout compared after each pruned pass, enabled by
  `DXUI_LAYOUT_VERIFY=1`; `DXUI_LAYOUT_SCOPES=0` turns the scopes off in a Debug test program); `FX12` gains a last
  phase, "move". The incremental-versus-fresh oracle runs a new `layout-scopes` script on both hosts. Open: on `FX11`
  the frames of a `Tree` expand animation still create text layouts after the first (28 at 30 Hz), from the host layout
  table's box key while the rows slide.
