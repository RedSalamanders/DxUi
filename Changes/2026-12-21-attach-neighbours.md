- Fix faults when an application moves or destroys a container inside a callback of an attach or a detach.
  - A child attached to a panel or `PageHost` that the application takes out of its host during the attach follows it,
    instead of staying on the host it left, which was a use after free once that host was destroyed.
  - `RadioButtons::AddItem`, `Toolbar::AddButton` and `Toolbar::AddToggleButton` return null, and
    `Toolbar::AddSeparator` returns, instead of dereferencing null when the call destroys the control.
  - `Expander::SetContent` returns null, instead of a destroyed content, when arranging the content destroys it or the
    Expander.
  - A page leaving a `PageHost`, or a child leaving in `Panel::ClearChildren`, may destroy that container in a callback
    without a use after free.
  - For that, a page that leaves when a page transition ends has no parent during its leaving callbacks, as a cleared
    child already had none during its own: there it reports the flow direction and the density of a control with no
    parent, not the `PageHost`'s. In `ClearChildren` every child has no parent from before the first callback, also the
    children that leave after it.
