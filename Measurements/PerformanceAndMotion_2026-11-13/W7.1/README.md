# W7.1 block-shared Markdown and semantic storage: receipt

Plan item `W7.1` of the [performance and motion plan](../../../Specs/Plans/WIP/PerformanceAndMotion_2026-11-13.md).
Contract: [block-incremental semantic projection](../../../Specs/UI/UI_ControlsAndLayout.md#block-incremental-semantic-projection),
the incremental parse rules before it, and the rich-text counters of
[performance and resources](../../../Specs/Core/Core_PerformanceAndResources.md).

The change: a Markdown parse and a semantic publication each keep their source and records as one immutable block per
top-level block behind a two-level index. After an edit the parser parses a window of blocks and the semantic builder builds
the edited blocks; every other block, on both sides, is the previous parse's or publication's own, shared by pointer. A
keystroke no longer builds, copies or visits the document. Measured on `FX8` (a one-character insert, per step):
- Elements built: **2** against 1,712 on the 65,280-unit document (224 on the 7,936-unit one); display units written:
  **134** against 53,880 (prose insert).
- Elements and display units copied from the previous publication: **0**.
- `semanticBytesCopied` at most **12,376 B** and `markdownBytesCopied` at most **6,520 B** (24 KiB is the committed bound
  of each); Markdown source units copied at most the enclosing top-level block plus the next.
- Neither side falls back to a whole-document build or parse on any of these inserts.

The 24 KiB figures and every other bound are **committed for `FX8`**. They are not met at the editor's cap on a document of
the smallest blocks, for an insert in a list item of the derived list document, or for an edit inside a link reference
definition or a footnote label (section 4).

Environment:
- Source: this change on integration tip `865920871` (the parser's block storage); `after` below is the tree of the commit
  that adds this receipt. `before` is `67f4761aa`, the parent of the item's first commit `50e81ed63`. Plan item `W7.2`
  (incremental parse reuse) landed between them, so `before` parses the whole text on every edit; the parser's counters did not
  exist there (section 2).
- Build: x64, MSVC 19.52.37032, Windows build 26300; Release and Debug. Adapter WARP ("Microsoft Basic Render Driver"
  10.0.26100.9818), hidden, embedded host; no hardware adapter was used.
- The machine was shared with other builds and tests: no wall time is judged; every counter and byte figure below is exact
  and deterministic.
- `before` was built in a separate worktree of `67f4761aa` with only the scripts' pins adjusted so that it builds here (the
  dependency baseline and the shared engine pin of this checkout); no product file differs from that commit.
- Raw evidence: [receipts](receipts/README.md).

## 1. The gate

Every line is asserted by the `Embedded` suite (`TestFx8RebuildsOnlyTheEditedBlock` in
`Tests/Embedded/Embedded.Tests.SemanticProjection.h`, `TestFx8BlockStorage` in
`Tests/Embedded/Embedded.Tests.MarkdownParseReuse.h`, and `TestSemanticProjectionPerInsertWorkAtCapacity` in the
`EditorControls` suite), at every step, on `FX8` default (7,936 units) and `FX8` full (65,280 units):
- the replay: 100 one-character inserts at each of the fixture's three sites (the first prose paragraph, the numbered code
  fence, next to the table) and its 10 Enter presses, on a `Document` with one parser and one `SemanticBuilder`, each bound
  taken from the publication it produced (the cuts of its block index) and from the parse before the edit;
- the fixture through the editor (`RichTextEditor`, WARP, embedded host): 40 prose inserts, 10 Enter presses, 30 fence
  inserts and 30 inserts next to the table, every step held to the replay's bound for the same step. `FX8` full is run
  through the editor in Release only (about 70 s in Debug); the replay covers its Debug run.

