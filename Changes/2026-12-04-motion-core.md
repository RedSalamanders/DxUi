- Added the private motion core (performance and motion plan W5.1): `Detail::MotionValue` animates one scalar as a spring
  in its three damping regimes or as a timed CSS curve (`cubic-bezier`, `steps` with every jump mode, repeat and
  alternate), with C1-continuous retargeting (a timed retarget blends through a cubic Hermite segment whose carried
  velocity is limited to `|v0 T| <= 3 |target - x0|`, so it never passes its target), in-flight token and spec changes
  that continue from the current value and velocity (a velocity handed from a timed curve to a spring is limited to
  `omega |target - x0|`), delays, stagger and a four-segment `Detail::MotionSequence`. Two changes at one instant give
  exactly what the last one alone gives from the state before the first, whatever their kinds (the value keeps that state's
  velocity before any limit, and whether it came from a timed curve, within its 24 bytes), except that a last change back
  to the motion before the first continues from that instant's state instead of resuming it. Values
  are pure functions of microseconds on the host's animation clock, land at the last instant they leave the settle
  tolerance (an exact bound, not a closed-form estimate) and then need no frame, wake only at the jumps of a `steps`
  curve, snap to their last finite target on non-finite input (a spring between very large finite values still samples
  finite values), and land at once under reduced motion through
  `MotionPolicy`. Design-system tokens gain a `motion` group (`spring.micro`,
  `spring.control`, `spring.spatial`, `curve.page`, `curve.fade`, `curve.loop`, `curve.blink`, `stagger`) and the
  guideline a motion section. `EvaluateEasing` now uses the core's Newton solver in place of the 14-step bisection; its
  results change by at most 2e-4. No control uses the core yet (W5.4), and no public API changed.
  - Validation: the Animation suite's motion tests (retarget |dx'| = 0 read on both sides of the instant, the timed
    velocity limit and its overshoot bound, the timed-to-spring limit in the first microseconds of `curve.page`, in-flight
    spec changes, same-instant pairs of every change kind where the limits bite, `Restart`, `RetargetUnlanded` and
    `SampleUnlanded`, a settle bound checked by a dense sweep in every damping regime and within 20 microseconds of the last
    crossing for the spring tokens, 30/60/144/240 Hz samples within 1e-5,
    landing within t_s plus one frame, non-finite input, zero ticks after settling and under reduced motion on an embedded
    host) and the Embedded suite's zero-allocation gate over FX11's schedule.
