# W10.1 One virtualizer

Plan item `W10.1` of the [performance and motion plan](../../../Specs/Plans/WIP/PerformanceAndMotion_2026-11-13.md).
The contracts are [Core_PerformanceAndResources.md](../../../Specs/Core/Core_PerformanceAndResources.md) (the work
counters, `lists.listExtentsSteps`, and the `FX9` hover paragraph) and
[UI_ControlsAndLayout.md](../../../Specs/UI/UI_ControlsAndLayout.md) (the `Grid`'s hover repaint and list extents).

This folder holds the evidence of the item's gate, measured on its final code:

> `FX9` 1,000,000-row `Grid`: `G2` and `G3` on a hover change; resident bytes within 1% of the 100,000-row run; `G6`
> 0 missed frames on hardware; `FX4` menu and `FX9` `Tree` run on the same primitive.

By the developer's decision of 9 December 2026, `G3` on a hover change counts the library's own allocations and is
measured on the `FX9` variant `rows-1m-lean`, whose model writes its cells without allocating (once their strings have
grown). The variant `rows-1m` (the same 1,000,000 rows over the allocating model) is given for information.

Environment:
- Source: branch `pm/w10-1-closing` at `a43c90c02` (a merge of the item's slices; the receipts record
  `sourceDirty: false`), x64 Release (MSVC 19.52.37025), Windows build 26300, AMD Ryzen 9 9950X3D.
- Hardware rows: NVIDIA GeForce RTX 5080, driver 32.0.16.2147. WARP rows: WARP 10.0.26100.10068.
- Host: the embedded host (no window, no swap chain). Every run is one fresh process.
- The machine was shared with other workers' builds (the receipts record 39% and 100% busy for the host-idle second
  before the `rows-1m-lean` runs). Counters and allocation counts do not depend on load; no time is given in this folder.
- `FX9` has no timing in these receipts (`timing: not measured`).

## Receipts

Six receipts, as `performance-fixtures.ps1` wrote them (not edited by hand; each is `fx9-<variant>-embedded-<adapter>-x64-release.json`),
and the output of the three counter tests of the item. Files marked `repeat/` are a second hardware run of each variant
taken to see the noise of the memory figures (section 3).

```
./test.ps1 -Configuration Release -Suites Grid -SkipTooling        # builds the tip and proves it: PASS
./test.ps1 -Configuration Release -Suites Embedded -SkipTooling    # PASS
./performance-fixtures.ps1 -Fixture FX9 -Variant default      -Adapter Warp     -FixtureHost Embedded -Configuration Release -SkipBuild
./performance-fixtures.ps1 -Fixture FX9 -Variant rows-1m      -Adapter Warp     -FixtureHost Embedded -Configuration Release -SkipBuild
./performance-fixtures.ps1 -Fixture FX9 -Variant rows-1m-lean -Adapter Warp     -FixtureHost Embedded -Configuration Release -SkipBuild
./performance-fixtures.ps1 -Fixture FX9 -Variant default      -Adapter Hardware -FixtureHost Embedded -Configuration Release -SkipBuild
./performance-fixtures.ps1 -Fixture FX9 -Variant rows-1m      -Adapter Hardware -FixtureHost Embedded -Configuration Release -SkipBuild
./performance-fixtures.ps1 -Fixture FX9 -Variant rows-1m-lean -Adapter Hardware -FixtureHost Embedded -Configuration Release -SkipBuild
```

The script writes into `Measurements/PerformanceAndMotion_2026-11-13/FX9/`; these six were written with
`-OutputRoot .build/w10-1-closing/receipts` and copied here unchanged. `default` is 100,000 rows at 1280x720, `rows-1m`
and `rows-1m-lean` are 1,000,000 rows at 1280x720.

```
.build/x64/Release/DxUi.EmbeddedTests.exe --test-grid-hover-rows          # counter-grid-hover-rows.log
.build/x64/Release/DxUi.EmbeddedTests.exe --test-grid-hover-allocations   # counter-grid-hover-allocations.log
.build/x64/Release/DxUi.EmbeddedTests.exe --test-grid-cut-regions         # counter-grid-cut-regions.log
```

The `Grid` cells asked per hover step (not a counter of the receipt) come from `--test-grid-hover-rows`, which plays
the same hover phase on `rows-1m-lean` with the frame verifier off.

Work counters of the hardware and the WARP receipts of one variant are identical, series by series, in every phase
(compared: every series of every phase of all three variants; 0 differences). Only the memory and video-memory figures
differ between adapters.

## 1. `G2` on a hover change

`G2`: `Paint` executions per dirty frame on one hover change; restated on 24 November 2026 as "per repainted rectangle,
only the changed control, its ancestors and the controls whose declared paint reach meets the rectangle".
`FX9`'s `hover` phase: 20 frames, the pointer moves between two `Grid` rows 40 DIP apart. Step 1 moves the pointer from
the `Tree` onto the `Grid` and is a whole frame; steps 2 to 20 are the hover changes between two rows. Figures per step
after the first, identical on WARP and on the RTX 5080 and in every one of the 19 steps (min = max):

