- `Button`, `Toggle`, `Checkbox`, `RadioButton` and `ColorSwatch` leave a key pressed with Alt held to the system and
  the application.
  - Alt+Space on a focused one opened the window menu and also invoked, flipped or selected the control; Alt+Enter and,
    on a `Toggle` or a `Checkbox`, Alt+Left and Alt+Right changed the control and never reached the application. They
    are now reported not handled, and a `Checkbox` keeps its indeterminate mark.
  - Ctrl and Shift change nothing, and the drop-down keys of a `Button` (F4, Alt+Down) stay its own.
