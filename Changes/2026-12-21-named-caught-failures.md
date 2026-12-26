- A failure inside the compositor layers' test seams (`DxUi.CompositionLayers.cpp`) or while a Markdown slice is
  assembled across stored pieces now enters the failure path under its named type: `catch (...)` is gone from those
  three places, which no longer return quietly.
  - The layers' staging texture is unmapped by scope, and the menu popup's row clip is popped by scope. Both were
    balanced on every normal path, so no application sees a difference.
