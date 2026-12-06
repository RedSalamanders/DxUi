- Added animated assignment (performance and motion plan W5.2), library-internal: a control declares an animated field
  (`Detail::AnimatedFloat`, 24 bytes, or `Detail::AnimatedColor`, 120 bytes) where it would declare the plain value,
  assigns it with `Detail::AssignAnimated` (an equal target is no change and keeps the motion's velocity; a changed one
  retargets it, routes one paint and asks the host for the next frame, never a layout) and advances all its animated
  fields with one `Detail::AdvanceAnimated` call in its `Tick`, which routes one paint per frame while they move and
  nothing once they land. A control without an animated field pays nothing. Animated colors move as four premultiplied
  channels, so a fade from or to transparency shows no dark fringe, and a pair whose sRGB midpoint lies more than the new
  token `motion.color.perceptualThreshold` (deltaE_OK 0.02) from its OKLab midpoint moves in OKLab; a retarget in flight
  keeps the color and its rate of change continuous, across a change of token or of space. Under reduced motion an
  assignment lands at once. No control uses it yet (W5.4), `BlendColor` and its static derivations are unchanged, and no
  public API changed.
  - Validation: the Animation suite's animated-assignment tests (every W5.4 color pair in Light, Dark and High Contrast
    against the threshold, exact premultiplied fades, C1 retargets across spaces, 0 invalidations for a no-op, one paint
    per frame and no layout, landing at once under reduced motion) and the Embedded suite's zero-allocation gate over
    FX11's schedule.
