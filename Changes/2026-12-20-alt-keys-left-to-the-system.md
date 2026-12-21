- `Button`, `Toggle`, `Checkbox`, `RadioButton`, `ColorSwatch` and a non-editable `ComboBox` leave a key pressed with
  Alt held to the system and the application.
  - Alt+Space on a focused one opened the window menu and also invoked, flipped or selected the control, or opened or
    closed the `ComboBox`'s list; Alt+Enter and, on a `Toggle` or a `Checkbox`, Alt+Left and Alt+Right changed the
    control and never reached the application. They are now reported not handled, and a `Checkbox` keeps its
    indeterminate mark.
  - Alt+F4 on a focused `ComboBox` with items, or on a `Button` with a drop-down, opened or closed the list or the
    drop-down, and the window stayed open. F4 now acts only while Alt is not held, on an editable `ComboBox` too.
  - Ctrl and Shift change nothing, and the drop-down keys pressed with Alt held stay the control's own: Alt+Down on
    a `Button`, Alt+Down and Alt+Up on a `ComboBox`.
