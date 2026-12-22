- Tabs can be reordered with the keyboard: with `TabControl::SetTabReorderingEnabled(true)`, Ctrl+Shift+Left and
  Ctrl+Shift+Right move the selected tab one place.
  - Right-to-left strips mirror the keys, hidden tabs are passed over and the ends do not wrap. Each press calls
    `SetOnTabReordered` once, as a drag's drop does; the two tabs glide, or land at once under reduced motion.
