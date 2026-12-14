# W7.5 Tables: receipt

Plan item `W7.5` of [the performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md),
budget `G12`, fixture `FX8`.

- Scenario: `FX8` (`Tests/Embedded/Embedded.Tests.PerformanceFixtureFx8.h`) through `RichTextEditor` on the embedded host,
  each step settled through every owner turn of its preparation. Variants `default` and `full` (Subtle presentation: a
  25x5 and a 200x5 table, 832 and 6,523 source units) and `plain` and `plain-full` (the same documents in the Default
  presentation, added by this item). Counters per step, maximum over the phase's steps.
- Gate test: `Embedded.Tests.TablesFx8.h` (`DxUi.EmbeddedTests.exe --test-tables`; `DXUI_FX8_TABLES_FULL=1` adds the full
  variants).
- Build profile: x64 Debug (counters are exact work counts and do not depend on the profile; the gate also ran in
  Release and ASan Debug, see the item's report). Adapter: none needed (counters only; the embedded runner renders on
  WARP).
- Before: base `41b11b91e` with only the three counters added (`rich.tableProbeLayouts`, `rich.tableCellLayouts`,
  `rich.tableReuseUnitsCompared`). After: the item's commit, rebased on `f926b159e`.

## Per step outside the table (prose insert, Enter, insert in the fence, insert next to the table, insert in a formula)

| Variant | Measurements before | after | Cell layouts before | after | Units compared before | after |
|---|---:|---:|---:|---:|---:|---:|
| default (Subtle, 25x5) | 130 | 0 | 0 | 0 | 104,000 | 832 |
| full (Subtle, 200x5) | 1,005 | 0 | 0 | 0 | 6,523,000 | 6,523 |
| plain (Default, 25x5) | 0 | 0 | 0 | 0 | 108,160 | 832 |
| plain-full (Default, 200x5) | 0 | 0 | 0 | 0 | 6,555,615 | 6,523 |

Arrow keys: 0 of each, before and after.

## Per width step (30 steps)

| Variant | Measurements before | after | Cell layouts before | after |
|---|---:|---:|---:|---:|
| default | 130 | 0 | 125 | 125 |
| full | 1,005 | 0 | 1,000 | 1,000 |
| plain | 0 | 0 | 130 | 130 |
| plain-full | 0 | 0 | 1,005 | 1,005 |

The drawn cells are laid again at their new widths: changing a layout's width costs as much as creating it on this
Windows build (`W6.1`). In the Subtle presentation the five cells that own a column's widest probe take it instead.

## Warm-up (four steps, the first load)

| Variant | Measurements before | after |
|---|---:|---:|
| default | 260 | 130 |
| full | 2,010 | 1,005 |

The fixture's warm-up prepares twice (the second time after the images arrive); the second preparation now carries.

## What was already true

Drawn cell layouts per edit outside the table were already 0 before the item (the cells were reused); the plan's
"about R·C layouts per prose edit" was the width-independent measurements alone. Units compared: one comparison of the
whole table per cell before (the plan estimated 44 MiB per keystroke for a 44 KiB table; `FX8`'s table is 6,523 units,
so 6.5 million units, about 12.4 MiB, per keystroke).

Logs (not retained in the repository): `.build/W7.5/before-test-tables.log`, `.build/W7.5/after-test-tables-debug.log`,
`.build/W7.5/after-test-tables-debug-full.log`.
