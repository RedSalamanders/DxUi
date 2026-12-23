- A `PageHost` asks for no tick once a page change has landed. The tick that lands it asks for the repaint of the page
  at rest and no longer for one more tick that did nothing, under every form of motion. `PageHost::Tick` then returns
  what its pages ask, and `EmbeddedHost::AdvanceAnimation` returns no request when nothing else in the view moves: an
  application that counts ticks sees one fewer per animated page change.
  - Validation: the `Embedded` suite checks the landing tick by the motion's end and under both reduced forms, with an
    idle page and one that asks for ticks, and a page changed inside that tick; the `Animation` suite checks it on the
    window host; the motion fixture's reduced-motion gates pass on both hosts.
