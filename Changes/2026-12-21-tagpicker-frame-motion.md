- Control motion (W5.4): a `TagPicker`'s frame moves between its resting looks under `spring.micro` on hover and focus
  instead of snapping.
  - Its fill and border follow one hover progress for the whole picker (the pointer over a tag, the padding or the input
    box) and the input box's own focus motion; a pointer moving from a tag onto the box starts nothing. The pointer
    moving straight onto the box from outside the picker starts the frame one frame late. Each frame repaints the
    picker's bounds alone; with the box's list open the hover lands at once. The resting looks are unchanged; in High
    Contrast focus still shows at once. Hidden, itself or on a `TabControl` page that leaves, the frame lands not
    hovered, so it shows its rest look when shown again. A picture of the picker painted outside its host asks for
    nothing. The picker grows by 8 bytes in x64 Debug (632 to 640; 544 in Release). Four rows of the control motion
    catalog and the embedded `TagPicker` frame tests cover it.
