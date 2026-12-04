- A UI Automation snapshot no longer pins old text and no longer keeps an event baseline for a listener that left (performance and motion plan item W9.7,
  [what the library holds](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/UI/UI_InputAndAccessibility.md#incremental-publication)). A whole build allocated every record in one
  block that lives while any record of it is shared, so a text field's record that a later publication replaced kept the field's old text
  (131,072 B for a 64 Ki-unit field) in the published generation until the next whole build; records that own a text, grid, tree or tab part, a
  shared text buffer or a string of more than 256 units are now allocated on their own and go with the last generation that reads them. An
  embedded view whose desktop has no listening client any more drops the delta owed to the listener that left, and makes its event baseline the
  published generation, at its next provider call or `UpdateAccessibility`; a held provider or text range keeps answering, a returning listener
  hears what changes after it once, and a window host is unchanged. On `FX12`'s 10,000-control form with one client (x64 Release, WARP): a
  non-text record is 376 B (574 B per non-text control all-in, 658 B averaged over the form with its text fields); after one value change all
  generations together are 1.001 times one generation; a 64 Ki-unit field whose text is in the whole build and changes frees its old 131,072 B with
  the generation before it. New test seams `DebugGetAccessibilityHeldGenerationsForTest`, `DebugGetAccessibilityGenerationBytesForTest` and
  `DebugGetAccessibilityGenerationBreakdownForTest`; new Embedded gate `--test-accessibility-residency` and a UI Automation client test of the
  listener cycle.
