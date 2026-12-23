- The focus ring of a selected tab that a scrolled `TabControl` strip cuts is cut at the strip's edge. At rest it was
  drawn over the scroll button beside it; while tabs glided it was already cut. Pixels change only for a selected tab
  that the strip cuts while the keyboard focus cue shows.
  - Validation: the `Embedded` suite compares the scroll button's pixels with the ring and without it, at both edges
    and at 100, 150 and 175%, and checks that a ring wholly inside the strip keeps its pixels in the gap before the
    button.
