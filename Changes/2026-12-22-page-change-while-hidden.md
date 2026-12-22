- A page change made while its control is not shown lands at once. Not shown is: the control or an ancestor hidden; its
  embedded view hidden or of no size; its native window not visible (hidden, never shown, a minimised top-level window,
  or hidden through an ancestor window: hidden, minimised at the top level or in a redraw block) or with its
  presentation or its redraw turned off. `PageHost::SetPage` then detaches and destroys the page that leaves before it
  returns, where it kept that page and played the transition at the next show, and a `TabControl` changes its page with
  no picture, where it held one until the control was shown again. The window is asked at the call: a change made as
  soon as it is shown again animates. A `PageHost` whose host has no window yet, or whose embedded view had no
  `Prepare` yet, still counts as shown.
  - Validation: the `Embedded` suite changes the page of both controls in each state of the control and of its view,
    under full motion and under `Reduce`; the `WindowHost` suite does it in each state of the window, and as a
    parent window is shown again.
