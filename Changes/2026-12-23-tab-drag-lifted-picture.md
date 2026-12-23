- A `TabControl` tab that is dragged to another place is lifted: an opaque picture of it with a soft shadow follows the
  pointer along the strip, and its slot shows a gap. Before, the tab jumped from slot to slot under the pointer. The
  picture keeps the point where the tab was grabbed and never leaves the strip. In High Contrast it has a border and
  no shadow. The order still changes once, at the release.
  - A change of the DPI ends the drag also where the control keeps its size in DIPs. A left press that finds a drag
    still held ends it first, then selects the tab the unchanged order has under the pointer; it selects nothing, and
    calls nothing, when the application disabled or hid the control in a request that the drag's end made.
    `EmbeddedStatistics::pageSnapshotBytes` counts the picture while it is held.
  - Validation: the `Embedded` suite checks the grab point in both reading directions at 100, 125, 150 and 175%, the
    gap, the unchanged page, the cost of a drag frame, what a move repaints with and without a picture, High Contrast,
    reduced motion, the edge scroll, and the release of the picture at a drop, a cancel, a hide, a disable, a DPI,
    density, direction or bounds change, a change of the tabs, a second press and as the control leaves its host.
