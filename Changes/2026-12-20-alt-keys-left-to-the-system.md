- `Button`, `Toggle`, `Checkbox`, `RadioButton`, `ColorSwatch` and a non-editable `ComboBox` leave a key pressed with
  Alt held to the system and the application.
  - Alt+Space on a focused one opened the window menu and also invoked, flipped or selected the control, or opened or
    closed the `ComboBox`'s list; Alt+Enter and, on a `Toggle` or a `Checkbox`, Alt+Left and Alt+Right changed the
    control and never reached the application. They are now reported not handled, and a `Checkbox` keeps its
    indeterminate mark.
  - Ctrl and Shift change nothing, and the drop-down keys of a `Button` (F4, Alt+Down) and of a `ComboBox` (F4,
    Alt+Down, Alt+Up) stay its own.
