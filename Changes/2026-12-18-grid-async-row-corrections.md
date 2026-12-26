- Corrected the `Grid`'s asynchronous rows (W10.3) after their review.
  - An arrival that meets the rows in view declares each repaint it asks for, so UI Automation publishes it from the
    previous generation instead of building the whole window again
    (`TestAccessibilityGridArrivalInViewIsPublishedIncrementally`).
  - Every accepted arrival marks the Grid's name, in view or not, so a selected row out of view or a row a client asked
    for is no longer left published with its old state after an arrival, an eviction or a failure out of view; an
    arrival out of view still repaints nothing (`TestAccessibilityGridArrivalOutOfViewPublishesTheSelectedRow`).
  - A tooltip no longer outlives its row's content: a notice whose range holds the hovered row begins the tooltip's
    hide, and one whose range holds the focused row ends a keyboard inspection of its cell; other notices leave them
    (`TestGridTooltipEndsWhenItsRowLeavesReady`, `TestGridInspectionEndsWhenTheFocusedRowLeavesReady`).
  - A focused ready row that goes back to pending or fails announces it by its Name change alone, as its return does
    (`TestAccessibilityFocusedReadyGridRowAnnouncesItsEviction`); the usage documentation now says so for both
    controls.
  - The usage documentation tells a model to answer with the generation of the control's latest request
    (`GetRowRequestGeneration()`), not the one an older request carried: an answer to an older request after the data
    changed is refused and leaves its rows drawn as placeholders
    (`TestGridAnswerUnderAnOlderGenerationLeavesPlaceholders`).
  - UI Automation cuts a row run longer than it asked for, as the paint does, so a model that over-reports a run no
    longer has a selected ready row out of view published as pending
    (`TestAccessibilityGridRowStateCursorClampsAnOverReportedRun`).
