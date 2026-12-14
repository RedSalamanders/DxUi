# W7.1 block-shared Markdown and semantic storage: receipt

Plan item `W7.1` of the [performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md).
Contract: [block-incremental semantic projection](../../../Specs/UI/UI_ControlsAndLayout.md#block-incremental-semantic-projection),
the incremental parse rules before it, and the rich-text counters of
[performance and resources](../../../Specs/Core/Core_PerformanceAndResources.md).

The change: a Markdown parse and a semantic publication each keep their source and records as one immutable block per
top-level block behind a two-level index. After an edit the parser parses a window of blocks and the semantic builder builds
the edited blocks; every other block, on both sides, is the previous parse's or publication's own, shared by pointer. On
`FX8` a keystroke no longer builds, copies or visits the document; in general its cost grows with the top-level block
that encloses it, and with the whole text for the edits of section 4. Measured on `FX8` (a one-character insert, per step):
- Elements built: **2** against 1,712 on the 65,280-unit document (224 on the 7,936-unit one); display units written:
  **134** against 53,880 (prose insert).
- Elements and display units copied from the previous publication: **none**: every block outside the edit is the previous
  publication's own body, compared by pointer (39 blocks per step on the 7,936-unit document, 258 on the 65,280-unit one).
- `semanticBytesCopied` at most **12,376 B** and `markdownBytesCopied` at most **6,520 B** (24 KiB is the committed bound
  of each); Markdown source units copied at most the enclosing top-level block plus the next.
- Neither side falls back to a whole-document build or parse on any of these inserts.

The 24 KiB figures and every other bound are **committed for `FX8`**. They are not met at the editor's cap on a document of
the smallest blocks, for an insert in a list item of the derived list document, or for an edit inside a link reference
definition or a footnote label (section 4). Section 8 records the corrections of 30 November 2026: the identity pairing
was quadratic when the old nodes were out of source order (now bounded by a logarithm), two counters nothing wrote were
removed, and three figures or sentences of this receipt were measured again.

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
| blocks outside the edit | each the previous publication's own body (compared by pointer) | all (39 per step) | all (39 per step) | all (258 per step) | all (258 per step) | met |
| display units written | at most the edited block's display units | 1,490 | 1,490 | 12,990 | 12,990 | met |
| `semanticBytesCopied` | at most 24 KiB (24,576 B) | 10,664 | 10,680 | 12,360 | 12,376 | met |
| `markdownBytesCopied` | at most 24 KiB beyond the rebuilt window | 3,496 | 3,536 | 6,472 | 6,520 | met |
| `markdownSourceUnitsCopied` | at most the enclosing block + the next | 1,501 | 1,501 | 13,001 | 13,001 | met |
| blocks outside the window | each the previous parse's own object (compared by pointer) | all | all | all | all | met |
| `identityMapNodes` (pairing index entries) | 0 | 0 | 0 | 0 | 0 | met |
| semantic full builds | 0 | 0 | 0 | 0 | 0 | met |
| parser whole-text parses | 0 | 0 | 0 | 0 | 0 | met |
| map bytes at the cap | at most display text + spans (`TestSemanticProjectionPerInsertWorkAtCapacity`) | 247,256 against 192,666 (Release) | not measured | (one document at the cap, not per shape) | | **not met** (+28.3 %) |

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
342 top-level blocks) measures the map: its display text plus spans are 192,666 B, and what it holds is **247,256 B**
(Release; section 9), so the line is not met; the former dense map was 1,328,608 B. Its per-insert figures there: elements built 3.0 (edited block
2.0), display units written 116.5 (edited block 116.5), identity map nodes 0.

Every line of the table is met on `FX8`. The lowered-bound runs of [negative-controls.txt](receipts/negative-controls.txt)
(each of the 15 asserted lines run once with its bound below the measured value) show only that each line is wired to its
counter: a line on a counter that nothing writes passes them and can still never fail. Section 8 states, for each of the
15 lines, the change of the product that makes it fail; the line `markdownNodesCopied` is replaced there by the pointer
comparison of the blocks outside the window, and two semantic lines remain that no product change can fail.

## 2. Before and after

Per step, maximum over each phase's steps, `before` to `after`. `before` is `67f4761aa`; `not counted` means the counter
did not exist there. Its build rebuilt the whole document on every edit, so every element and display unit counted as
built and none as copied or shared, and the parser, which parsed the whole text, had no counters; the intermediate figures of
the landed commits are in section 2a. Receipts: [receipts](receipts/README.md). The rows `markdownNodesCopied` and
`markdownInlineLeavesCopied` these tables had are removed: nothing in the library wrote either counter, so their 0 was
true by construction and not measured, and both counters are gone (section 8).