| Counter | Committed bound | `FX8` default, Release | `FX8` default, Debug | `FX8` full, Release | `FX8` full, Debug | Verdict |
| --- | --- | --- | --- | --- | --- | --- |
| elements built | at most the edited block's elements + 1 | 3 | 3 | 3 | 3 | met |
| elements copied | 0 | 0 | 0 | 0 | 0 | met |
| display units written | at most the edited block's display units | 1,490 | 1,490 | 12,990 | 12,990 | met |
| display units copied | 0 | 0 | 0 | 0 | 0 | met |
| `semanticBytesCopied` | at most 24 KiB (24,576 B) | 10,664 | 10,680 | 12,360 | 12,376 | met |
| `markdownBytesCopied` | at most 24 KiB beyond the rebuilt window | 3,496 | 3,536 | 6,472 | 6,520 | met |
| `markdownSourceUnitsCopied` | at most the enclosing block + the next | 1,501 | 1,501 | 13,001 | 13,001 | met |
| `markdownNodesCopied` | 0 | 0 | 0 | 0 | 0 | met |
| identity map nodes | 0 | 0 | 0 | 0 | 0 | met |
| semantic full builds | 0 | 0 | 0 | 0 | 0 | met |
| parser whole-text parses | 0 | 0 | 0 | 0 | 0 | met |
| map bytes at the cap | at most display text + spans (`TestSemanticProjectionPerInsertWorkAtCapacity`) | 192,666 against 192,666 | 192,666 against 192,666 | (one document at the cap, not per shape) | | met |

Maximum over the sites of the replay (prose, fence, next to the table, Enter) and the editor run, per step. The three bounds
that depend on the edited block, by site (measured maximum of 100 steps against the largest bound over those steps; the
bound is checked at each step, and the measured value reaches it at the last step because the block grows by one unit per
insert):

| `FX8` | site | steps | elements built | display units written | `markdownSourceUnitsCopied` |
| --- | --- | ---: | ---: | ---: | ---: |
| default | prose | 100 | 2 of 2 | 194 of 194 | 196 of 374 |
| default | fence | 100 | 2 of 2 | 1,490 of 1,490 | 1,501 of 1,681 |
| default | next to the table | 100 | 2 of 2 | 190 of 190 | 192 of 279 |
| default | enter | 10 | 3 of 3 | 135 of 135 | 141 of 316 |
| full | prose | 100 | 2 of 2 | 194 of 194 | 196 of 374 |
| full | fence | 100 | 2 of 2 | 12,990 of 12,990 | 13,001 of 13,181 |
| full | next to the table | 100 | 2 of 2 | 190 of 190 | 192 of 279 |
| full | enter | 10 | 3 of 3 | 135 of 135 | 141 of 316 |

The editor run, by phase (same form):

| `FX8` | site | steps | elements built | display units written | `markdownSourceUnitsCopied` |
| --- | --- | ---: | ---: | ---: | ---: |
| default | prose-insert | 40 | 2 of 2 | 134 of 134 | 136 of 314 |
| default | enter | 10 | 3 of 3 | 135 of 135 | 141 of 316 |
| default | fence-insert | 30 | 2 of 2 | 1,420 of 1,420 | 1,431 of 1,611 |
| default | table-insert | 30 | 2 of 2 | 120 of 120 | 122 of 209 |
| full | prose-insert | 40 | 2 of 2 | 134 of 134 | 136 of 314 |
| full | enter | 10 | 3 of 3 | 135 of 135 | 141 of 316 |
| full | fence-insert | 30 | 2 of 2 | 12,920 of 12,920 | 12,931 of 13,111 |
| full | table-insert | 30 | 2 of 2 | 120 of 120 | 122 of 209 |

The map line: `TestSemanticProjectionPerInsertWorkAtCapacity` (`EditorControls`, a 63,107-unit document with 804 elements and
342 top-level blocks) holds the map's bytes to at most its display text plus spans: **192,666 B against 192,666 B**
(Release and Debug; the former dense map was 1,328,608 B). Its per-insert figures there: elements built 3.0 (edited block
2.0), display units written 116.5 (edited block 116.5), identity map nodes 0.

