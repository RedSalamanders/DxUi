- Corrected the `Grid`'s asynchronous rows (W10.3) after their review.
  - An arrival that meets the rows in view declares each repaint it asks for, so UI Automation publishes it from the
    previous generation instead of building the whole window again
    (`TestAccessibilityGridArrivalInViewIsPublishedIncrementally`).