### FX8 full (65,280 units), Release

| Counter (per step, maximum) | prose insert (40) | Enter (10) | fence insert (30) | next to the table (30) |
| --- | --- | --- | --- | --- |
| elements built | 1,712 to 2 | 1,713 to 3 | 1,713 to 2 | 1,713 to 2 |
| elements copied | not counted; counter removed | not counted; counter removed | not counted; counter removed | not counted; counter removed |
| display units written | 53,880 to 134 | 53,881 to 135 | 53,911 to 12,920 | 53,941 to 120 |
| display units copied | not counted; counter removed | not counted; counter removed | not counted; counter removed | not counted; counter removed |
| `semanticBytesCopied` | not counted to 12,136 | not counted to 12,360 | not counted to 12,248 | not counted to 12,248 |
| `markdownBytesCopied` | not counted to 3,624 | not counted to 6,472 | not counted to 3,672 | not counted to 3,880 |
| `markdownSourceUnitsCopied` | not counted to 136 | not counted to 141 | not counted to 12,931 | not counted to 122 |
| identity map nodes | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticIncrementalBuilds` | not counted to 1 | not counted to 1 | not counted to 1 | not counted to 1 |
| whole-text parses | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| C++ allocations | 115,529 to 16,277 | 115,656 to 16,397 | 115,656 to 16,412 | 115,628 to 16,380 |

### FX8 default (7,936 units), Release

| Counter (per step, maximum) | prose insert (40) | Enter (10) | fence insert (30) | next to the table (30) |
| --- | --- | --- | --- | --- |
| elements built | 224 to 2 | 225 to 3 | 225 to 2 | 225 to 2 |
| elements copied | not counted; counter removed | not counted; counter removed | not counted; counter removed | not counted; counter removed |
| display units written | 6,445 to 134 | 6,446 to 135 | 6,476 to 1,420 | 6,506 to 120 |
| display units copied | not counted; counter removed | not counted; counter removed | not counted; counter removed | not counted; counter removed |
| `semanticBytesCopied` | not counted to 10,440 | not counted to 10,664 | not counted to 10,552 | not counted to 10,552 |
| `markdownBytesCopied` | not counted to 3,176 | not counted to 3,336 | not counted to 3,352 | not counted to 3,384 |
| `markdownSourceUnitsCopied` | not counted to 136 | not counted to 141 | not counted to 1,431 | not counted to 122 |
| identity map nodes | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticIncrementalBuilds` | not counted to 1 | not counted to 1 | not counted to 1 | not counted to 1 |
| whole-text parses | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| C++ allocations | 14,730 to 2,656 | 14,848 to 2,765 | 14,848 to 2,763 | 14,831 to 2,762 |

### FX8 full (65,280 units), Debug

| Counter (per step, maximum) | prose insert (40) | Enter (10) | fence insert (30) | next to the table (30) |
| --- | --- | --- | --- | --- |
| elements built | 1,712 to 2 | 1,713 to 3 | 1,713 to 2 | 1,713 to 2 |
| elements copied | not counted; counter removed | not counted; counter removed | not counted; counter removed | not counted; counter removed |
| display units written | 53,880 to 134 | 53,881 to 135 | 53,911 to 12,920 | 53,941 to 120 |
| display units copied | not counted; counter removed | not counted; counter removed | not counted; counter removed | not counted; counter removed |
| `semanticBytesCopied` | not counted to 12,152 | not counted to 12,376 | not counted to 12,264 | not counted to 12,264 |
| `markdownBytesCopied` | not counted to 3,664 | not counted to 6,520 | not counted to 3,712 | not counted to 3,920 |
| `markdownSourceUnitsCopied` | not counted to 136 | not counted to 141 | not counted to 12,931 | not counted to 122 |
| identity map nodes | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| `semanticIncrementalBuilds` | not counted to 1 | not counted to 1 | not counted to 1 | not counted to 1 |
| whole-text parses | not counted to 0 | not counted to 0 | not counted to 0 | not counted to 0 |
| C++ allocations | 369,756 to 64,005 | 370,236 to 64,354 | 370,223 to 64,446 | 370,195 to 64,434 |

### FX8 default (7,936 units), Debug