| Counter per hover step | 1,000,000 rows (`rows-1m`) | 1,000,000 rows (`rows-1m-lean`) | 100,000 rows (`default`) | First step (any variant) |
| --- | --- | --- | --- | --- |
| `frame.paintExecutions` | 2 | 2 | 2 | 3 |
| `frame.paintRegionFull` | 0 | 0 | 0 | 1 |
| `frame.pixelsPainted` (of 921,600) | 45,920 | 45,920 | 45,920 | 921,600 |
| `text.gridCellGlyphRunDraws` | 10 | 10 | 10 | 120 |
| `Grid` cells asked (`--test-grid-hover-rows`) | 12 (10 cells and 2 queries of the hovered cell) | 12 | not played | 122 before slice E (Debug) |

Source: the `hover` phase `series` of `fx9-rows-1m-*`, `fx9-rows-1m-lean-*` and `fx9-default-*` receipts, and
`counter-grid-hover-rows.log` (`Grid cells asked 12, Tree rows asked 0`, steps 1 to 19 of its own run).

Met: the hover repaints the row left and the row entered (45,920 pixels, 5% of the view), paints the root and the
`Grid` only (the `Tree` is neither painted nor asked for a row), and the counts do not change from 100,000 to
1,000,000 rows. The gate's `G2` clause is met on both adapters.

## 2. `G3` on a hover change

`G3`: allocations per dirty frame, target 0. Counted by the allocation counter of `W0.1` (`cppAllocations`); the
fixture's `model.cellDataAllocations` and `model.treeItemAllocations` give the models' share, the library's share is the
rest. Steps 2 to 20 of the `hover` phase:

