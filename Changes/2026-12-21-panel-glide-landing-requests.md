- An application may destroy a `StackPanel`, `FlexPanel` or `FormPanel` inside the repaint request of its layout
  transition.
  - An embedded host calls the application's `requestPreparation` at once from a direct call. When that request came from
    a transition in flight, because the panel was hidden or resized, `SetLayoutTransitionEnabled(false)` was called or
    `ApplyLayout` ran again, and the application destroyed the panel there, the library went on using the freed panel.
  - A transition that lands when its panel is hidden, resized or leaves its host now asks for no frame of its own: the
    change that caused it asks for one, and that frame repaints every place the transition drew.