| Counter (per step, maximum) | prose insert (40) | Enter (10) | fence insert (30) | next to the table (30) |
| --- | --- | --- | --- | --- |
| elements built | 224 to 2 | 225 to 3 | 225 to 2 | 225 to 2 |
| elements copied | not counted; counter removed | not counted; counter removed | not counted; counter removed | not counted; counter removed |
| display units written | 6,445 to 134 | 6,446 to 135 | 6,476 to 1,420 | 6,506 to 120 |
| display units copied | not counted; counter removed | not counted; counter removed | not counted; counter removed | not counted; counter removed |
| `semanticBytesCopied` | not counted to 10,456 | not counted to 10,680 | not counted to 10,568 | not counted to 10,568 |
| `markdownBytesCopied` | not counted to 3,216 | not counted to 3,376 | not counted to 3,392 | not counted to 3,424 |
| `markdownSourceUnitsCopied` | not counted to 136 | not counted to 141 | not counted to 1,431 | not counted to 122 |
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
| the adversarial document at the cap: 68,584 B per insert | `865920871` | 68,584 B at the start and the middle of a fresh parse; at most 71,288 B over 15 positions (section 8) | no: 68,584 B is not the maximum |
| list item with a list added: 201 units copied against 160 | `865920871` | 201 on average of 40 inserts, at most 222, against 121 to 160 | no: 201 is the average |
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
in three other places, which the item states and accepts. The first two (the parser's index at the cap and the derived list
document) are limits the developer accepted on 30 November 2026: neither a deeper index nor a change of the retention rule is
made for them.

1. **A document at the editor's cap made of the smallest blocks, because the index root is rewritten on every edit.**
   - The parser's index: 65,528 blank lines, one stored block each, 1,024 leaves: **68,584 to 71,288 bytes** of
     `markdownBytesCopied` per insert, mostly the 64 KiB root, against the 24 KiB committed for `FX8`. 68,584 B is an
     insert at the start or in the middle of a leaf; an insert that rebuilds two leaves writes more: 71,240 B on the last
     block of a leaf, 71,288 B at the document's end (fresh parses of a 65,512-line document), 71,272 B next to the first
     leaf boundary after earlier inserts (`TestFx8BlockStorage`, 15 positions, each on a fresh parse and then in turn on one
     session; section 8).
   - The semantic index, measured at the cap (`TestSemanticSeamIndexAtTheCap`, `DXUI_SEMANTIC_SEAM_CAP=1`, Release,
     section 9): no shape with paragraphs publishes more than about 4,080 top-level blocks (`MaximumParagraphs`); at 4,080
     blocks (rules, blank-separated rules, paragraphs, HTML comments, fences, headings) the root is 64 leaves, 5,632 to
     5,720 B, and an insert copies at most 12,688 B. Link reference definitions make no paragraph: 9,362 top-level blocks in
     65,534 units publish, 147 leaves, a 12,936-B root, and every edit of them is a whole build (`References`). The former
     estimate of 45 to 180 KB for 32,768 blocks described documents that cannot publish.
   - The semantic map at the cap: its storage is **247,256 B against 192,666 B** of display text plus spans (+28.3 %,
     section 9), so the line `map bytes at the cap at most display text plus spans` is **not met** as worded; the former
     figure compared a sum with itself.
2. **The derived list document: 201 source units copied on average and 222 at most, against a bound of 121 to 160.** An
   insert in a list item of `FX8` with a list added (the parser tests' `WithFrontMatterAndList`) copies 201 source units on
   average of 40 inserts and 222 at the last, against 121 to 160 for its enclosing block and the next (the block grows with
   each insert). The half rule is the price: a block keeps its parse's text buffer only if it uses at least half of it, and the
   item's own store is a copy. The rule is what bounds the text a publication keeps alive (at most twice its live text plus
   the text of its last full parse). (Re-measured by `TestFx8ParserInsertKinds`, 40 inserts per shape, both shapes: 201 source units copied per insert on average and 222 at most, against a bound of 121 to 160 for the enclosing block plus the next.)
3. **A changed link reference definition or footnote label, and the first open.** An edit inside a link reference
   definition (or one that changes a footnote label or the spelling of a footnote reference) parses the whole text and
   builds the whole semantic document; the first open parses and builds all of the document. An edit of a footnote
   definition's body that keeps its label is a window parse. Neither is a keystroke on `FX8`.

Elsewhere a keystroke's cost grows with the top-level block that encloses it (with the blocks the window must take with
it), not with the document: a keystroke in the last item of one list of 3,001 items parses the whole list. These are the
places where the cost of a keystroke grows with the document, or exceeds the figure committed for `FX8`. Until the
correction of section 8, the pairing of old and new nodes also grew with the square of the parsed window when its old
nodes were out of source order.

## 5. Costs the item accepted

