- Move the Button family onto the motion core (plan item W5.4, first slice): a Button's hover and focus tint, press and
  disclosure chevron, a Toggle's knob position and diameter and its track fill and border, a Checkbox's check mark,
  indicator fill and indeterminate dash and a RadioButton's selected dot now follow spring.micro (hover, focus, press) and
  spring.control (state), one motion start per change, with no frame at rest and an immediate landing under reduced
  motion. The focus ring fades with the focus. The motion lives in a block allocated on a control's first animated change,
  so a Button, Toggle, Checkbox or RadioButton is 80 bytes smaller at rest. A shared motion probe counts every control's
  motion starts and freezes paint at a chosen progress for tests and captures, replacing the per-control progress probes
  (their public Debug readers remain). In-between colours drawn inside a transition no longer add an entry to the host's
  brush cache.
  - Splitter: hover, drag and the focus ring move on spring.micro; a subtle separator's handle fades in.
  - NumericStepper: the step buttons' hover and press move on the Button family's spring.micro fields.
  - ColorSwatch: hover, press and the focus border and ring move on spring.micro.
  - ColorPicker: the focus ring fades on spring.micro.
