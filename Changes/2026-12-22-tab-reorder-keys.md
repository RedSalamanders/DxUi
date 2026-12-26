- Tabs can be reordered with the keyboard: with `TabControl::SetTabReorderingEnabled(true)`, Ctrl+Shift+Left and
  Ctrl+Shift+Right move the selected tab one place.
  - Right-to-left strips mirror the keys, hidden tabs are passed over and the ends do not wrap. Each press calls
    `SetOnTabReordered` once, as a drag's drop does. The two tabs glide, the selected tab above the other; they are in
    place at once under reduced motion and when the strip has to scroll to show the moved tab.
  - The tab under a resting mouse stays highlighted after such a move, with its close button.
  - Selecting another tab while tabs glide no longer makes the selected tab's highlight jump, and a tab dragged over
    its neighbours covers their titles in both directions.
  - Destroying a `TabControl` while a dragged tab is dropped, from the frame request or the capture change that the
    drop causes, no longer reads freed memory.
