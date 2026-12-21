- Control motion (W5.4): a `TagPicker`'s frame moves between its resting looks under `spring.micro` on hover and focus
  instead of snapping.
  - Its fill and border follow one hover progress for the whole picker (the pointer over a tag, the padding or the input
    box) and the input box's own focus motion; a pointer moving from a tag onto the box starts nothing. Each frame
    repaints the picker's bounds alone. The resting looks are unchanged; in High Contrast focus still shows at once. The
    picker grows by one pointer. Four rows of the control motion catalog cover it.
