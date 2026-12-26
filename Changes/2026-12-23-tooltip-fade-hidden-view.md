- A tooltip that shows or hides while its embedded view is hidden or has no size lands at the change, as on a window
  host that presents no frame. It started a fade that nothing drew, and the fade played when the view was shown again.
  A fade already moving when the view loses its size lands at that call too, as it did when the view was hidden; it was
  held and played on at the next size. A tooltip still waiting to show when the size is lost is kept, as before.
  - Validation: the `Embedded` suite shows a tooltip, changes its text and hides it on a hidden view, under full
    motion, both forms of reduced motion and High Contrast, and on a view of no size; it also takes the size of a view
    away while a show and a hide fade, one of them with another tooltip waiting to show.
