- A child taken out of a `StackPanel`, `FlexPanel` or `FormPanel` whose layout transition is on now fades out where it
  was drawn while its siblings glide (W5.5), instead of disappearing in the frame of the change.
  - The picture is rendered in the `TakeChild` call from the child, which is still attached there, through the page
    snapshot mechanism on the panel's own device context; the panel keeps no pointer to the child, which its owner may
    destroy at once. The next layout pass fades it on `curve.fade` as the layout recorder's ghost, below the children; it
    takes no input and is not in UI Automation.
  - A panel's pictures stay within the 16 MiB page snapshot budget; a picture over it is not made and the child goes at
    once. Pictures are released when their fade ends, the glide lands, the panel is hidden or leaves its host, the
    setter is turned off or the device changes. Off (the default) and under reduced motion nothing changes.
  - The glide block grows by 56 bytes (1,752 bytes for 3 children). Embedded tests 23 to 29 of the panel glide prove
    the fade's pixels, the release causes, a removal during a fade, no allocation per frame and region-frame parity.
