- Control motion, second slice (W5.4): a `PageHost` page change is held whole by the motion core under `curve.page`.
  - The `PageHost` keeps no start tick or progress of its own; whether a transition runs, its start, its progress and
    the frozen diagnostics progress live with its motions. Its pictures are unchanged at every instant. A page change
    makes one start under `curve.page` on the shared motion probe, and under reduced motion one landing and no tick
    (`TestPageChangeIsOneCurvePageMotion`). The motion-core allow list loses the `PageHost` entries.
  - The `Grid` sort glyph cross-fades under `spring.micro` in the `Grid`'s motion block, a row of the control motion
    catalog: the critically damped spring lands about 220 ms after a sort change, where the old linear fade took
    140 ms; its resting glyph is unchanged. The allow list loses the sort glyph's three entries.
