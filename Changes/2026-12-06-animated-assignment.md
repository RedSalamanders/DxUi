- Added animated assignment (performance and motion plan W5.2), library-internal: a control declares an animated field
  (`Detail::AnimatedFloat`, 32 bytes, or `Detail::AnimatedColor`, 144 bytes) where it would declare the plain value,
  assigns it with `Detail::AssignAnimated` (an equal target is no change and keeps the motion's velocity; a non-finite one
  changes nothing at rest and lands a moving field; a changed one retargets it, routes one paint and asks the host for its
  frames through the unseen-motion schedule, never a layout) and advances all its animated fields with one
  `Detail::AdvanceAnimated` call in its `Tick`, which repaints once per frame while they move (no accessibility geometry
  mark) and nothing once they land; a field moving into a looping or `steps` token restarts that curve from where it is,
  and a `steps` field asks for a tick only at its jumps (the earliest of a control's jumps kept), tagged and held while
  unseen on a class that states its motion, where a held control still wakes once to land a finite field beside a looping
  one. Each field keeps its landing instant, so a frame of a moving field runs no spring settle solve. A stated class
  folds its fields into its motion with `Detail::StateAnimatedMotion`, and a field never stalls when its control moves to
  another host (one whose clock is behind asks for the next frame, which lands it). A control without an animated field
  pays nothing.
  Animated colors move as four premultiplied channels, so a fade from or to transparency shows no dark fringe, and a pair
  whose sRGB midpoint lies more than the new token `motion.color.perceptualThreshold` (deltaE_OK 0.02) from its OKLab
  midpoint moves in OKLab; the space is chosen when a color starts from rest (a second retarget at that instant chooses it
  again for the rest color and the last target) and kept while it moves, a retarget in flight keeps the color and its rate
  of change continuous, a looping or steps token moves the color as a whole, and a frame of a moving color solves no spring
  settle bound. Under reduced motion an assignment lands at once. No control uses it yet (W5.4), `BlendColor` and its
  static derivations are unchanged, and no public API changed.
  - Validation: the Animation suite's animated-assignment tests (OKLab against Ottosson's published matrices to 2e-4;
    every W5.4 color pair in Light, Dark and High Contrast against the threshold; exact premultiplied fades, retargeted in
    flight and next to alpha 0, in OKLab near alpha 0 and with a hue change in flight; continuous retargets for springs,
    timed curves and translucent colors; same-instant retargets; loops and steps as a whole, for colors and for scalars
    entering them in flight; non-finite targets; 0 invalidations for a no-op; one paint per frame and no layout; no settle
    solve per frame; reduced motion; steps deadlines on a plain and a stated class, two steps fields on one control, a
    loop beside a finite field while unseen; host moves on both hosts and inside routing, to a host whose clock is behind
    with nothing else asking for a tick; several animated brushes in one
    paint and their overflow) and the Embedded suite's zero-allocation gate over FX11's schedule with painting, and its
    check that an animated frame adds no accessibility mark.