Every line of the table is met on `FX8`. Each assertion fails when its bound is violated: for each counter the test was
run once with its bound lowered below the measured value (a bound of 0 cannot be lowered, so one unit was added to the
observed value instead), the run failed on that line, and the seam was removed before the commit
([negative-controls.txt](receipts/negative-controls.txt)).

## 2. Before and after

Per step, maximum over each phase's steps, `before` to `after`. `before` is `67f4761aa`; `not counted` means the counter
did not exist there. Its build rebuilt the whole document on every edit, so every element and display unit counted as
built and none as copied or shared, and the parser, which parsed the whole text, had no counters; the intermediate figures of
the landed commits are in section 2a. Receipts: [receipts](receipts/README.md).

### FX8 full (65,280 units), Release

| Counter (per step, maximum) | prose insert (40) | Enter (10) | fence insert (30) | next to the table (30) |
| --- | --- | --- | --- | --- |
| elements built | 1,712 to 2 | 1,713 to 3 | 1,713 to 2 | 1,713 to 2 |
| elements copied | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| display units written | 53,880 to 134 | 53,881 to 135 | 53,911 to 12,920 | 53,941 to 120 |
| display units copied | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticBytesCopied` | not counted to 12,136 | not counted to 12,360 | not counted to 12,248 | not counted to 12,248 |
| `markdownBytesCopied` | not counted to 3,624 | not counted to 6,472 | not counted to 3,672 | not counted to 3,880 |
| `markdownSourceUnitsCopied` | not counted to 136 | not counted to 141 | not counted to 12,931 | not counted to 122 |
| `markdownNodesCopied` | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `markdownInlineLeavesCopied` | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| identity map nodes | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticIncrementalBuilds` | not counted to 1 | not counted to 1 | not counted to 1 | not counted to 1 |
| whole-text parses | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| C++ allocations | 115,529 to 16,277 | 115,656 to 16,397 | 115,656 to 16,412 | 115,628 to 16,380 |

### FX8 default (7,936 units), Release

| Counter (per step, maximum) | prose insert (40) | Enter (10) | fence insert (30) | next to the table (30) |
| --- | --- | --- | --- | --- |
| elements built | 224 to 2 | 225 to 3 | 225 to 2 | 225 to 2 |
| elements copied | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| display units written | 6,445 to 134 | 6,446 to 135 | 6,476 to 1,420 | 6,506 to 120 |
| display units copied | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticBytesCopied` | not counted to 10,440 | not counted to 10,664 | not counted to 10,552 | not counted to 10,552 |
| `markdownBytesCopied` | not counted to 3,176 | not counted to 3,336 | not counted to 3,352 | not counted to 3,384 |
| `markdownSourceUnitsCopied` | not counted to 136 | not counted to 141 | not counted to 1,431 | not counted to 122 |
| `markdownNodesCopied` | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `markdownInlineLeavesCopied` | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| identity map nodes | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticIncrementalBuilds` | not counted to 1 | not counted to 1 | not counted to 1 | not counted to 1 |
| whole-text parses | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| C++ allocations | 14,730 to 2,656 | 14,848 to 2,765 | 14,848 to 2,763 | 14,831 to 2,762 |

### FX8 full (65,280 units), Debug

| Counter (per step, maximum) | prose insert (40) | Enter (10) | fence insert (30) | next to the table (30) |
| --- | --- | --- | --- | --- |
| elements built | 1,712 to 2 | 1,713 to 3 | 1,713 to 2 | 1,713 to 2 |
| elements copied | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| display units written | 53,880 to 134 | 53,881 to 135 | 53,911 to 12,920 | 53,941 to 120 |
| display units copied | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticBytesCopied` | not counted to 12,152 | not counted to 12,376 | not counted to 12,264 | not counted to 12,264 |
| `markdownBytesCopied` | not counted to 3,664 | not counted to 6,520 | not counted to 3,712 | not counted to 3,920 |
| `markdownSourceUnitsCopied` | not counted to 136 | not counted to 141 | not counted to 12,931 | not counted to 122 |
| `markdownNodesCopied` | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `markdownInlineLeavesCopied` | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| identity map nodes | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticIncrementalBuilds` | not counted to 1 | not counted to 1 | not counted to 1 | not counted to 1 |
| whole-text parses | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| C++ allocations | 369,756 to 64,005 | 370,236 to 64,354 | 370,223 to 64,446 | 370,195 to 64,434 |

