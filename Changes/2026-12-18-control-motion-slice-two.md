- Control motion, second slice (W5.4): a `PageHost` page change is held whole by the motion core under `curve.page`.
  - The `PageHost` keeps no start tick or progress of its own; whether a transition runs, its start, its progress and
    the frozen diagnostics progress live with its motions. Its pictures are unchanged at every instant. A page change
    makes one start under `curve.page` on the shared motion probe, and under reduced motion one landing and no tick
    (`TestPageChangeIsOneCurvePageMotion`). The motion-core allow list loses the `PageHost` entries.
