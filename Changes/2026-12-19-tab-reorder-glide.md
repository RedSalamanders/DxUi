- While a tab of a `TabControl` is dragged to a new place, the tabs it passes now glide to their new places instead of
  jumping there.
  - The glide follows the system's spatial spring: about 130 ms to half way and 530 ms to rest at 60 Hz. A tab passed and
    passed back turns round smoothly; Escape and a lost capture glide the tabs back; the drop lets the glides finish.
    Under reduced motion every tab is in its place at once.
  - Clicks, the drop slot and UI Automation use the tabs' places, never the gliding pictures. A glide frame repaints the
    tab strip only, allocates nothing and lays nothing out. Right to left is mirrored.
  - Covered by the new embedded tests `TestTabReorderGlide*`, at 96 and 144 DPI and right to left.
