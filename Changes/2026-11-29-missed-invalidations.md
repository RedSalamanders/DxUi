- Controls that changed what they show without asking for a repaint now ask for one (performance and motion plan item W4.9,
  [the duty to invalidate](../Specs/Rendering/Rendering_Win32Host.md#partial-present)). Since a `WindowHost` presents only its paint
  region, such a change stayed on the screen until something repainted that place; before, the next frame was whole and hid it.
  Each is covered on a window host, in both presentation modes on WARP, by a WindowHost suite test that reads the presented
  image after the change and after an unrelated region frame.
  - `Tree` and `Grid`: a `Tree` selected through `RequestSelectVisibleItem` or `RequestAddVisibleItemToSelection` (as a UI
    Automation client or an application selects by row) kept the old highlight, and so did a row taken out of a multiple
    selection with `RequestRemoveVisibleItemFromSelection`. A `Grid` kept the old rows after a row was selected or taken out of
    the selection (`RequestSelectRow`, `RequestRemoveRowSelection` and their UI Automation actions), after `EnsureRowVisible`
    scrolled a row into view, after `ApplyColumnLayout` changed column widths or order, and after a cell's UI Automation
    `ScrollIntoView` scrolled its column into view (`RevealColumn`). Tests:
    `TestInvalidationDutyTreeProgrammaticChangesReachThePresentedImage`,
    `TestInvalidationDutyGridProgrammaticChangesReachThePresentedImage` and
    `TestInvalidationDutyUiAutomationActionsReachThePresentedImage`.
  - `RichTextEditor::SetCodeTokenizer` asks for a frame. It cleared the code colouring at once but asked for no frame, so a
    window host, partial or whole, went on showing the old colouring of code blocks until something else repainted the editor,
    and a new tokenizer's colouring waited the same way. Test:
    `TestInvalidationDutyRichTextEditorCodeTokenizerReachesThePresentedImage`.
  - A `TooltipLayer` placed in a control tree repaints where its tooltip is. The tooltip is drawn at its origin, anywhere in
    the view, but the layer's setters asked for no repaint and its paint extent was its bounds: a tooltip shown, given new text
    or moved with `SetTooltip` did not appear or stayed where it was, and one removed with `Clear` stayed on the screen. While
    it has text its extent is now unbounded, and `SetTooltip` and `Clear` repaint the tooltip it showed and the one it shows
    (whole frames). The host's own tooltip, which the host repaints, is unchanged. Test:
    `TestInvalidationDutyTooltipLayerInAControlTreeReachesThePresentedImage`.