| Allocations per hover step | `rows-1m-lean` (the gate's variant) | `rows-1m` (information) | `default`, 100,000 rows (information) |
| --- | --- | --- | --- |
| `cppAllocations`, all | 0 | 8 | 8 |
| of which the `Grid` model (`model.cellDataAllocations`) | 0 | 8 | 8 |
| of which the `Tree` model (`model.treeItemAllocations`) | 0 | 0 | 0 |
| the library's own (all less both models) | **0** | 0 | 0 |
| First step (whole frame): all / `Grid` model / `Tree` model | 27 / 0 / 26 (one brush created) | 101 / 74 / 26 | 101 / 74 / 26 |

Identical on both adapters. `--test-grid-hover-allocations` (Release, `counter-grid-hover-allocations.log`) prints
"0 DxUi, 0 Grid model and 0 Tree model C++ allocations" for steps 1 to 19 of `rows-1m-lean`.

Met: 0 allocations of the library on a hover change after the first step, on `rows-1m-lean`. The first step allocates
(the pointer enters the `Grid` from the `Tree`: the `Tree` model's 26 rows and one brush); the gate is the hover change.
The regular variant's 8 allocations per step are all the `Grid` model's own (`model.cellDataAllocations` 8: its
`std::format` calls), so the library's share is 0 there too.

## 3. Resident bytes, 1,000,000 rows against 100,000 rows

The gate: within 1% of the 100,000-row run. The fixture samples memory after each phase's last step
(`memory.samples`, `at: "phase"`), after the run's resource tracker was swept. The gate figure is the sample after the
last phase (`tree-keys`, after the `Grid` and the `Tree` were each scrolled for 1,200 frames), so it is what the scene
holds after it has scrolled a list of that many rows. Four figures of that sample:

| Figure of the sample after `tree-keys` | `default` (100,000) | `rows-1m` | difference | `rows-1m-lean` | difference |
| --- | --- | --- | --- | --- | --- |
| `trackedLiveBytes` (live C++ bytes since the scene build: the library, the models and the fixture; counted by the `operator new` of the test), both adapters | 123,714 | 124,130 | +416 B, +0.34% | 124,114 | +400 B, +0.32% |
| `heap.total.liveBytes` (heap walk), WARP | 69,198,645 | 69,010,561 | -0.27% | 69,266,160 | +0.10% |
| `heap.total.liveBytes` (heap walk), RTX 5080 | 18,094,231 | 18,011,779 | -0.46% | 18,161,175 | +0.37% |
| `privateBytes`, WARP | 93,716,480 | 93,401,088 | -0.34% | 94,539,776 | +0.88% |
| `privateBytes`, RTX 5080 (not trimmed) | 85,139,456 | 85,090,304 | -0.06% | 82,997,248 | **-2.52%** |
| `privateBytes`, RTX 5080, second run (`repeat/`, not trimmed) | 85,901,312 | 84,471,808 | **-1.66%** | 83,324,928 | **-3.00%** |

Which figure is which:
- `trackedLiveBytes` is the memory that depends on the row count if anything does: it is deterministic (the same
  to the byte on both adapters and in both runs), it counts what the library and the models allocate, and it is
  independent of the driver. The 1,000,000-row run holds 416 B more than the 100,000-row one (this folder does not
  attribute the 416 B): within 1%.
- `heap.total.liveBytes` is the walk of the process heap (`Support.Tests.HeapWalk.h`): it also holds the test's
  and the platform's allocations (WARP's own heap use is in it: 69 MB on WARP against 18 MB on the RTX 5080). Within 1%
  on both adapters.
- `privateBytes` is the process's committed private memory, which on a hardware adapter includes the driver's
  pool of freed textures. **The fixture does not call `IDXGIDevice3::Trim` before its phase samples** (the embedded host
  presents nothing, so nothing returns the driver's pool); it calls it once, after hiding the view, for the
  `hidden-application-trim` sample (`gpu.context->ClearState(); applicationDevice3->Trim()` in
  `Tests/Embedded/Embedded.Tests.PerformanceFixtures.h`). The hardware `privateBytes` rows above are therefore **not
  trimmed**, and they move by about 1 to 2 MB from run to run on the same variant (`default`: 85,139,456 and
  85,901,312; the process was 1.2 MB lower already at its `device` sample for `rows-1m-lean`, 69,480,448 against
  70,717,440). The `hidden-application-trim` sample (after the view was hidden, so not the scene's steady state) gives
  -0.41% and -0.84% in the first hardware run, and +0.23% and -1.55% in the second.

Verdict, stated by figure: **met** on `trackedLiveBytes` (both adapters) and on the heap walk (both adapters) and on
`privateBytes` on WARP; **not met on the hardware adapter's untrimmed `privateBytes`**: `rows-1m-lean` is 2.52% and 3.00%
below `default`, and `rows-1m` 1.66% below it in the second run. The 100,000-row run itself varies by 0.9% between its two
hardware runs, and the 1,000,000-row runs are the lower ones, so this is the driver's pool and not a cost of the row
count: a gate read as `privateBytes` on hardware needs a probe that trims before it samples (the
`--measure-text-layout-bound` probe of `W6.5` does), which this fixture does not do and this item does not change.

## 4. `FX4` menu and `FX9` `Tree` on the same primitive

From the code (`src/Support/ListExtents.h`, `src/Foundation/ListExtents.cpp`; line numbers of this commit):

| Control | Where it uses `Detail::ListExtents` |
| --- | --- |
| `Tree` | `src/Controls/DxUi.Tree.cpp:89` (`TreeRows`), `:103-117` (`TreeVisibleSpan`: `rows.ItemsIn`), `:984`, `:1691`, `:2970`, `:3444`, `:3560`, `:4436`, `:4676` |
| `Grid` | `src/Controls/DxUi.Grid.cpp:980` (`GridRowExtents::list`), `:1052` (built from the visible items), `:7534` (`rows.list.ItemAt`, hit testing), `:8990` (`rows.list.ItemsIn`, the rows in view) |
| Menu popup | `src/Controls/DxUi.Menu.cpp:1001` (`Detail::ListExtents rows`), `:1165` (`rows = Detail::ListExtents(itemCount, itemHeightDip)`, then one exception per separator or header) |
| `ComboBox` popup | `src/Controls/DxUi.ComboBox.cpp:102` (`MakeComboPopupRows`), `:108-136` (extent, shown rows, thumb ratios, clamp), `:821`, `:952`, `:1551`, `:2950`, `:2981`, `:3092`, `:3173`, `:3226` |

From the receipts: `lists.listExtentsSteps` (the search steps of the private list extents, counted inside the primitive)
is the same in all six receipts: `hover` 81, `grid` 4,800 (one scroll step of the `Grid` costs 4 steps, at 100,000
and at 1,000,000 rows alike: the `Tree` is not scrolled in this phase), `tree` 1,202, `tree-keys` 24. So the `FX9` `Grid` and
`Tree` both run on the primitive, and their cost does not grow with the row count.

`FX4` (the menu): **NOT MEASURED here.** The committed receipt
`Measurements/PerformanceAndMotion_2026-11-13/FX4/fx4-default-window-interactive-x64-release.json` was taken on
3 December 2026 at `de25e5526`, before the menu moved onto the primitive, and shows `lists.listExtentsSteps` 0 in every
phase. A menu of rows without exceptions makes no search step even on the primitive (steps count the binary search over
the exceptions), so a new receipt would not show the primitive in that counter either. A new receipt takes the foreground
and needs the person at the desktop to agree: `./performance-fixtures.ps1 -Fixture FX4 -Interactive -Replace`. For the
menu and the `ComboBox` popup the evidence is the code above and the Release `Grid` and `Embedded` suites, which pass.

## 5. `G6`: 0 missed frames on hardware

Not in this folder: it is a judged run on hardware, made later (`performance-timing.ps1`, which switches the power plan,
and `performance-scroll.ps1`, which shows a window; neither was run for this folder).
