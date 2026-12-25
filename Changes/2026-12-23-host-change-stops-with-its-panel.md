- A control whose attach or detach moves the panel it is in, or destroys the window or view, no longer leaves its
  siblings on the window or view the panel has left, and none of them reads the destroyed one afterwards. This holds
  for every panel, for the children `ClearChildren` takes out, for `PageHost` and for `Expander`.
  - A view's preparation callback still must not destroy that view (`docs/hosting.md`). When a window or view is
    destroyed all the same while a control joins or leaves it in `AddChild`, `TakeChild`, `SetPage` or
    `ClearChildren`, these calls no longer read its freed memory, and what outlives it is on no window or view.
    `ControlHost::SetRoot` is not covered: it still reads a window or view destroyed while its new root joins.
  - A child that `ClearChildren` takes out, and that your code deletes as it leaves, is not read again when the same
    code then destroys the window or view.
  - A `PageHost` taken out as it is hidden in the middle of an interrupted page transition, its view then destroyed,
    no longer has the page kept for that transition read the destroyed view. A `PageHost` that goes from one window
    or view straight to another ends its transition there, before its page joins the next one, also when the one it
    left is destroyed during the move.
  - A control told of another window or view while it is still joining or leaving one ends where it was told last,
    also when a third one, which it left before, is destroyed meanwhile. One that has reached its next window or view
    when the one it left is destroyed joins it completely: its pending layout and preparation are requested there, and
    a control type of your own is counted, so that no stale hit result is reused. The same holds for a control whose
    panel your code takes out and puts back while it is joining.
  - A control of your own whose `PropagateHost` override does not pass a "no host" on to the library is taken off a
    window or view destroyed while the control, or a panel above it, joins or leaves it. This holds at any depth and in
    a collapsed `Expander`. Pass the call on each time all the same: nothing that a library control does after that
    call is run for it.
  - A control that joins a panel in `AddChild` no longer stays on a window or view that the panel has left, when your
    code moves the panel to another one meanwhile and destroys that one before the control has reached it. The control
    ends where its panel is, on no window or view if the panel is on none.
  - Code that moves the panel each time the joining control changes window or view no longer keeps `AddChild` from
    returning. The control follows its panel at most four times in one call. If the panel has moved again by then, the
    control ends on no window or view until its panel next changes window or view, and `PageHost::SetPage` refuses such
    a page when the `PageHost` is on a window or view.
  - A `PropagateHost` override that keeps a joining control from its panel's window or view, or puts it on another one,
    is now called up to four times more in `AddChild`, also when the panel does not move. The control then ends on no
    window or view: one that such an override put on another no longer stays there. The same holds for one that would
    stay on the window or view its panel has left, and for a control of that kind below the one that joins when the
    panel moves meanwhile.
  - A focused text field that a request puts back on its window or view as it leaves keeps its blinking caret. If the
    focus has gone to another field meanwhile, the caret stays with that field.
  - Validation: the `Embedded` suite destroys the view at every request of these calls, and moves the panel from its
    first, middle and last child, under the address sanitizer.