| Cost | Figure | Source |
| --- | --- | --- |
| The first full parse of `FX8` full, Release: C++ allocations | 14,388 to 14,442 (+0.4 %) | as measured by `865920871` |
| the same: bytes requested | 6,388,295 to 7,261,087 (+13.7 %) | as measured by `865920871` |
| the same: peak live bytes | 2,692,751 to 2,863,011 (+6.3 %) | as measured by `865920871` |
| the same: retained bytes after the parse | 2,017,884 to 904,867 (-55 %) | as measured by `865920871` |
| The first full semantic build: C++ allocations | +4.8 % Debug, +9 % Release | as measured by `78f6c7c6a` |
| One keystroke inside a link reference definition (a whole-text parse), `FX8` full with three definitions, Release, shared machine, not judged | about 7.6 ms against 4.4 ms before (a prose insert in the same document: 0.03 ms against 1.2 ms) | as measured by `865920871`; measured again on 30 November 2026 (section 8): 5.2 ms best and 6.3 ms average with the old nodes in source order, 4.9 ms best and 5.4 ms average with each definition followed by text (28.3 ms best before the correction) |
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
- The cause of the first parse's rise in requested bytes (the staging vectors and the stored copy): read from the code by the
  landed commit, not measured by kind.
- That the bounds hold for documents other than `FX8` (they are committed for `FX8` only).
- That the unjudged Debug suite times (1,103.2 s and 1,097.1 s) show no added cost: they differ by 6 s on a shared machine.
- That the `before` receipts would equal those of a clean checkout of `67f4761aa` built with its own pins: the scripts' pins
  were adjusted, and no product file differs.

## 8. Corrections of 30 November 2026

An examination of the parser half found no wrong tree and proved one cost defect, three gate lines that could
not fail and three false figures or sentences. Each is corrected here.

Which source each figure was measured on (stamped by source hashes, since the intermediate commits of the work branch are
not part of the history):
- The parser's three sources are byte-identical in the work-branch binaries and in the commit that adds this section:
  `src/Controls/DxUi.MarkdownSyntax.cpp` blob `68c466905`, `src/Controls/DxUi.MarkdownSyntaxAccess.h` blob `5a8b1efc4`,
  `src/Support/WorkCounters.h` blob `5d0991ac8`. The work branch's `src` tree was `04f83bc5b`; the `src` tree of the commit
  that adds this section is `1977c3085` (it also holds other changes of its base, `ca1f7ca72`, outside the parser).
- `after` in 8.1 to 8.3: the counts (old nodes read, longest unit, index entries, twin comparisons) are equal in the work
  branch's builds and in the landing run (8.5); the Release times of 8.1's `after` column are of the landing run on the tree
  of this commit; the Debug column and the `before` column are of work-branch builds, named in the notes of the table.
- `after` in 8.4: the gate figures were measured again on a build of the tree of this commit (Release, the commands in 8.5).
  `--test-markdown-parse-reuse` printed the same lines as the work branch's run apart from times, and the two `FX8`
  receipts hold the same counter sets as the work branch's.
- `before` is the integration tip `1c39ab089` (tree `0a6b79cf5`), built and measured on the work branch, except the rows
  measured with the pairing counter, which `1c39ab089` lacks: those are of a build of this change's counter, test seam and
  tests with the old pairing (`src` tree `64c818cf8`, not committed). x64, MSVC 19.52.37032, Windows build 26300, WARP.

The machine was shared with other builds; times are an indication only and nothing asserts them. Raw logs are not committed.
They are in `.build/w7-1-parser-fix` (work branch) and `.build/w7-1-parser-land` (landing run) of two local worktrees.

### 8.1 The pairing of old and new nodes

What an application saw: after one link reference definition followed by text in the same paragraph (`[key]: /target`
then `Text after it.`), every whole-text parse and every parse of a large window took time growing with the square of
its size. A keystroke in a definition of a document of 15,000 one-letter paragraphs took 6.8 s, an ordinary keystroke in
the last item of a list of 3,001 items about half a second.

The cause, shown: the pairing searched an old twin for each new node by bisection only while the old nodes of its gap were
in source order, and read the whole gap otherwise. Such a paragraph's node comes before the definition's in node order and
after it in source order. The new counter `rich.markdownPairingOldNodesRead` counts every old node the pairing reads; with the old
pairing, counted, it reads 397 times as many old nodes for the 15,000 paragraphs out of order as in
order, and the longest single unit of work reads the whole gap (15,005 old nodes against 18).

The rule now: a gap out of source order is first indexed, its old indices sorted by (source start, old index), and searched
by bisection to the first entry with the new node's start, then forward over the entries with that start, which yields the
first unconsumed match in old index order: exactly the twin the old search chose. The index is scratch of the parse,
allocated only for such a gap, and is built over units of work: 16 old nodes read per unit, then a bottom-up merge of 64
entries per unit. The order of nodes in a publication is unchanged. Asserted for every parse of the three shapes below
(`TestMarkdownPairingReadsAreBoundedInAnyOrder`, `EditorControls`), in source order and out of it: old nodes read at most
2 * old + 2 * new * (ceil(log2(old + 1)) + 4), and in any one unit at most 2 * (ceil(log2(old + 1)) + 4) + 16; it fails on
the old pairing on all three shapes out of order.

