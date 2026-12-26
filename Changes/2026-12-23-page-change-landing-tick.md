- A `PageHost` asks for no tick once a page change has landed. The tick that lands it asks for the repaint of the page
  at rest and no longer for one more tick that did nothing, under every form of motion. On a host's frame schedule,
  which ticks the controls of the pages itself, `PageHost::Tick` then returns false unless another page change is in
  flight; called directly, it also returns what the pages it ticked ask.
  - An application that counts ticks sees one fewer per animated page change when nothing else in the view moves.
  - On the call that lands a page change `EmbeddedHost::AdvanceAnimation` can return no request while the frame of the
    page at rest is still to be prepared and rendered. An application that renders only while a request is pending must
    also prepare and render when `EmbeddedHost::NeedsPreparation` returns true.
  - Validation: the `Embedded` suite checks the landing tick by the motion's end and under both reduced forms, with an
    idle page and one that asks for ticks, and a page changed inside that tick; the `Animation` suite checks it on the
    window host; the motion fixture's reduced-motion gates pass on both hosts.
