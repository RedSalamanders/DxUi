- A Debug build now tells the developer when a control paints outside its bounds because its layout gave it too little
  room (a `Toggle`, `Checkbox` or `RadioButton` at 0 by 0 or a few DIP). It draws a mark in the window, an outline and
  one line of text over the control, for as long as the control paints outside, and writes one message to the
  debugger's output and to `Diagnostics::sink`: which control and where in the tree, its bounds, what it drew, how far
  past each side, and the size to give it. The mark takes no focus and no input. A Release build draws and says nothing.
  - `Diagnostics::paintBoundsMark` (new, on by default) turns the marks off for a program that compares pictures of a
    Debug build; the messages still come. Each executable or DLL that links the library has its own switch.
  - The specification and the layout guide now say that a control smaller than what it draws may paint outside its
    bounds, over its neighbours, and that the part outside is not repainted, or that every change repaints the whole
    view where its text is outside too.
  - The message comes once for a control's bounds, so a control outside only while hovered is reported once and marked
    at each hover. No control is marked while the `PageHost` above it moves from a page to another.
  - `DxUi.EmbeddedControls.exe --output` writes its picture without marks.
  - Not seen by the message: controls that clip their text (`Tree`, `ComboBox`, `TabControl`), text alone, and an
    application's subclass that does not declare its painted extent.
  - Validation: the `Embedded` suite (the message, the motion catalog at its usual bounds with no message, the reports
    against the pixels at 0, 3 and 7 DIP, the mark) and a native window's frames in the `WindowHost` suite.
