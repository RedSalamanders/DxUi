- Added animated assignment (performance and motion plan W5.2), library-internal: a control declares an animated field
  (`Detail::AnimatedFloat`, 24 bytes, or `Detail::AnimatedColor`, 128 bytes) where it would declare the plain value,
  assigns it with `Detail::AssignAnimated` (an equal target is no change and keeps the motion's velocity; a non-finite one
  changes nothing at rest and lands a moving field; a changed one retargets it, routes one paint and asks the host for its
  frames through the unseen-motion schedule, never a layout) and advances all its animated fields with one
  `Detail::AdvanceAnimated` call in its `Tick`, which repaints once per frame while they move (no accessibility geometry
  mark) and nothing once they land. A stated class folds its fields into its motion with `Detail::StateAnimatedMotion`, and
  a field never stalls when its control moves to another host. A control without an animated field pays nothing.
  Animated colors move as four premultiplied channels, so a fade from or to transparency shows no dark fringe, and a pair
  whose sRGB midpoint lies more than the new token `motion.color.perceptualThreshold` (deltaE_OK 0.02) from its OKLab
  midpoint moves in OKLab; the space is chosen when a color starts from rest and kept while it moves, a retarget in flight
  keeps the color and its rate of change continuous, a looping or steps token moves the color as a whole, and a frame of a
  moving color solves no spring settle bound. Under reduced motion an assignment lands at once. No control uses it yet
  (W5.4), `BlendColor` and its static derivations are unchanged, and no public API changed.
  - Validation: the Animation suite's animated-assignment tests (OKLab against Ottosson's published values; every W5.4
    color pair in Light, Dark and High Contrast against the threshold; exact premultiplied fades, retargeted in flight and
    next to alpha 0; continuous retargets for springs, timed curves and translucent colors; loops and steps as a whole;
    non-finite targets; 0 invalidations for a no-op; one paint per frame and no layout; reduced motion; steps deadlines;
    host moves) and the Embedded suite's zero-allocation gate over FX11's schedule with painting, and its check that an
    animated frame adds no accessibility mark.
