- A `TabControl` tab that is dragged to another place is lifted: an opaque picture of it with a soft shadow follows the
  pointer along the strip, and its slot shows a gap. Before, the tab jumped from slot to slot under the pointer. The
  picture keeps the point where the tab was grabbed and never leaves the strip. In High Contrast it has a border and no
  shadow. The order still changes once, at the release.
  - Validation: the `Embedded` suite checks the grab point in both reading directions at 100, 125, 150 and 175%, the gap,
    the unchanged page, the cost of a drag frame and the release of the picture at every end of a drag.