### FX8 default (7,936 units), Debug

| Counter (per step, maximum) | prose insert (40) | Enter (10) | fence insert (30) | next to the table (30) |
| --- | --- | --- | --- | --- |
| elements built | 224 to 2 | 225 to 3 | 225 to 2 | 225 to 2 |
| elements copied | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| display units written | 6,445 to 134 | 6,446 to 135 | 6,476 to 1,420 | 6,506 to 120 |
| display units copied | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticBytesCopied` | not counted to 10,456 | not counted to 10,680 | not counted to 10,568 | not counted to 10,568 |
| `markdownBytesCopied` | not counted to 3,216 | not counted to 3,376 | not counted to 3,392 | not counted to 3,424 |
| `markdownSourceUnitsCopied` | not counted to 136 | not counted to 141 | not counted to 1,431 | not counted to 122 |
| `markdownNodesCopied` | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `markdownInlineLeavesCopied` | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| identity map nodes | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticIncrementalBuilds` | not counted to 1 | not counted to 1 | not counted to 1 | not counted to 1 |
| whole-text parses | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| C++ allocations | 48,538 to 9,679 | 49,009 to 10,020 | 48,996 to 10,092 | 48,979 to 10,111 |

### 2a. Cross-check with the landed commits

The figures below are those the commits of the item gave for their own steps (as measured by those commits); each is
compared with this receipt.

