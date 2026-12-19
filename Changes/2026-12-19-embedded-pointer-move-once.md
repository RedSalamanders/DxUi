- An `EmbeddedHost` now delivers each pointer `Move` to the control under the pointer once, as a `WindowHost` does:
  before, a `Move` with no captured control called that control's `OnMouseMove` twice (once with the hover update,
  once more in the dispatch).
  - What an application sees: a control's move work runs once per move (a `Grid` hover asks its model for the hovered
    cell once, not twice), and a control that counts or toggles on its moves behaves as in a window. A captured control
    already heard each move once and is unchanged.
  - `DispatchPointer` still returns, for a `Move`, whether a control handled it: the result of the one delivery, false
    when no control received the move (none under the pointer, a disabled one, or a hover callback that changed the
    tree first, where a window host delivers no move either). A move on a control that another contact holds is still
    consumed and returns true.
