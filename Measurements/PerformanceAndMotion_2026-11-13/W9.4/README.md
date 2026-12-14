# W9.4 Grid cell footprint

Plan item `W9.4` of the [performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md).
The contract is [Grid cell glyph runs](../../../Specs/Core/Core_PerformanceAndResources.md#grid-cell-glyph-runs), and
the cell line of [G13](../../../Specs/Core/Core_PerformanceAndResources.md#g13-budget-lines).

The change: a single-line `Grid` cell draws from the glyph runs captured from its layout, and releases the layout. The
developer's rule (26 November 2026) was that exact parity is not mandatory if the memory and performance gains are real.
Measured:
- Retained bytes per visible single-line cell on `FX9`: **575 B against 13,091 B** at 1280×720, and **471 B against
  12,363 B** at 1080p and 4K.
- Pixels: exact.
- Per-frame work: unchanged. The C++ allocations grow once, by 54 while the spares fill (section 2).

Environment:
- Source: the `W9.4` code measured on integration tip `591a92c1f`, built x64 Release (MSVC 19.52.37025), Windows
  build 26300. The commit was later rebased onto `5611e9f25`, whose changes do not touch the Grid's paint.
- Hardware rows: NVIDIA GeForce RTX 5080. WARP rows: WARP 10.0.26100.
- The machine was shared with other workers' builds, so no timing was judged.
- Every hardware comparison is the same binary, with and without glyph-run cells: the test seam
  `Grid::DebugSetGlyphRunCellsEnabled(false)` draws single-line cells from their retained layouts, as before `W9.4`.
- The old probe's "before" figures come from receipts of the base binary `41b11b91e`, which are not committed.

## 1. Memory

### G13 cell line, on the gate's definition

The counter is steady-state retained bytes per visible single-line cell, sampled after a sweep of the run's resource
tracker. It adds the Grids' registry row (`Grid._cellTextLayouts`: entries, key strings, captured runs and spares) and
the layouts the Grids still keep times DirectWrite's bytes per layout, measured in the same process (18,267 B). It
divides by the visible cells: visible rows × visible columns, all single-line on `FX9`. It does not count process-wide
DirectWrite and Direct2D caches. This reading of "per visible single-line cell" was made during the implementation,
not by the developer.

| `FX9` variant (hardware) | Visible single-line cells | Layout cells: B per cell | Glyph-run cells: B per cell |
| --- | --- | --- | --- |
| default, 1280×720 | 120 (24 rows × 5) | 13,091 (36,528 B row + 84 layouts × 18,267 B) | **575** (69,024 B row, 0 layouts) |
| fhd, 1920×1080 | 185 (37 × 5) | 12,363 (40,448 B + 123 × 18,267 B) | **471** (87,296 B, 0 layouts) |
| uhd-192dpi, 3840×2160 at 192 DPI | 185 (the same 1920×1080 DIPs) | 12,363 | **471** |

What the cell counts mean:
- Cells with a captured run are the distinct values the last paint drew: 84 (default) and 123 (fhd). Kind and Owner
  repeat across rows and share an entry.
- Divided by cells with a run instead of visible cells, the row is 821 B (default) and 710 B (fhd).
- Default row breakdown with runs: table 24,576 B (256 entries × 96 B), key strings 11,638 B, runs and spares 31,984 B.

A refused cell (a colour font, an underline, an inline object, a drawing effect, sideways text) keeps its layout, so the
counter counts it at 18,267 B. `FX9` has none. The receipt reports `refusedCells` beside the line. In the `Grid` scene of
the tests, one emoji cell out of 29 is refused.

### Cross-check: steady-state live busy heap after the phases

`FX9` default, hardware, same binary, separate processes, no hide (`--experiment-grid-glyph-runs`, removed before the
commit; logs `experiment-1.log` and `experiment-4.log`).

| Run | Layout cells (B) | Glyph-run cells (B) |
| --- | --- | --- |
| before the spare pool, 1 | 23,758,013 | 22,354,711 |
| before the spare pool, 2 | 23,758,796 | 22,356,016 |
| before the spare pool, 3 | 23,749,698 | 22,351,469 |
| before the spare pool, 4 | 23,750,866 | 22,350,873 |
| with the spare pool (final), 1 | 23,735,535 | 22,257,061 |
| with the spare pool (final), 2 | 23,728,018 | 22,252,579 |
| with the spare pool (final), 3 | 23,731,806 | 22,250,283 |
| with the spare pool (final), 4 | 23,728,509 | 22,261,692 |

With the final code, the glyph-run cells hold 1.47 MB less, about 17.5 KB per cell with a run.

The fhd variant (one run each): layouts 25,333,893 B against runs 23,172,975 B. Private bytes and the heaps' committed
size vary by 2 to 6 MB from run to run, so they are not used to judge.

### Hide and show, ten cycles

Each sample is taken after a frame and a tracker sweep. Logs: `experiment-2.log` (unswept), `experiment-3.log` and
`experiment-4.log` (swept).

| Cycles 2 to 10, final code | Layout cells (B) | Glyph-run cells (B) |
| --- | --- | --- |
| hidden, busy | 20,591,772 | 20,599,791 |
| shown, busy | 22,204,282 | 20,724,937 |
| shown minus hidden | **1,612,510** | **125,146** |

Both series are flat from the second cycle on: the first hidden sample is 20,848 B above the later ones in both modes,
and nothing grows per cycle in either mode.

What a show re-creates with runs (125,146 B):
- the cells' own runs and spares: 31,984 B;
- the table: 24,576 B;
- the key strings: 11,638 B;
- the remaining 56,948 B is not attributed to a cache by this measure: it is heap the show's frame adds outside the
  Grid's registry row.

Neither 125,146 B nor 69,024 B divided by cells is the gate's figure: the gate counts what stays retained, and the
registry row (69,024 B) is that part.

Without sweeps (`experiment-2.log`), both modes grow by exactly 1,595,927 B per cycle. The cause is the fixture runner's
`ResourceLifetimeTracker` (`src/Support/WorkCounters.h`): it keeps every layout created since its last sweep alive, and
only the counted steps sweep.

### The old probe figure, kept for the record

The old `per-grid-cell` counter took the heap across one hide and a one-frame re-show, unswept, per cell entry. With the
base binary and with this binary before the probe fix:

| `FX9` (hardware) | Before (`41b11b91e`, layouts) | Glyph runs, unswept probe |
| --- | --- | --- |
| default | 17,634 B (1,481,323 B over 84 layouts) | 27,835 B (2,338,187 B over 84 cells) |
| rows-1m | 17,635 B | 27,870 B |
| fhd | 17,854 B (2,196,108 B over 123) | 25,234 B (3,103,893 B over 123) |
| uhd-192dpi | 17,854 B | 25,234 B |

This figure counts the layouts the tracker keeps alive. It rose with glyph runs although the cells hold far less,
because the runs' rebuild creates and releases each layout while the tracker still holds it. The probe now sweeps before
every sample and records the second of two hide-and-show cycles (`gridCellRelease.rebuiltHeapBytes`): 1,612,510 B with
layouts and 125,146 B with runs.

W9.1's finding that hiding a Grid returns about 3 KB of the 250 KB its cells added rests on the unswept probe, and is
understated. The swept probe now returns 3,120,437 B on the first hide of `FX9` default with layout cells (84 layouts),
and 1,645,601 B with glyph-run cells. Those figures include the first cycle's cache fill and the other controls'
release on the hiding frame. On W9.1's own scene (`FX5`, 12 layout cells) the swept hide returns 217,472 B against
217,248 B rebuilt ([W9.5](../W9.5/README.md#the-w91-hide-figure-re-measured)).

Bytes per cell do not depend on the row count:
- default (100,000 rows): 575 B per visible cell (69,024 B row);
- rows-1m (1,000,000 rows), same screen: 578 B (69,440 B row). The 416 B more are the key strings of the other row
  values.

Other fixtures, x64 Release on WARP:
- `FX5`: 157 B per visible cell (12 cells from runs), and its W9.4 exception is deleted;
- `FX13`: the line reads "not measured", because the probe finds no visible Grid after its last phase.

## 2. Performance: the work of a scroll frame

`FX9` default, WARP, x64 Release, grid phase of 1,200 frames, the same binary with and without glyph-run cells
(`TestFx9GlyphRunCells`). WARP and hardware give the same counts.

| Counter over the scroll | Layout cells | Glyph-run cells |
| --- | --- | --- |
| text layouts created | 10,800 | 10,800 |
| Direct2D draw calls | 380,400 | 380,400 |
| `DrawTextLayout` for cells | 144,000 | 0 |
| `DrawGlyphRun` for cells | 0 | 144,000 |
| glyph-run captures | 0 | 10,800 |
| C++ allocations | 119,314 | 119,368 |

The C++ allocations are not unchanged; they grow once:
- the 54 extra allocations happen while the empty spares fill (two blocks per run object, at most 64 objects);
- the last quarter of the scroll allocates exactly as layout cells do, and so does every frame after the fill;
- this was accepted as a reading made during the implementation, not by the developer: the rule is about per-frame work,
  and the one-time growth is recorded here and in the plan record.

The test asserts at most 2 × 64 more over the scroll and none more in its last quarter.

The capture does not cost more per newly shown row than the layout it replaces saved. Each new value creates the one
layout it created before, plus a capture: one `IDWriteTextLayout::Draw` into the private renderer and a copy of about
6 bytes a glyph into reused storage.

Frame CPU was not judged: the machine was busy. On a quiet machine, run the embedded timing method of `W0.2` (it never
changes the power scheme) with the base binary and with this one:

```
DxUi.EmbeddedTests.exe --timing-method <out.json> FX9 Dirty Hardware auto 1000 2000
```

## 3. Pixels

`TestGridGlyphRunsMatchDrawTextLayout`, WARP. The comparison: glyph runs drawn with the chosen snapping and clip against
the same layout drawn with `DrawTextLayout(CLIP | ENABLE_COLOR_FONT)`.

The cases: Latin, trailing-aligned Latin, Arabic and Hebrew with digits, CJK through font fallback, combining marks,
and Devanagari and Thai fallback fonts. Each is drawn at 96, 144 and 192 DPI, with ClearType on an opaque target and
grayscale on a premultiplied one. Each case has 16 boxes at fractional origins, half of which the text overflows.

| Form | Differing pixels over all 36 cases | Largest level difference | Displaced cases |
| --- | --- | --- | --- |
| **y snapped, per-primitive clip (chosen)** | **0** | **0** | 0 |
| y snapped, aliased clip | 1,347 | 116 | 0 |
| y snapped, no clip | 17,755 | 255 | 0 |
| x and y snapped, per-primitive clip | 241,038 | 128 | 0 |
| unsnapped, per-primitive clip | 119,812 | 255 | 0 |

Every case of the chosen form has 0 differing pixels. The capture is DPI-free, so the 144 and 192 DPI cases replay a
96 DPI capture against a layout drawn at that DPI.

`TestGridSceneGlyphRunCells`: an embedded `Grid` scene in those scripts, with a narrow overflowing column, a refused
emoji cell and a caption over the retained bound, drawn with and without glyph-run cells. Results at 96, 144 and 192 DPI:
- 0 differing pixels;
- the same tooltips and the same `IsFocusedCellClipped` answers;
- hover and focus build no layout.

Two more checks of the pixels:
- The incremental-versus-fresh oracle (`--test-incremental-parity`, x64 Release, WARP) has 0 differences in every
  script. Both scenes draw the new way, so this proves consistency, not parity.
- Gallery: `gallery.ps1 -Configuration Release -Scale 100,150,200 -Tiles 'Grid'`, before (base binary) and after.
  `-CompareBefore` / `-CompareAfter` finds 15 of 15 `grid-cell-variants` tiles identical, in every theme at 100%, 150%
  and 200%. No tile changed, so none is kept here.

## Files

- [`receipts/FX9`](receipts/FX9/README.md): `FX9` default and fhd on hardware, with draw calls, written by
  `./performance-fixtures.ps1 -Fixture FX9 -Variant <variant> -Adapter Hardware -FixtureHost Embedded -CountDrawCalls
  -OutputRoot Measurements/PerformanceAndMotion_2026-11-13/W9.4/receipts`.
  - The rows-1m and uhd-192dpi figures above come from receipts of the same binary written by
    `DxUi.EmbeddedTests.exe --fixture-receipt`; they are not kept, at 7.6 MB each.
  - Neither are the base binary's receipts, which carry the old probe figures, because they have no input hashes.
- The experiment logs named above are not committed either: the numbers are copied here.