| Shape (old nodes) | Order | Old nodes read, before | after | Longest unit, before | after | Index entries after | Release best of 3, before | after | Debug best of 3, after |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 64,939 units of prose, a keystroke in a definition (whole text; 2,873) | in order | 47,603 | 47,603 | 16 | 16 | 0 | 12.9 ms | 12.3 ms | 240.8 ms |
| 64,954 units of prose, the same | out of order | 4,139,994 | 17,239 | 2,876 | 16 | 2,873 | 202.5 ms | 9.8 ms | 503.3 ms |
| 15,000 one-letter paragraphs, a keystroke in a definition (whole text; 15,002) | in order | 283,639 | 283,639 | 18 | 18 | 0 | 45.8 ms | 41.3 ms | 739.8 ms |
| the same | out of order | 112,597,512 | 90,013 | 15,005 | 16 | 15,002 | 6,840.3 ms | 27.0 ms | 621.1 ms |
| one list of 3,001 items, a keystroke in the last item (window of the list; 6,004) | in order | 108,872 | 108,872 | 19 | 19 | 0 | 11.8 ms | 10.7 ms | 330.6 ms |
| the same | out of order | 18,051,027 | 36,025 | 6,007 | 16 | 6,004 | 476.0 ms | 13.7 ms | 310.2 ms |

Sources of the table: the `before` columns are of `a-pairing-release-c9f007c6d.log` (work branch, Release, old pairing with the
counter); the `after` counts and the Release `after` times are of `shapes-release.log` of the landing run (`TestMarkdownPairingReadsAreBoundedInAnyOrder`);
the Debug column is of `shapes-debug.log` of the work branch, whose test had the full-size shapes shown. The test now
runs smaller shapes in Debug and ASan Debug (16,384 units of prose, 4,000 paragraphs, 1,001 items): each out-of-order parse
reads 4,489, 24,013 and 12,025 old nodes there (landing run, `shapes-debug.log`: best of 3 of 55.3, 175.6 and 90.5 ms; `shapes-asan.log`:
285.8, 527.2 and 352.9 ms). Before and after read the same text and build the same records; only the pairing differs. In source order nothing changed
(the same reads). The keystroke inside a definition of `FX8` full with three definitions (`ParseFullPathPrice`, Release, 40
inserts), work-branch run `final-parse-reuse-release.log`: 22,930 old nodes read and 5.2 ms best (7.0 ms average) with the old nodes in source order,
before and after alike; with each definition followed by text, 8,833 old nodes and 4.6 ms best (5.4 ms average) after;
before, `a-parse-reuse-release-85d91e19a.log` (old pairing): 1,090,017 old nodes and 28.3 ms best. The same test in the landing run
(`gate-parse-reuse-release.log`, machine busier): the same old-node counts, 8.6 ms best in source order and 7.7 ms best
followed by text; times are not judged. A prose insert in either document reads 7 old nodes (landing run: 0.026 and 0.039 ms best).

The twin is unchanged: `TestMarkdownPairingChoosesTheReferenceTwin` keeps the old search as a reference in the test
(`ReferenceTwin`, reached through a private test seam that reports each search) and compares the chosen twin for every new
node: 12,656 edits and 320,077 searches in Release (98,262 of them in gaps out of source order): the parse oracle's corpus 3,135 edits, its second generator 2,293, a block-edge generator 4,420 and the shapes above under random edits 2,808; 0 differences. In Debug (scale 1): 1,589 edits and 72,105 searches (33,757 out of source order), 0 differences. The equality oracles (fresh parse) and the identity tests pass unchanged (section 8.5).

### 8.2 Counters nothing wrote, and what each gate line can fail on

Nothing in the library wrote `identityMapNodes`, `markdownNodesCopied` or `markdownInlineLeavesCopied`; every gate line on
them was 0 by construction. Per counter:
- `markdownNodesCopied` and `markdownInlineLeavesCopied` are removed, with every assertion and receipt row on them. What
  they claimed is now asserted directly: every block of the previous parse outside the parsed window is the block at the
  same place of the new parse, the same object, compared by pointer through the test seam that reports the window
  (`CheckOutsideWindow`), and no block of the window is a previous block; its negative control runs the same check against a
  fresh parse of the same text, whose blocks are equal in content but other objects, as copies would be, and requires it
  to fail (`TestFx8BlockStorage`, `TestMarkdownBlockStorageSharesUneditedBlocks`, `TestMarkdownParseReuseInlineReferences`).
  On `FX8` every one of 100 inserts at each site shares every block outside its window (51,500 to 51,600 block comparisons
  per site on `FX8` full).
