- Documented, with no change of behavior: a `Tree` model that reports row availability (`ITreeRowAvailability`) and
  also supplies prepared accessibility rows (`CapturePreparedAccessibilityRows()`) is read by UI Automation from the
  prepared source alone. The tree adds no "Loading" or "Unavailable" text to a prepared row and does not announce its
  change of state; the model writes the state into the row's text or badge text and publishes a new source when it
  changes.
