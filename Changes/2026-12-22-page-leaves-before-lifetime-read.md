- A page may destroy its `PageHost` in its destructor. A page change, a page transition that ends (at a tick, at the
  next `SetPage` or when the `PageHost` is hidden) and the release of a page kept for an interrupted transition read
  the destroyed `PageHost` afterwards; each now destroys the page first and then checks that the `PageHost` still
  exists. A page that changes the page of its `PageHost` again in its destructor, inside a change that lands at once,
  no longer leaves the page it brought out of the window, and one that destroys the window or view of its `PageHost`
  at a tick no longer has that tick read it. A page that takes its `PageHost` out of its window or view as it leaves
  no longer has `SetPage` install a page that still points to that window or view: the new page is detached and
  destroyed, and the `PageHost` keeps the page it has.
  - Validation: the `Embedded` suite destroys the `PageHost` from the destructor of the page that leaves in each of
    these places, and changes the page again or destroys the host there, under the address sanitizer.