- `identityMapNodes` now counts something that exists: the entries of the pairing index of a gap out of source order. Its
  gate lines (0 on every `FX8` insert) fail when the parser indexes a gap in order, or when `FX8`'s old nodes come out of
  order: with the parser changed to index every gap (a negative control, not committed), `TestFx8ParserInsertKinds` failed
  on its line. The semantic side builds no identity map at all: by construction no such container exists there.

The 15 asserted lines of the gate and the change of the product that makes each fail:

| Line | Fails when |
| --- | --- |
| elements built (replay) | the semantic builder builds an unshared block again (any block beyond the edited one and the root) |
| `semanticElementsCopied` | **nothing: no code writes this counter** |
| display units written | the builder emits display units beyond the edited block's |
| `semanticDisplayUnitsCopied` | **nothing: no code writes this counter** |
| `semanticBytesCopied` | the semantic index copies more than 24 KiB (more leaves re-chunked, a larger root, copied document tables) |
| `markdownBytesCopied` (replay) | the parser rewrites more index leaves or copies more document-wide tables than 24 KiB |
| `markdownSourceUnitsCopied` | the window grows beyond the enclosing block and the next, or a block gets its own copy beyond it |
| `markdownNodesCopied` | removed: replaced by the pointer comparison of the blocks outside the window, which fails when one of them is not the previous parse's object |
| `identityMapNodes` (replay) | the parser indexes a gap in source order, or `FX8`'s old nodes come out of order (shown by the negative control above) |
| semantic full builds | the builder falls back to a full build for any cause it counts |
| whole-text parses (replay) | the parser takes the whole text (`Full(true)`) on an `FX8` insert |
| `semanticIncrementalBuilds` at least 1 | a step builds without reusing the previous publication |
| `markdownBytesCopied` (parser alone) | as the replay line |
| `identityMapNodes` (parser alone) | as the replay line |
| whole-text parses (parser alone) | as the replay line |

Not kept: the two lines `semanticElementsCopied` and `semanticDisplayUnitsCopied` can fail on no product change either
(nothing writes either counter); they belong to the semantic half, which another correction owns, and stay as they are.

### 8.3 Figures measured again

- The derived list document (`TestFx8ParserInsertKinds`, both shapes): 201 source units copied per insert on average of
  40 inserts, **222 at most** (the last insert), against 121 to 160 for the enclosing block and the next.
- The document at the cap (`TestFx8BlockStorage`): 65,528 blank lines (65,512 for the sweep, so that a session of 15 inserts stays within the cap), one block each, 1,024 leaves, a 65,536-byte root. Per insert: 68,584 B at the start, in the middle and on or next to a leaf's first block; 71,240 B on the last block of a leaf (two leaves rebuilt); **71,288 B at most, at the document's end** (fresh parses). In one session of the 15 positions in turn: 68,584 to 71,272 B (71,272 B next to the first leaf boundary after the insert at the start; 71,240 B in the middle after the inserts before it). The same before and after this change.
- A footnote definition: an edit of its body that keeps its label is a window parse; only a change of its label (or of
  a reference's spelling) parses the whole text. The change fragment said otherwise and is corrected.
- What a keystroke's cost grows with: the top-level block that encloses it (with the blocks the window must take with
  it), and the whole text for an edit that changes a link reference definition, a footnote label or a reference's
  spelling, and for the first open. The shapes of section 8.1 give the figures; `docs/rich-text.md` says so.
- The accepted price of a keystroke in a definition (section 5): measured again in section 8.1.

### 8.4 Gate figures before and after (x64 Release, maximum per step)

