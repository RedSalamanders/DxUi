# W10.1 One virtualizer

Plan item `W10.1` of the [performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md).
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
- Source: branch `pm/w10-1-closing` at `985a338db` (the item's code is the merge `a43c90c02`; the one change since is the
  fixture's additional `shown-trimmed` memory sample; the receipts record `sourceDirty: false`), x64 Release (MSVC 19.52.37025), Windows build 26300, AMD Ryzen 9 9950X3D.
- Hardware rows: NVIDIA GeForce RTX 5080, driver 32.0.16.2147. WARP rows: WARP 10.0.26100.10068.
- Host: the embedded host (no window, no swap chain). Every run is one fresh process.
- The machine was shared with other workers' builds (each receipt records the host-idle figure of the second before its run). Counters and allocation counts do not depend on load; no time is given in this folder.
- `FX9` has no timing in these receipts (`timing: not measured`).

## Receipts

Six receipts, as `performance-fixtures.ps1` wrote them (not edited by hand; each is `fx9-<variant>-embedded-<adapter>-x64-release.json`),
and the output of the three counter tests of the item. Files in `repeat/` are a second hardware run of each variant,
taken to see the noise of the memory figures (section 3); a third hardware run is kept under `.build` only. The three
counter logs were taken on `a43c90c02`; the code they exercise is unchanged since (only the fixture's sampling changed).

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
(`memory.samples`, `at: "phase"`), after the run's resource tracker was swept. The gate figure is taken after the last
phase (`tree-keys`, after the `Grid` and the `Tree` were each scrolled for 1,200 frames). Since the first version of this
folder the fixture takes one more sample, `shown-trimmed`, directly after that last phase and before anything else
happens to the scene: the application's immediate context is cleared and `IDXGIDevice3::Trim` is called on the
fixture's device, then it samples exactly as the other samples do (`Embedded.Tests.PerformanceFixtures.h`, "W10.1").
The `phase` samples are untrimmed: on a hardware adapter the driver keeps freed textures in a pool until a Present or a
Trim, and the embedded host presents nothing. The `hidden-application-trim` sample (W9.2) trims too, but after the view
was hidden, so it is not the scene's steady state.

All receipts here come from `985a338db` (the fixture change), `sourceDirty: false`. The work counters of these receipts
are identical, series by series, to those of the first version of this folder (compared for all six; 0 differences),
and `trackedLiveBytes` is the same to the byte. The runs: WARP once, the RTX 5080 three times (`fx9-*-hardware-*` is run
1, `repeat/` is run 2; run 3's raw receipts are kept under `.build` only: its numbers are in the table).

### 3a. Trimmed, shown (`shown-trimmed`), the gate's reading on hardware

`privateBytes` of the sample, each 1,000,000-row variant against `default` (100,000 rows) of the same run. The heap-walk
live bytes and the tracked bytes of the same sample follow.

| Adapter | Run | `default` private | `rows-1m` private | diff | `rows-1m-lean` private | diff | Within 1% |
| --- | --- | --- | --- | --- | --- | --- | --- |
| RTX 5080 | 1 | 81,776,640 | 81,084,416 | -0.85% | 80,441,344 | **-1.63%** | `rows-1m` yes, lean **no** |
| RTX 5080 | 2 | 80,793,600 | 81,903,616 | **+1.37%** | 82,300,928 | **+1.87%** | **no**, **no** |
| RTX 5080 | 3 | 79,994,880 | 80,711,680 | +0.90% | 79,785,984 | -0.26% | yes, yes |
| WARP | 1 | 39,272,448 | 38,522,880 | **-1.91%** | 36,548,608 | **-6.94%** | **no**, **no** |

| Adapter | Run | heap-walk live bytes: `default` | `rows-1m` | diff | `rows-1m-lean` | diff | tracked bytes: `default`, `rows-1m`, `rows-1m-lean` |
| --- | --- | --- | --- | --- | --- | --- | --- |
| RTX 5080 | 1 | 15,936,477 | 15,914,667 | -0.14% | 15,914,777 | -0.14% | 123,714; 124,130 (+0.34%); 124,114 (+0.32%) |
| RTX 5080 | 2 | 15,913,443 | 15,954,675 | +0.26% | 15,949,501 | +0.23% | same |
| RTX 5080 | 3 | 16,001,697 | 15,953,867 | -0.30% | 15,914,169 | -0.55% | same |
| WARP | 1 | 12,097,146 | 12,528,401 | **+3.56%** | 12,581,160 | **+4.00%** | same |

**Verdict, stated plainly.**
- Trimmed `privateBytes` on the RTX 5080: **the 1% clause is NOT met.** 3 of the 6 comparisons are outside 1% (-1.63%,
  +1.37% and +1.87%; the other three, -0.85%, +0.90% and -0.26%, are inside), and the sign changes from run to run:
  the three runs of the 100,000-row variant alone span 79,994,880 to 81,776,640 bytes (2.2%), more than the gate's width.
  This reading cannot show 1% on this machine, trimmed or not; the difference is not a function of the row count (the
  1,000,000-row runs are below in run 1 and above in run 2).
- Trimmed `privateBytes` on WARP: **not met** (-1.91% and -6.94%, one run). WARP's `Trim` also changes what the process
  holds (the same variant's untrimmed sample is 93 to 186 MB, the trimmed one 37 to 39 MB), and the one WARP run of
  `default` is the odd one of the untrimmed set (see 3b).
- Heap-walk live bytes (trimmed): **met on the RTX 5080** in all three runs (at most 0.55%); **not met on WARP** in the one
  run (+3.56% and +4.00%; `default` held 12.10 MB, the others 12.5 to 12.6 MB). I did not find the cause of the WARP
  difference; the untrimmed WARP heap figures of the first version of this folder were within 0.3% (3b).
- `trackedLiveBytes` (the C++ bytes the library, the models and the fixture allocate since the scene build): **met** on
  both adapters, in every run: +0.34% and +0.32%. This is the only reading that does not depend on the driver, the
  process or the platform heap; the folder does not attribute the 416 B.

### 3b. Untrimmed, as before (`phase` sample after `tree-keys`), private bytes against `default`

| Adapter | Run | `default` | `rows-1m` | diff | `rows-1m-lean` | diff |
| --- | --- | --- | --- | --- | --- | --- |
| RTX 5080 | 1 | 84,889,600 | 84,393,984 | -0.58% | 83,542,016 | -1.59% |
| RTX 5080 | 2 | 83,365,888 | 85,037,056 | +2.00% | 85,381,120 | +2.42% |
| RTX 5080 | 3 | 82,935,808 | 84,267,008 | +1.61% | 83,533,824 | +0.72% |
| WARP | 1 | 185,982,976 | 93,212,672 | -49.88% | 93,106,176 | -49.94% |

The first version of this folder (source `a43c90c02`, no `shown-trimmed` sample) measured, untrimmed: RTX 5080
-0.06% / -2.52% and -1.66% / -3.00% (runs 1 and 2); WARP -0.34% / +0.88%. The WARP `default` run above (186 MB, twice
the 93 MB of the other WARP runs) is an outlier I did not investigate: the heap-walk live bytes of that sample are also
about twice (-49.8% for the 1,000,000-row variants against it). Heap-walk live bytes, untrimmed, RTX 5080: -0.11% and
-0.11%, +0.22% and +0.19%, -0.26% and -0.48%: within 1%.

### 3c. After the view is hidden and the application trims (`hidden-application-trim`)

| Adapter | Run | `default` private | `rows-1m` | diff | `rows-1m-lean` | diff | tracked bytes |
| --- | --- | --- | --- | --- | --- | --- | --- |
| RTX 5080 | 1 | 82,034,688 | 80,633,856 | -1.71% | 80,187,392 | -2.25% | 13,956 all |
| RTX 5080 | 2 | 79,114,240 | 82,710,528 | +4.55% | 81,866,752 | +3.48% | 13,956 all |
| RTX 5080 | 3 | 79,626,240 | 80,707,584 | +1.36% | 80,560,128 | +1.17% | 13,956 all |
| WARP | 1 | 32,829,440 | 32,608,256 | -0.67% | 31,891,456 | -2.86% | 13,956 all |

First version of this folder (previous receipts, same sample): RTX 5080 run 1 -0.41% / -0.84% (75,976,704; 75,665,408;
75,337,728), run 2 +0.23% / -1.55% (77,471,744; 77,651,968; 76,271,616); WARP +13.34% / +15.04% (31,379,456; 35,565,568;
36,098,048); heap-walk live bytes in that sample: all within 0.6%. That earlier table is superseded by the receipts in
this folder (the receipts were replaced), so its numbers are reproduced here only.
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
