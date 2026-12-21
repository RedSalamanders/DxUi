- A `Tree` whose row hover fill was moving, or that showed a row's tooltip, asked its model for its row count while its
  host detached, was destroyed, replaced its root or ran `ResetInteractionState`, so an application that destroys its
  model before its host (members destroyed in that order, a window closed with the pointer over a row) got a call into a
  model that was gone. The fault came with the `Tree` row hover fade, which no release has shipped (`main` never made
  that call); the `Tree` now repaints whole there and asks nothing, as the `Grid` already did.
  - Validation: `DxUi.EmbeddedTests.exe --test-reset-model-calls` brings a `Tree` and a `Grid` into seven states (a
    hovered row, a hover fill or a selection look in flight, a hot or dragged scroll bar thumb, a row's tooltip, the
    focus on a row) and runs each of the four resets with every model, delegate and row availability call a fault.
