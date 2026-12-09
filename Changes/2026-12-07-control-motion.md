- Move the controls' state changes onto the motion core (plan item W5.4, first slice): each moves under a shared design
  token (spring.micro for hover, focus and press, spring.control for values and state, spring.spatial for a selection's
  position), retargets in flight from the value and velocity it shows, asks for no frame at rest and lands at once
  under reduced motion, before the control's first paint through the library's paint walk, while its own visibility
  flag is off and while it is disabled (under a hidden ancestor a control still moves, unseen, and shows where the
  host's clock puts it once shown). The motion lives in a block allocated on a control's first animated change and
  freed by its next tick at rest, so a Button, Toggle, Checkbox or RadioButton is 80 bytes smaller at rest. A shared
  motion probe counts every control's motion starts and landings and freezes paint at a chosen progress for tests and
  captures, replacing the per-control progress probes (their public Debug readers remain and now say what they return).
  In-between colours drawn inside a transition no longer add an entry to the host's brush cache, and the pool of
  transition brushes returns to its rest size on the frame where the transition lands when that frame is whole or
  nothing else is animating, and otherwise within a few frames, also when only regions repaint.
  - Button family: a Button's hover and focus tint, press and disclosure chevron, a Toggle's knob position and diameter
    and its track fill and border, a Checkbox's check mark, indicator fill and indeterminate dash and a RadioButton's
    selected dot move; the focus ring fades with the focus. A caption button's hover wash now fades in and out, and a
    toggled button's border fades in with hover and focus instead of appearing at once.
  - Slider: the thumb's hover and press look, the touch halo and the value move. A press on the track eases the thumb
    to the pointer, and from the first pointer move with the button held the thumb follows the pointer exactly; a
    release without a move lets the jump finish. `SetValue` with the value the slider already has does nothing, so a
    change handler that echoes the value keeps the keyboard motion. This is a change: that call used to stop a pending
    thumb animation, and in this version no public call stops a running thumb motion. A touch press and its release
    never show the hover look: the thumb goes between its rest and pressed sizes directly, and a mouse arriving while
    it returns takes it on to the hover look from the size it shows, without a jump.
  - ProgressBar: the determinate value now moves; the indeterminate sweep runs on the host's clock, in phase after
    being held unseen, and stops when determinate, paused, hidden, disabled or under reduced motion.
  - ThroughputGraph: the newest value and the current-value marker move; `SetTransitionDuration` is kept for source
    compatibility and has no effect.
  - PageIndicator: the selected dot moves between pages and its focus ring fades.
  - TabControl: the selected tab's chrome moves between tabs, repainting only the header strip it crosses, and its
    focus ring fades; a press on a tab of an unfocused tab control moves the chrome from the tab it showed.
  - Splitter: hover, drag and the focus ring move on spring.micro; a subtle separator's handle fades in.
  - NumericStepper: the step buttons' hover and press move on the Button family's spring.micro fields.
  - ColorSwatch: hover, press and the focus border and ring move on spring.micro.
  - ColorPicker: the focus ring fades on spring.micro.
  - Rules that hold for all of them: a second change of a control retargets its motion instead of starting another; a
    control at rest holds no motion state and asks for no frame or tick; reduced motion (`SPI_GETCLIENTAREAANIMATION`)
    lands every change at once; in High Contrast the focus ring and the focus tint draw at once on the frame focus
    arrives and leave on the frame it goes, with no fade; a state set before the control's first paint through the
    library's paint walk lands at once, so nothing slides on the first frame.
  - Changes an application can notice: a control whose `Paint` the application calls itself (it is not painted through
    a `Panel` or the host's root) never animates, and every change of it lands at once; hover, focus and press
    no longer take a fixed 140 ms but follow the spring.micro token (150 ms response), the disclosure chevron follows
    spring.control instead of a fixed 240 ms, and a press, which used to snap, now eases.
  - Public members that drive nothing now: `ThroughputGraph::SetTransitionDuration` has no effect.
    `Button::DebugGetHoverAnimationProgress`, `DebugGetFocusAnimationProgress` and
    `DebugGetDisclosureAnimationProgress`, and `Slider::DebugGetHoverAnimationProgress` and
    `DebugGetPressAnimationProgress`, are read-only probes: they return the progress (0 to 1) the control's last
    tick showed, the target at rest, and drive nothing. `EvaluateEasing` stays a pure public function; no control
    except the `Tree` calls it any longer.
  - The embedded test program's `--capture-control-motion=<directory>` option writes the catalog rows' pictures frozen
    at progress 0, 0.5 and 1 (Light, Dark, High Contrast; both directions) as PNG files with a `tiles.tsv` of pixel
    hashes; the evidence is under `Measurements/PerformanceAndMotion_2026-11-13/W5.4/frozen-progress`.
