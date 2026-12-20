- Control motion, third slice (W5.4): the `MenuBar` item highlight moves under `spring.micro` through the motion core.
  - The highlight fades in on the item the pointer, a press, the keyboard or an open menu reaches, fades out of the
    item it leaves, and its tint moves between the header hover and pressed fills at a press and a release; it snapped
    before. The critically damped spring lands about 220 ms after the change. Three progresses in a motion block held
    only while they move serve the whole bar: at most two items are drawn in between, however fast the pointer sweeps
    it. The resting looks, the keyboard and pointer behaviour, the accessibility events and the popups are unchanged.
  - Three rows of the control motion catalog cover it ("MenuBar item hover", "MenuBar item press", "MenuBar open
    item").
