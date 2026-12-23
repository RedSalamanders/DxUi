- A control whose attach or detach moves the panel it is in, or destroys the window or view, no longer leaves its
  siblings on the window or view the panel has left, and none of them reads the destroyed one afterwards. This holds
  for every panel, for `PageHost` and for `Expander`.
  - A window or view destroyed by the application in one of its own requests, while a control joins or leaves it, is
    not read again: `AddChild`, `TakeChild` and `SetPage` return with what outlives it on no window or view.
  - A `PageHost` taken out as it is hidden in the middle of an interrupted page transition, its view then destroyed,
    no longer has the page kept for that transition read the destroyed view.
  - A control told of another window or view while it is still joining or leaving one ends where it was told last.
  - Validation: the `Embedded` suite destroys the view at every request of these calls, and moves the panel from its
    first, middle and last child, under the address sanitizer.
