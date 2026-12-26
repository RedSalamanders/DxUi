- Control motion, third slice (W5.4): a `ComboBox` field's hover, open and focus looks move under `spring.micro` instead
  of snapping, for every variant.
  - The field's fill and border, the drop button's fill and border, the split line and the Modern focus accent move
    between their resting looks in a motion block the box holds only while a look moves (the control grows by one
    pointer); the Modern drop button's background fades in and out. Eight rows of the control motion catalog cover it.
    The resting looks are unchanged; the popup still shows and goes at once; in High Contrast focus still shows and
    leaves at once. The `TagPicker`'s frame still snaps.
