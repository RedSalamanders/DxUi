# W6.5 Glyph-run tier

Plan item `W6.5` of the [performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md),
entered on memory grounds by the developer's decision of 2 December 2026. The contract is
[Retained text glyph runs](../../../Specs/Core/Core_PerformanceAndResources.md#retained-text-glyph-runs).

The change: a string the host's text table retains (`DrawCenteredText` and the other host-aware replacements of
`DrawText`, plan item `W2.1`) keeps the glyph runs captured from its layout and releases the layout, when the layout
draws only plain outline glyph runs on one line. The capture and the draw are those of the `Grid`'s `W9.4` cells
(`src/Controls/DxUi.GridGlyphRuns.h`), generalised from a device context to any render target.

Environment:
- Source: branch `pm/w6-5-glyph-run-tier` on `main` `6af35f2a2`, x64 Release (MSVC 19.52.37025), Windows build 26300.
- Hardware rows: NVIDIA GeForce RTX 5080, driver 32.0.16.1714. WARP rows: WARP of the same Windows build.
- The machine was shared with other workers' builds: no timing here is judged.
- "Before" and "after" are the same binary: `layouts` turns the tier off (`Detail::SetTextGlyphRunsEnabledForTest(false)`,
  the same as `DXUI_TEXT_GLYPH_RUNS=0`), `runs` is the default.

## 1. Memory

Command, one process per line of [receipts/memory-probe.jsonl](receipts/memory-probe.jsonl) (three repetitions of the
eight combinations) and [receipts/memory-probe-variants.jsonl](receipts/memory-probe-variants.jsonl):

```
DxUi.EmbeddedTests.exe --measure-text-layout-bound FX12 2048 30 Warp|Hardware layouts|runs
DxUi.EmbeddedTests.exe --measure-text-layout-bound FX5 2048 30 Warp|Hardware layouts|runs
```

The probe plays the fixture's phases, draws 32 unchanged whole frames, flushes and calls `IDXGIDevice3::Trim` (the RTX
5080 driver pools freed textures until a present or a trim), and then reads the live heap (a walk of the process heaps)
before and after releasing the host's table. That difference is what the table holds: its entries (2,048 × 128 B on
FX12), their key strings, and the layouts' DirectWrite storage or the captured runs.

| Fixture | Strings | Adapter | Layouts: heap held | Runs: heap held | Per string, layouts | Per string, runs |
| --- | --- | --- | --- | --- | --- | --- |
| FX12 default (1080p) | 1,014 | RTX 5080 | 18,203,544 B | 440,647 B | 17,952 B | 434 B |
| FX12 default (1080p) | 1,014 | WARP | 18,203,544 B | 440,647 B | 17,952 B | 434 B |
| FX12 uhd-192dpi | 1,014 | both | 18,203,544 B | 440,647 B | 17,952 B | 434 B |
| FX5 default | 34 | RTX 5080 | 613,655 B | 14,951 B | 18,048 B | 439 B |
| FX5 default | 34 | WARP | 613,655 B | 14,951 B | 18,048 B | 439 B |
| FX12 form-layout-10k | 33 | both | 598,426 B | 15,479 B | 18,134 B | 469 B |

- The heap figures are identical to the byte in the three repetitions, on both adapters.
- Of FX12's 434 B per string, 176 B are the runs (the registry's resident bytes grow from 262,144 B to 440,608 B); the
  rest is the entry (128 B, with the table's empty ways shared out) and the key string.
- Every FX12 and FX5 string qualifies: 1,014 of 1,014 and 34 of 34 are held as runs.
- Private bytes of the process at the end of the run (not a gate figure, noisy within about 1 MB on FX5): FX12 default on
  WARP 57.2 to 58.6 MB with layouts, 36.1 to 38.6 MB with runs; on the RTX 5080 122.1 to 122.8 MB and 102.0 to 103.5 MB.
  FX12 uhd-192dpi: WARP 121.4 → 103.5 MB, RTX 5080 165.6 → 151.6 MB (one run each).

## 2. Allocations and work

`maxAllocationsInAPreparation` (the `W0.1` instrument, C++ allocations of one steady whole frame's preparation): FX12 0
with layouts and 0 with runs, FX5 2 and 2, on both adapters. The suite test `TestFx5GlyphRunSteadyFramesAllocateNothingMore`
holds this on FX5. A steady frame creates no layout, captures nothing and rebuilds nothing; FX12 draws 1,333 strings a
frame, all of them from runs.

## 3. Pixels

On WARP, byte for byte:
- `TestRetainedTextGlyphRunsDrawWhatDrawTextLayoutDraws` (Rendering suite): 112 cases at 96, 144 and 192 DPI on the
  embedded host. 91 held as runs (Latin, right-to-left, CJK, combining marks, Devanagari and Thai fallback; every
  alignment; a box the text fits and one it overflows; `kTextDrawOptions`, `CLIP` alone and no option) and 0 differing
  pixels per script on the frame that captures and on the retained frame. 11 refused and kept as layouts (colour emoji,
  two lines, trimming sign), 10 not captured (first drawn rotated or mirrored), 1 rebuilt for a rotation: 0 differing
  pixels, and the counters prove each fallback was taken.
- `TestRetainedTextLayoutsDrawWhatDrawTextDraws` (`W2.1`'s oracle): 1,782 cases, now 558 of the 1,044 retained draws per
  DPI from runs, identical to `DrawText` at 96, 120, 144, 168 and 192 DPI; on a native window with ClearType, 1,116 draws
  from runs, identical.

## 4. CPU (not judged)

The gate's CPU clause needs a judged run on a quiet machine. One unjudged dry run of the `W0.2` timing method per arm,
same binary, other workers building (other processes 5.7 to 12.1 logical processors busy):

```
DxUi.EmbeddedTests.exe --timing-method <out.json> FX12 Dirty Hardware|Warp none 1000 2000 share
(the layouts arm with DXUI_TEXT_GLYPH_RUNS=0 in the environment)
```

| Adapter | Preparation cycles, median per frame, layouts | Runs | Wall time per run |
| --- | --- | --- | --- |
| RTX 5080 | 57.5 M | 50.0 M | 12 to 14 s |
| WARP | 207.8 M | 208.8 M | 262 to 270 s |

NOT JUDGED: one run per arm on a busy machine. The judged commands are in the plan's record of `W6.5`.
