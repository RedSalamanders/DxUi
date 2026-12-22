- A page change made while its control is not shown lands at once. `PageHost::SetPage` on a `PageHost` that is hidden,
  below a hidden ancestor, in a hidden embedded view or in a hidden or minimised window detaches and destroys the page
  that leaves before it returns, where it kept that page and played the transition at the next show. A `TabControl`
  below a hidden ancestor or in a hidden embedded view changes its page with no picture, where it held one until the
  control was shown again.
  - Validation: the `Embedded` suite changes the page of both controls while hidden in each of these ways, under full
    motion and under `Reduce`; the `WindowHost` suite does it on a window hidden, minimised or with its
    presentation off.
