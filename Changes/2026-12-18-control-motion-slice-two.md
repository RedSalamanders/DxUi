- Control motion, second slice (W5.4): a `PageHost` page change is held whole by the motion core under `curve.page`.
  - The `PageHost` keeps no start tick or progress of its own; whether a transition runs, its start, its progress and
    the frozen diagnostics progress live with its motions. Its pictures are unchanged at every instant. A page change
    makes one start under `curve.page` on the shared motion probe, and under reduced motion one landing and no tick
    (`TestPageChangeIsOneCurvePageMotion`). The motion-core allow list loses the `PageHost` entries.
  - The `Grid` sort glyph cross-fades under `spring.micro` in the `Grid`'s motion block, a row of the control motion
    catalog: the critically damped spring lands about 220 ms after a sort change, where the old linear fade took
    140 ms; its resting glyph is unchanged. The allow list loses the sort glyph's three entries.
  - The `Grid` and `Tree` scrollbars' track and thumb hot colour moves under `spring.micro` in each control's motion
    block (the `Tree` gains one), two rows of the control motion catalog: the strengths land about 220 ms after a hover
    or drag change, where the old linear transition took 140 ms per full span; the resting colours are unchanged, and an
    in-between colour takes a transition brush instead of a keyed brush per frame. The allow list loses the
    scrollbar's seven entries.
  - The `Tree` expander chevron turns under `spring.control` in the `Tree`'s motion block (four slots, held only while a
    chevron turns), a row of the control motion catalog: the spring lands about 420 ms after an expand or collapse with a
    trace of overshoot, where the old turn took 240 ms on a cubic-bezier, and a reversal keeps its velocity; the resting
    chevrons are unchanged, and a chevron out of view still keeps no frames. The rows' glide is unchanged. The allow list
    loses the chevron's five entries, and the library's controls no longer call `EvaluateEasing`.
  - The `Grid` spinners, busy header and indeterminate marquees loop on `curve.loop` (2,000 ms) in the `Grid`'s motion
    block, two rows of the control motion catalog. A spinner steps every 125 ms (120 ms before) and the `Grid` is
    ticked once per step instead of every frame; a marquee crosses its track in 2,000 ms (1,400 ms before). Nothing in
    view, hidden or disabled: the loop stops and asks for nothing. Under reduced motion or disabled, a marquee shows its
    band centred, where it drew none before. The allow list loses the two entries and holds no "later slice" entry.