`FX8` through the editor (`--fixture-receipt`, maximum over each phase's steps) and the parser alone
(`--test-markdown-parse-reuse`):

| Figure (maximum per step) | `FX8` default, before | after | `FX8` full, before | after |
| --- | ---: | ---: | ---: | ---: |
| elements built (prose insert / Enter) | 2 / 3 | 2 / 3 | 2 / 3 | 2 / 3 |
| display units written (prose / fence) | 134 / 1,420 | 134 / 1,420 | 134 / 12,920 | 134 / 12,920 |
| `semanticBytesCopied` (any phase) | 10,664 | 10,664 | 12,360 | 12,360 |
| `markdownBytesCopied` (any phase) | 3,384 | 3,384 | 6,472 | 6,472 |
| `markdownSourceUnitsCopied` (prose / fence) | 136 / 1,431 | 136 / 1,431 | 136 / 12,931 | 136 / 12,931 |
| `markdownLexicalUnitsScanned` (prose / fence) | 135 / 1,431 | 135 / 1,431 | 135 / 12,931 | 135 / 12,931 |
| C++ allocations per prose insert | 2,656 | 2,656 | 16,277 | 16,277 |
| `identityMapNodes`, whole-text parses | 0, 0 | 0, 0 | 0, 0 | 0, 0 |
| `markdownPairingOldNodesRead` | not counted | 7 | not counted | 7 |

The parser alone (`TestFx8ParserInsertKinds`, 40 inserts per kind, `FX8` full): every scan and copy figure is equal before
and after (prose: 135 lexical units, 116 source units copied on average, 105 allocations per insert; fence: 12,941 lexical
units; list item: 201 on average, 222 at most); the bytes the parse requests grow by 104 per parse (28,886 to 28,990 for a
prose insert, 7,261,087 to 7,261,191 for the first full parse of `FX8` full), the pairing's added state
in the parse's preparation object (the first parse's peak also: 2,863,011 to 2,863,115 B); allocation counts and retained bytes are unchanged (14,442
allocations, retained 904,867 B). `TestFx8BlockStorage`: bytes copied at most 3,176 (default) and 3,624 (full), source units
at most 196, 1,501 and 13,001, equal before and after. No figure got worse except those 104 requested bytes per parse.

### 8.5 Proofs on this change

Run in the landing run on the tree of this commit (x64, shared machine, logs in `.build/w7-1-parser-land`); every test below
passed:
- Release: `test.ps1 -Configuration Release -Suites Embedded,EditorControls` (`suite-release-x64.log`): 2 of 2 suites, with the
  tooling tests the run includes. `DxUi.EmbeddedTests.exe --test-markdown-parse-reuse` (`gate-parse-reuse-release.log`), the two
  receipts `--fixture-receipt FX8@default Warp` and `FX8@full Warp` (`gate-fx8-default.log`, `gate-fx8-full.log`), and
  `TestMarkdownPairingReadsAreBoundedInAnyOrder`, `TestMarkdownPairingChoosesTheReferenceTwin` and
  `TestMarkdownParseAtTheRootEntryCap` (`shapes-release.log`, `cap-probe-release.log`) run alone.
- Debug: `test.ps1 -Configuration Debug -Suites Embedded,EditorControls,Control,Rendering` (`suite-debug-x64.log`): 4 of 4
  suites. The same parser tests alone (`alone-debug-*.log`, `shapes-debug.log`) and `--test-markdown-parse-reuse`
  (`gate-parse-reuse-debug.log`).
- ASan Debug: `test.ps1 -Configuration "ASan Debug" -Suites EditorControls -Tests <the five oracle tests, the two pairing tests,
  the root entry cap test, TestMarkdownBlockStorageSharesUneditedBlocks, TestMarkdownParseReuseInlineReferences>`
  (`named-asan-x64.log`): passed. The same tests alone (`alone-asan-*.log`, `shapes-asan.log`; the longest took 55.4 s,
  `TestMarkdownPairingChoosesTheReferenceTwin`) and `--test-markdown-parse-reuse` (`gate-parse-reuse-asan.log`, no
  AddressSanitizer report). The full ASan Debug `Embedded` and `EditorControls` suites were not run in the landing run.
- The documents of the most root entries the cap admits (`TestMarkdownParseAtTheRootEntryCap`): 32,768 one-character
  headings (`#` and a line break, 65,536 units) and 65,528 blank lines, a fresh parse and one-unit edits at the start, the
  middle and the end, the last parse compared with a fresh one. The work branch ran it 20 rounds in each of Release, Debug and
  ASan Debug (200 parses each, `DXUI_MARKDOWN_CAP_REPEAT=20`, `cap-probe-*.log` of the work branch), no crash; the landing run
  ran it once per configuration (10 parses each, no crash). The headings document is refused for capacity
  (`MarkdownResult::CapacityExceeded`) at every parse, as a fresh parse of it is; the blank-line document parses and equals
  a fresh parse. An access violation seen once elsewhere on the headings document is not reproduced. The pairing
  index is iterative (a bottom-up merge over units) and uses no stack in proportion to the gap or to the root entries; no
  recursion was found in the parser's sources by reading them (not proven by a tool).
- `format.ps1 -Check` and `Tools/Test-Changelog.ps1 -Base origin/main` passed on the content of this commit, run before it was
  made (`format-check.log`, `changelog.log`). `validate.ps1` was not run: no runner, test list or tooling changed.

### 8.6 The parse oracle in five tests

`TestMarkdownParseReuseOracleFuzz` was one test and ran close to its 300 s per-test deadline in the ASan Debug `EditorControls` suite
(not measured in the landing run: the single test no longer exists, and the log of the earlier run is not kept). It is now five tests
with the same seeds and the same edits, comparing the same things; each requires its share
of compared edits (2,000 of every 2,300 requested, 1,000 of every 1,200 for the second generator) and the coverage the
single test required, on the parts that hold it (front matter: the `RichMarkdown` parts). Each run alone in the landing run
(seconds; `alone-debug-*.log`, `alone-asan-*.log`, `alone-release-*.log`):

