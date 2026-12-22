- A page may destroy its `PageHost` in its destructor. A page change, a page transition that ends (at a tick, at the
  next `SetPage` or when the `PageHost` is hidden) and the release of a page kept for an interrupted transition read
  the destroyed `PageHost` afterwards; each now destroys the page first and then checks that the `PageHost` still
  exists.
  - Validation: the `Embedded` suite destroys the `PageHost` from the destructor of the page that leaves in each of
    these places, under the address sanitizer.
