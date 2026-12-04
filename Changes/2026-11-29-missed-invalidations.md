- Controls that changed what they show without asking for a repaint now ask for one (performance and motion plan item W4.9,
  [the duty to invalidate](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/Rendering/Rendering_Win32Host.md#partial-present)). Since a `WindowHost` presents only its paint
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
    it has text its extent is now unbounded, and every method that changes what it draws repaints the tooltip it showed, taken
    before the change, and the one it shows (whole frames): `SetTooltip`, `Clear`, `SetTooltipDelayed` (the shown text moved
    stayed where it was, 5,840 stale pixels; another text that waits for its delay left the shown tooltip on the screen, 2,920
    pixels, which a later `Clear` did not repair), `Inspect` of the same value scrolled, and a hide at its deadline. Its delayed
    show never appeared: nothing armed its deadline, and the layer was hidden while it waited, so its host would not have ticked
    it. It now asks its host for its show and hide deadlines itself and stays visible, painting nothing, while a show waits. A
    call that changes nothing it draws asks for no frame. The host's own tooltip, which the host repaints and ticks, is
    unchanged. Tests: `TestInvalidationDutyTooltipLayerInAControlTreeReachesThePresentedImage` and
    `TestInvalidationDutyTooltipLayerInAControlTreeEveryMethodReachesThePresentedImage`.
  - A call that changes nothing asks for no frame. `Tree::RequestSelectVisibleItem` of the selected item, `Grid::RequestSelectRow`
    of the selected row and `Grid::ApplyColumnLayout` of the grid's own layout each presented a frame (77,749 and 82,728 pixels),
    and `RichTextEditor::SetCodeTokenizer` of the same tokenizer two and prepared the colouring again; now none does, the
    tokenizer when it is none again or the same plain function again (a lambda cannot be compared and still prepares again, as
    `docs/rich-text.md` says). Test: `TestInvalidationDutyUnchangedCallsPresentNoFrame`, which counts the presents of every
    unchanged call of the paths above, both presentation modes.