| Test | Runs | Debug | ASan Debug | Release |
| --- | --- | ---: | ---: | ---: |
| `TestMarkdownParseReuseOracleFuzzRichFirst` | first generator, runs 1 to 4 (`RichMarkdown`) | 14.1 | 54.0 | 5.6 |
| `TestMarkdownParseReuseOracleFuzzRichSecond` | first generator, runs 5 to 8 (`RichMarkdown`) | 8.7 | 50.7 | 4.1 |
| `TestMarkdownParseReuseOracleFuzzOtherProfiles` | first generator, runs 9 to 11 (GFM, CommonMark) | 2.0 | 13.8 | 1.0 |
| `TestMarkdownParseReuseOracleFuzzSecondGeneratorFirst` | second generator, seeds 0 to 5 | 2.1 | 15.4 | 0.7 |
| `TestMarkdownParseReuseOracleFuzzSecondGeneratorSecond` | second generator, seeds 6 to 11 | 2.5 | 18.9 | 0.6 |

Together they compare 22,449 and 11,482 edits in Release (`alone-release-*.log`), the counts of the single test. The longest,
alone under ASan, took 54.0 s on this shared machine, a fifth of the deadline.

## 9. Corrections of the semantic half (1 December 2026)

Measured on the corrected tree in Release, x64, on the same shared machine (WARP, embedded host); evidence in
[released-branches](released-branches/) and the commit messages.

- **Shared blocks and identities.** A block is shared only when its top-level node lies at the same place of the same stored
  parse block (pointer comparison), in Debug and Release alike; Debug's full check of every shared element and paragraph now
  only counts, and the test programs fail on a count (`[W7.1-VERIFY]` lines: Debug `EditorControls` 6,871 checks, `Embedded`
  3,138, 0 failed). Release before the correction published stale identities (`TestSemanticSeamTableThenBlankLineEdit`:
  element 7 identity 8 against 9; one builder fed by a second parser: 51 of 202 elements).
- **The two semantic lines that could not fail** (`semanticElementsCopied`, `semanticDisplayUnitsCopied`) are removed; the
  gate compares every block outside the edit by pointer instead, and its negative control (a builder that publishes a
  copy of each body it would share, a product-side seam) fails 3 of 3 steps.
- **The cost of a keystroke with layout** (`DxUi.EmbeddedTests.exe --measure-fx8-keystroke`: `FX8` full through the editor,
  60 timed prose inserts per process, the two binaries alternated 12 times in one session, 720 keystrokes each): before the
  semantic storage (`c43e82760`, built with the same harness) median **17.23 ms** (quartiles 15.92 and 18.44 ms); after the
  correction median **17.89 ms** (quartiles 16.28 and 19.08 ms), **+3.8 %**, within the 5 % the item allows. Before the
  correction the same measurement gave 18.61 ms against 28.23 ms (+51.7 %); a stack sampler inside the test process and
  per-call-site read counts named the readers that paid: a task scan over every element on every preparation turn (133,770
  element reads per keystroke, now once per publication), the edit envelope compared unit by unit through the source
  sequence (now a stored piece at a time), style-run lookups by binary search through the run sequence (now one index
  search), and three geometry readers that opened a new sequence per read.
- **Reads, for information** (not judged; `DXUI_SEMANTIC_SEAM_TIMING=1`, `FX8` full, Release): an element in order 48 ns
  (6.6 ns before the storage), a display unit 6.0 ns (1.1), a span 19 ns (2.2), a style run 19 ns (2.5), a source-to-display
  query 264 ns (12.8), a display-to-source query 76 ns (9.8). What remains: each element read resolves its name, destination
  and title and adds its block's bases; a source-to-display query makes 3 index searches and builds about 7 full block
  references through the primary lookup; a display-to-source query makes 2 searches. A parse and semantic build of a
  keystroke without layout: 0.88 and 0.61 ms.
- **The index at the cap** and **the map's storage**: section 4.
- **Released code.** An empty task item followed by a block that interrupts its paragraph (`- [ ] `, then an indented table,
  fence, heading, quote, HTML block, rule or nested list) ends the process in released builds: `origin/main` (`0cf18dfb3`)
  on 360 of 600 documents of that class, including `- [ ] ` followed by an indented table, and `origin/maintenance/api4`
  (`298c2a4e7`) on 264 of 600 (there the tables publish and the other blocks are fatal), built in scratch worktrees and run
  through the public parser and builder one document per process.