| Figure | Commit | This receipt | Agree |
| --- | --- | --- | --- |
| `FX8` full, per insert: `semanticBytesCopied` 12,152 B (Debug, prose) | `78f6c7c6a` | 12,152 B (Debug, prose insert) | yes |
| `FX8` default, Debug: `semanticBytesCopied` 10,456 B | `78f6c7c6a` | 10,456 B | yes |
| `markdownBytesCopied` at most 3,176 B (default) and 3,624 B (full), Release | `865920871` | 3,176 B and 3,624 B (prose insert) | yes |
| source units copied per insert: prose 196, fence 1,501 and 13,001, next to the table 192 | `865920871` | 196, 1,501 and 13,001, 192 (replay, 100 inserts) | yes |
| C++ allocations per prose insert, `FX8` full, Release: 24,725 to 16,272 (that commit's before is the parent) | `865920871` | 16,277 maximum, 16,272 average, after | yes (after); before differs: this receipt's before is `67f4761aa`, 115,529 |
| elements built 1,712 (full) and 224 (default), copied 1,712 to 0 and 224 to 0 | `78f6c7c6a` | built 1,712 and 224 before, 2 after; copied 0 after | yes (before there is the build count of the base) |
| first full parse of `FX8` full, Release: 14,442 allocations, 7,261,087 B requested, peak 2,863,011 B, retained 904,867 B (after) | `865920871` | the same four figures | yes |
| the adversarial document at the cap: 68,584 B per insert | `865920871` | 68,584 B | yes |
| list item with a list added: 201 units copied against 160 | `865920871` | 201 against 160 | yes |
| fence insert: lexical units 12,941 against a bound of 13,121 | `865920871` | 12,941 against 13,121 | yes |
| insert inside a link reference definition, `FX8` full with three definitions: 7.6 ms against 4.4 ms (shared machine, not judged) | `865920871` | 6.337 ms (the test's own run, machine busy, not judged); the 4.4 ms before is not re-measured | order of magnitude; not judged |

## 3. Frame timing of FX8, before and after: not judged

The fixture receipts carry no wall-clock time: their `timing` field reads "not measured", because timing comes only from
`performance-timing.ps1` on a hardware adapter in a quiet window. The only wall-clock figures this change produced are
the test runs' own, and the machine was shared:
- The `Embedded` suite in Debug: **1,103.2 s before and 1,097.1 s after** (the same executable run bare, one after the other,
  `suite-time-debug.txt`); the `--test-performance-fixtures` mode in Debug, started together: **549.3 s before and 559.7 s
  after** (+10.4 s, about 2 %, with the new gate tests inside). Neither is a judgement.
- The Release `--test-performance-fixtures` mode ran in 66.8 s after (no before run in Release).
- The test run's own parse timings (`ParseFullPathPrice`, Release, "not judged, machine busy"): a prose insert into `FX8` full
  parses in 0.027 to 0.028 ms; an insert inside a link reference definition, which parses the whole text, in 6.337 ms.

To judge frame time on a quiet machine with a hardware adapter, the repository's method is `performance-timing.ps1`
([performance](../../../docs/performance.md#frame-timing-on-hardware)): a calibration of the fixture, then a comparison of this
build against a baseline build of `67f4761aa`. It changes the power plan and was not run here:

```powershell
./performance-timing.ps1 -Purpose Calibration -Fixture FX8@full -Phase prose-insert -OutputDirectory Measurements/PerformanceAndMotion_2026-11-13/W7.1/calibration-FX8-prose
./performance-timing.ps1 -Purpose Comparison -Fixture FX8@full -Phase prose-insert -Sessions 6 -BaselineExecutable <baseline>/DxUi.EmbeddedTests.exe -CalibrationPath Measurements/PerformanceAndMotion_2026-11-13/W7.1/calibration-FX8-prose/receipt.json
```

## 4. What is not met, and where

The 24 KiB figures and every other bound of the gate are committed for `FX8` and met there (section 1). They are not met
in three other places, which the item states and accepts:

1. **A document at the editor's cap made of the smallest blocks, because the index root is rewritten on every edit.**
   - The parser's index: 65,528 blank lines, one stored block each, 1,024 leaves: **68,584 bytes** of
     `markdownBytesCopied` per insert, mostly the 64 KiB root, against the 24 KiB committed for `FX8`.
     (Re-measured by `TestFx8BlockStorage`, Release and Debug: 65,528 blocks, 1,024 leaves, a 65,536-byte root, 68,584 B copied per insert at most.)
   - The semantic index: a publication of up to 32,768 top-level blocks has 512 to 2,048 leaves (16 to 64 blocks each) and a
     root of one 88-byte entry per leaf, so **45 to 180 KB** of root, rewritten on every edit. This is an estimate from the
     entry size (`sizeof` of the root entry and the leaf bounds), **not measured**: no test builds a document of 32,768
     top-level blocks.
   - The semantic map at the cap is not affected: `TestSemanticProjectionPerInsertWorkAtCapacity` holds the map's bytes to
     at most its display text plus spans on a 64 Ki-unit document (192,666 B against 192,666 B).
2. **The derived list document: 201 source units copied against a bound of 160.** An insert in a list item of `FX8` with a
   list added (the parser tests' `WithFrontMatterAndList`) copies 201 source units against 160 for its enclosing block and
   the next. The half rule is the price: a block keeps its parse's text buffer only if it uses at least half of it, and the
   item's own store is a copy. The rule is what bounds the text a publication keeps alive (at most twice its live text plus
   the text of its last full parse). (Re-measured by `TestFx8ParserInsertKinds`, 40 inserts per shape, both shapes: 201 source units copied per insert against a bound of 121 to 160 for the enclosing block plus the next.)
3. **A changed link reference definition or footnote label, and the first open.** An edit inside a link reference
   definition (or one that changes a footnote label or the spelling of a footnote reference) parses the whole text and
   builds the whole semantic document; the first open parses and builds all of the document. Neither is a keystroke on
   `FX8`.

These are the only places where the cost of a keystroke still grows with the document, or exceeds the figure committed
for `FX8`.

## 5. Costs the item accepted

| Cost | Figure | Source |
| --- | --- | --- |
| The first full parse of `FX8` full, Release: C++ allocations | 14,388 to 14,442 (+0.4 %) | as measured by `865920871` |
| the same: bytes requested | 6,388,295 to 7,261,087 (+13.7 %) | as measured by `865920871` |
| the same: peak live bytes | 2,692,751 to 2,863,011 (+6.3 %) | as measured by `865920871` |
| the same: retained bytes after the parse | 2,017,884 to 904,867 (-55 %) | as measured by `865920871` |
| The first full semantic build: C++ allocations | +4.8 % Debug, +9 % Release | as measured by `78f6c7c6a` |
| One keystroke inside a link reference definition (a whole-text parse), `FX8` full with three definitions, Release, shared machine, not judged | about 7.6 ms against 4.4 ms before (a prose insert in the same document: 0.03 ms against 1.2 ms) | as measured by `865920871` |
| Lexical units scanned by a fence insert, `FX8` | 12,941 against 26 before, bound 13,121 (the window lexes the whole fence block) | as measured by `865920871`; re-measured by the same test: 12,941 lexical units at most per insert on `FX8` full, bound 13,082 to 13,121 |

Re-measured by `ParseFullPathPrice` in this receipt's run (Release), after the change: first full parse of `FX8` default 2,140 allocations, 1,079,832 B requested, peak 419,891 B, retained 118,105 B; of `FX8` full 14,442 allocations, 7,261,087 B, 2,863,011 B and 904,867 B. These are the figures the commit gave for after; its before figures (the landed parser) were not re-measured.

## 6. Not run

- `performance-timing.ps1` (hardware frame timing, section 3): it changes the power scheme.
- Any hardware adapter run: every receipt is WARP.
- The first full semantic build's cost (+4.8 % Debug, +9 % Release allocations) and the first parse's `before` figures were not
  re-measured: the landed parser and the landed semantic builder are not built here. The `after` figures of the first parse were
  re-measured and equal the commit's.
- A document of 32,768 top-level blocks (the semantic index root): estimated, not built (section 4).
- `FX8` full through the editor in Debug (about 70 s); the replay covers its Debug run.
- The focus-taking suites and the interactive `FX4` runner; ARM64 builds.
- The `before` receipts of the Release and Debug runs are of `67f4761aa` built with the pins adjusted (above): no other
  baseline was built, and the intermediate state between `67f4761aa` and `865920871` was not measured except through the landed
  commits' own figures (section 2a).

## 7. Shown and inferred

Shown (measured or asserted by a run recorded in the receipts):
- Every counter of the gate table at every step of the replay and the editor run, on `FX8` default and full, within its bound
  (Release and Debug; the editor run of `FX8` full in Release only).
- That each assertion can fail (negative controls).
- The figures of section 2, per counter and phase, `before` against `after`; the figures of sections 4 and 5 that name a run.
- The Debug and Release agreement with the landed commits' figures (section 2a).
- The map's bytes at the cap (`TestSemanticProjectionPerInsertWorkAtCapacity`).

Inferred (not measured here):
- The semantic index root of 45 to 180 KB for 32,768 top-level blocks: from the 88-byte root entry and leaves of 16 to 64 blocks.
- The cause of the first parse's rise in requested bytes (the staging vectors and the stored copy): read from the code by the
  landed commit, not measured by kind.
- That the bounds hold for documents other than `FX8` (they are committed for `FX8` only).
- That the unjudged Debug suite times (1,103.2 s and 1,097.1 s) show no added cost: they differ by 6 s on a shared machine.
- That the `before` receipts would equal those of a clean checkout of `67f4761aa` built with its own pins: the scripts' pins
  were adjusted, and no product file differs.
