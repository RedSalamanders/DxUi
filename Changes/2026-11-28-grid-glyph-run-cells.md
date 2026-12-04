- A painting `Grid` keeps, for each single-line cell its last paint drew, the glyph runs captured from the cell's text
  layout instead of the layout (performance and motion plan item W9.4,
  [receipt](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Measurements/PerformanceAndMotion_2026-11-13/W9.4/README.md),
  [contract](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/Core/Core_PerformanceAndResources.md#grid-cell-glyph-runs)).
  - Memory: on `FX9`, retained bytes per visible single-line cell fall from 13,091 to 575 B at 1280x720, and from
    12,363 to 471 B at 1080p and at 4K.
  - Pixels: no pixel changes. The runs are drawn with `DrawGlyphRun`, with the layout's baseline snapping and a
    per-primitive clip of its box. They match `DrawTextLayout` exactly on WARP in Latin, right-to-left, CJK,
    combining-mark and fallback-font text, at 96, 144 and 192 DPI, with ClearType and grayscale text. The `Grid`
    gallery tiles are unchanged.
  - Frame work: a scroll frame creates the same text layouts and makes the same draw calls as before. The C++
    allocations grow once, by 54 over a 1,200-frame scroll (119,368 against 119,314), while the Grid's at most 64
    spare run objects first fill; after that a frame allocates none more.
  - Cells that keep their layout and `DrawTextLayout`: a value of more than one line, colour or image fonts,
    underline, strikethrough, inline objects (trimming signs), drawing effects or sideways text. Multiline cells and
    captions over 4,096 units also keep it.
  - The overflow tooltip and `IsFocusedCellClipped` read the width recorded at capture.
  - `EmbeddedStatistics` gains `retainedGlyphRunCells` (`DXUI_HAS_RETAINED_GLYPH_RUN_STATISTICS`); `retainedTextLayouts`
    no longer counts those cells. There are new work counters (`text.gridCellGlyphRunCaptures`,
    `text.gridCellGlyphRunDraws`, `text.gridCellLayoutDraws`) and a test seam,
    `Grid::DebugSetGlyphRunCellsEnabled`.
  - A table entry moved while the table grew no longer stays live: before this fix the table doubled.
  - The G13 per-grid-cell line now counts steady-state retained bytes per visible cell, after a sweep of the fixture
    runner's resource tracker. The old probe sampled the heap unswept, so it counted layouts the tracker kept alive.
    `FX5`'s W9.4 exception is deleted.
  - Validated by the Embedded suite's `GridGlyphRunTests` (`--test-grid-glyph-runs`) and the G13 tests.
  - Not judged: frame CPU, because the machine was busy. The receipt gives the command for a quiet machine.
