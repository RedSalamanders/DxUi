# Native diagram routing and rich editing improvements

Status — **ACTIVE**, planned 2026-12-05

Baseline — DxUi main `980cc94db`. RedTilde main `3f00278e283966c7890e68d24dc0d6773732de4f`
uses DxUi API 6 at `912cb21f4ba8a0ad9cae3a5cf8f66d3c210ac58e`. Reproduce the pinned
failures on current DxUi before changing a shared path.

## Scope and handoff

DxUi owns the bounded Mermaid and math parsers, semantic models, authored source maps, drawing
geometry, RichTextEditor transactions and the public interfaces that expose them. RedTilde owns
the authoring workflows, the style gallery and table chrome, diagram hover/focus controls, viewport
policy, full-screen hosting, clipboard delivery and product qualification. Its two consumer plans
are `RedTilde/Specs/Plans/WIP/MermaidAndMathCoverage_2026-12-05.md` and
`RedTilde/Specs/Plans/WIP/GraphicalComposeEditing_2026-12-05.md`.

The [remaining work plan](RemainingWork_2026-11-04.md#d-m1) records the earlier spacing, class
direction and fan-in fixes. Keep those guarantees and fixtures. Use [Performance and Motion](../Done/PerformanceAndMotion_2026-11-13.md)
for the existing table-width caching, math reuse and render scheduling work. This plan owns new
geometry acceptance, export seams and proven shared editing gaps.

| Work | DxUi deliverable | Consumer dependency |
| --- | --- | --- |
| Diagram routing and fit | Native diagram layout, bounds, metrics and typed diagnostics with exact source. | The pinned RedTilde example corpus, its Compose and Split layout and the viewer UI. |
| Diagram export | Current prepared diagram identity, geometry replay, self-contained SVG serialization and transparent raster rendering. | RedTilde selects a format, encodes PNG if DxUi returns pixels, and publishes clipboard payloads. |
| Mermaid and math syntax | Bounded grammar, typed rejection, accessible semantics and deterministic fixtures. | RedTilde chooses and qualifies the supported use cases and updates its guide. |
| Graphical authoring | Source/display positions, revisions and generic heading, link and table semantics, plus focused control/provider fixes where needed. | RedTilde invokes these from its own styles, tables, outline and document actions. |

[Control and layout contract](../../UI/UI_ControlsAndLayout.md) · [Native input and accessibility](../../UI/UI_InputAndAccessibility.md)
· [Rich text reference](../../../docs/rich-text.md) · [Validation](../../Testing/Testing_Validation.md)

## Reconciliation, 2026-12-14

[DxUi #405](https://github.com/RedSalamanders/DxUi/pull/405) supplied the
[qualified SDK 0.1.2539](https://github.com/RedSalamanders/DxUi/actions/runs/49034346375).
[RedTilde #273](https://github.com/RedSalamanders/RedTilde/pull/273) consumed that exact pin.
The December 5 and 9 counts below describe those earlier checkpoints. That gallery
baseline covered 44 intended diagrams and 77 equations plus six and eight refusals.

- [x] The original F02 and S01 fit failures, collection of 13 refused samples, and the nine-node
  pipeline are guarded by independent producer fixtures and consumer captures. Retain the
  fixed F01 returns, F04 centerline, dense joins and S02/C01 zero-crossing limits.
- [x] Keep `GetTableCellRange`, drag and Shift selection, exact-size TSV, heading demotion,
  local anchor return and viewport-preserving focus round trips on the admitted SDK.
- [x] [#407](https://github.com/RedSalamanders/DxUi/pull/407) delivered Timeline, nested frames,
  crossing clearance, ordered ER ports, `TrySelectTableRange` and the read-only transition.
  [SDK 0.1.2540](https://github.com/RedSalamanders/DxUi/actions/runs/49153067372) at
  `f967fdff5210147a8a6ee5401da58198cd3f18f4` was adopted by
  [RedTilde #274](https://github.com/RedSalamanders/RedTilde/pull/274). After the
  [clipboard isolation fix](https://github.com/RedSalamanders/RedTilde/pull/275),
  [1.0.801](https://github.com/RedSalamanders/RedTilde/actions/runs/49244004523) passed on
  x64 and ARM64 with 47 diagrams and 77 math objects, plus seven and eight expected refusals.
- [ ] Qualify the next SDK for the new join routing, matrix axis and edge padding, pending
  Markdown edits and directional table insertion. Repeat on the exact new RedTilde pin.

## 1. Recover every authored positive example

Implementation checkpoint, 2026-12-05 — The Release x64 hidden WARP census at 96 DPI repeated all 23
RedTilde sample documents. It published all 39 positive diagrams and 56 positive equations at every
tested host width of 480, 760, 1,280 and 1,920 px. The previous pin refused 13, 7, 2 and 2 diagrams at
those widths. The fix fits the existing intrinsic scene to the text column. The pipeline route fixture
also passed with the two long connections using port corridors and the three Paint attachments intact.
This confirms sample admission and routing geometry. Final renderer, performance and consumer qualification
remain tracked below.

The focused x64 Release `EditorControls` run `20261205T142655380Z-9312-de3ef1e3cf694526b719ddbf0cd49e5a`
passed all four diagram routing, fit, exact-source refusal and export cases. The native source handoff
for RedTilde is `dcf45a5f47d47d241cc4a7666fdc2381d0555d0f`. The follow-up test distinguishes
each exact literal fence from the rich display's spacing between blocks.

- [x] Preserve representative standalone source and container fixtures with provenance in
  [DiagramFitSamples](../../../Tests/Support/Support.Tests.DiagramFitSamples.h). The fixture
  runner works without a sibling checkout. Recheck the whole shipped corpus in RedTilde.
- [x] Trace F02 and S01 from admitted syntax to intrinsic geometry. Fit the complete scene
  to narrow columns. Keep true unsupported, malformed and capacity refusals local.
- [ ] Add independent producer fixtures when a new consumer case fails and record the failing
  stage, original bounds, host constraints and work counters before a repair.
- [ ] Exercise each refusal and recovery independently in the parser, model, preparation and accepted-frame
  tests. Check source range, element identity, family-specific geometry, readable labels, role and reading order,
  and unaffected neighboring native objects. Verify that a resize or edit can replace a refusal with current
  geometry. Include simultaneous graphs and math, repeated widths, fallback font, High Contrast and device loss.

## 2. Improve flowchart path routing

The December 6 refinement covers straight unobstructed F04 links, distinct interior channels and
crossing treatment for dense joins, smaller state entry and exit, date ticks and scale for Gantt,
and rounded semantic task markers. RedTilde owns stable zoom and drag-to-pan on the fitted scene.

The sample follow-up reproduced an exterior detour on a straight same-group connection.
Native geometry cases exercise a clear connection in all four orientations and a blocked skip link
that still needs clearance around an intervening node. The same interior-lane check also applies
to unlabeled forward skip links in mixed graphs.
The hidden x64 Release WARP comparison with Compose typography found 11, 22, 32, 32 and 32
native diagrams on the previous pin at 320, 480, 760, 1,280 and 1,920 px. All 39 positive diagrams
prepare and export at each width with the fitted placement. The 13 intentional refusals remain local.
Keep consumer viewport and clipboard qualification open until its product runs complete.

The supplied comparison is the same `graph BT` preparation pipeline in `layout-and-math-regressions.md`
and `complex-flowcharts.md` F04. The graph has nine nodes and ten edges, including nine arrows and one
undirected link. The first screenshot has sharp corners, long exterior legs and short jogs near
Source revision and Theme and DPI. The reference screenshot shows softer bends and clearer approaches
to the shared Paint node. It motivates changes to lane and port geometry as well as corner treatment.
Mermaid publishes Dagre and ELK layout choices and separate flowchart curve interpolation settings.
Record the reference engine, version and curve when regenerating the comparison. The native acceptance
uses topology, readable labels and route geometry measured independently of either renderer.
[Mermaid Live](https://mermaid.live/edit) · [Mermaid layouts](https://mermaid.js.org/config/layouts.html)
· [Mermaid flowchart curves](https://mermaid.js.org/syntax/flowchart.html#styling-line-curves)

At the consumer pin, the shared planner gives direct edges a measured corridor between adjacent
ranks. It uses exterior slots for long, backward and parallel routes and emits up to six points per
routed connector. The paint path connects those points with straight segments. Use both the corridor
choice and the connector geometry as starting points for the routing work.
[Route placement](../../../src/Controls/DxUi.NativeFlowchartLayout.cpp#L1218)
· [Prepared path drawing](../../../src/Controls/DxUi.PreparedFlowchart.cpp#L86)

- [x] Record reference counts and geometry checks for F01–F04, S01, S02 and C01 in
  [the native geometry suite](../../../Tests/Controls/Controls.Tests.RichSemanticGeometry.cpp).
- [ ] **Complete all four directional comparisons.** Use
  [NativeFlowchartLayout](../../../src/Controls/DxUi.NativeFlowchartLayout.cpp) and
  [PreparedFlowchart](../../../src/Controls/DxUi.PreparedFlowchart.cpp) offsets and path primitives
  to record segment lengths, crossings, bends, ports, arrowhead bounds, obstacles and labels.
  Retain the existing rank ordering, label-aware corridors and exterior lane reuse as the baseline.
  Compare the exact graph in TB, BT, LR and RL with identical fonts, DPI, available area and content scale.
- [ ] **Choose legible corridors and ports.** Prefer clear paths between ranks or within their group, with
  exterior lanes available for long, backward and cross-group edges. Anchor paths and markers to the
  actual node shape. Use stable fan ordering and separately legible terminal segments for converging,
  diverging or parallel edges. Keep labeled paths clear of their own text and unrelated labels.
  Count crossings and shared segments explicitly when comparing candidate corridors.
- [x] Draw rounded turns and bridge proper crossings on supported paths. The S01 raster
  case checks both raised arcs and their empty centers.
- [ ] **Finish general path simplification.** Remove redundant segments and short backtracking jogs before
  rounding. Cap radius by neighboring segment lengths, obstacles and arrowhead clearance. Validate the
  stroked curve and arrowhead envelopes against measured obstacles. Keep one coherent style under
  zoom and printing, with a simpler route available inside the same search budget.
- [ ] **Gate route quality and work.** For the pipeline, preserve every endpoint and arrow direction, keep
  three distinct approaches into Paint and two into Native geometry, and require zero node or unrelated
  label overlaps. Reduce exterior detour and redundant bends from the captured pin without adding crossings.
  Record the exact metrics and tolerances from that baseline before tuning. Test two/three-way fans,
  parallel edges, dashed and unheaded links, cycles, self-loops, label widths, nested groups, bidirectional
  placement, and near-capacity graphs. Repeated preparation for the same key yields stable routing.
  Bound candidate enumeration and layout slices, and verify dense cases with retained route metrics,
  independent assertions and normalized native captures. Keep state/class/ER marker placement qualified
  where they share the path planner.

### Annotated flowchart feedback, 2026-12-07

The F01 regression exercises level decision branches, separate opposing ports at Open document
and Analyze Markdown, a dedicated pending loop, a direct complete path and a straight recovery
approach when the node faces overlap. The F02 regression checks separate arrivals at Complete,
independent retry direction and the clearance of the shorter forward label corridors. The shared
model keeps small rounded turns and uses a bridge at proper crossings. F04 is the reference for
straight connections and small rounded elbows.

The preparation step reserves bounded port storage before layout starts. The exact feedback
graphs go through the geometry regression. The cyclic allocation fixture requires each layout
step to honor its work budget without allocating. RedTilde owns the before and after captures and
the gallery check.

### Short feedback routes and layered layout, 2026-12-08

In F01, the upper marked return is **Save requested? → Complete native frame** (no). The lower one
is **Retain dirty source → Write staged file** (retry). DFS classifies both as back edges. Longest-path
ranking excludes them, and the two barycenter sweeps see adjacent forward edges. The baseline reserved
left exterior lanes for both returns, sending them across the diagram.
[Routing implementation](../../../src/Controls/DxUi.NativeFlowchartLayout.cpp)

The first slice tries local columns and spare attachment ports on both sides for short, ungrouped
feedback edges. It checks bounds, labels and connector clearance before choosing the path.
In the measured x64 Release fixtures, the F01 save return fell from 1,562 to 390 DIP and from four
bends to two. The retry return fell from 1,628 to 232 DIP and runs straight. The independent
crossing count for F01 fell from four to zero. F02, F03 and F04 retained their measured extents and
crossing counts. The focused case is `TestNativeFlowchartFeedbackCorridors` in
[native geometry tests](../../../Tests/Controls/Controls.Tests.RichSemanticGeometry.cpp).

#### A. Prove the local repair at fixed node positions

- [ ] **Freeze a route baseline.** Use the exact F01, F02, F03 and F04 sources in
  [the native fixture inventory](../../../Tests/Support/Support.Tests.DiagramFitSamples.h). Record unscaled
  geometry by authored edge ID, endpoints and label. Retain the node/port rectangles, simplified polylines,
  label bounds, crossing pairs, shared-segment lengths, bend counts and path lengths in DIP. Compare
  connector length above the unobstructed Manhattan distance between its chosen ports. Run a small
  independent segment-intersection check over the prepared routes. Include both failing F01 returns,
  an unavoidable crossing, a genuinely blocked return, and symmetric left and right cases.
- [ ] **Use the flow direction to define port sides.** Normalize TB/BT/LR/RL to a common forward axis and
  map coordinates and arrow directions back at publication. Reserve short perpendicular stubs and distinct
  ports for incoming, outgoing, reverse and parallel edges. Compute the exact attachment on round and diamond
  silhouettes. The stub and head get real space on their chosen face. Order ports by the opposite endpoint,
  then by authored edge order. Reserve self-loops in their own pocket with their own label.
- [ ] **Generate the cheap paths first.** Try a clear aligned segment, both possible one-elbow paths, and
  two-elbow paths drawn through nearby free lanes. Use the actual spaces between inflated node boxes,
  group borders and measured label boxes to generate lanes. Try the nearest clear exterior on each side.
  Reject unrelated shared segments and label or obstacle collisions before scoring. A group boundary may be
  crossed only where an authored connection requires it. Record every fallback reason for the fixtures.
- [ ] **Improve routes together.** Keep verified straight forward links and loop pockets as the first
  reservations. Route the most constrained remaining edges first with authored IDs as tie breakers. Compare
  candidates in this order: crossings of the forward reading path, total proper crossings, length plus a
  fixed DIP cost per bend, then stable port and lane order. Calibrate the bend cost against real fixture
  widths so one fewer bend cannot justify crossing the entire diagram. If an earlier tentative claim forces
  a route wide, permit a bounded rip-up and retry of that pair. Accept it only when the total crossing and
  detour score improves and both routes still clear obstacles and their labels. Allocate separate centerlines
  through shared free corridors.
- [ ] **Keep labels and final styling attached to the path.** Try a measured label on an eligible
  straight run or alongside its own long vertical leg. Prefer a run close to the route midpoint and
  clear of nodes, ports, arrowheads, other labels and bridges. If the label cannot fit, try the next
  legal candidate or reserve space before repeating placement. Simplify duplicate and collinear
  points before measuring bends. Round elbows only inside their cleared area and draw small bridges
  only at proper crossings with adequate space on both sides. Use the same geometry in the app,
  print and export.

F01 acceptance uses the two authored edge identities. Both routes must stay on the local right of the
annotated save branch when the independently checked corridor is open, preserve the arrow and its label,
and strictly shorten the path. Neither route may add an intersection across the forward reading path,
share a segment with the opposite direction, or cross the unrelated recovery and outcome branches that
the old detour crossed. Check the separate Open/Read directions, the readiness self-loop, and the direct
completion path in the same fixture. Require the clear F04 links to stay straight and a blocked return
to retain a legal outside corridor. Replay the rotations and compare numbers in native coordinates
before fit and pan.

#### B. Resolve the dense cases with measured escalation

- [x] Improve long cyclic horizontal corridors and the four-link dense-join fixture at fixed
  node positions. F02 has ten proper crossings and clear label bounds. Both outer dense links are
  straight and the two inner links retain their crossing. The measured F01, F03 and F04 routes
  passed the comparison. [Completed routing slice](../Done/F02AndDenseJoinRouting_2026-12-09.md)

- [x] **Implement the first bounded orthogonal search.** In cyclic LR and RL flowcharts, two directional
  sweeps per row of selected orthogonal tracks keep the incoming axis and charge bends.
  The Manhattan lower bound prunes paths that exceed the incumbent travel allowance. The search
  uses the original ports and includes the incumbent corridor plus nearby outside tracks.
  One row consumes one layout event. Cap the work at 16 candidate links, 32 tracks on each axis,
  64 measured obstacles, 192 peer legs and 120,000 collision checks per link. Publish at most eight
  vertices when the candidate improves crossing count or route cost and its geometry and caption
  clear the obstacles. The incumbent supplies a deterministic fallback. Native DirectWrite geometry
  comparisons reduced F02 from ten crossings to seven and F03 from six to two. The F01 and F04
  guards and dense joins passed. The grouped F03 variant retained nine crossings and its original
  extent. The capacity probe retained all 256 nodes and 512 links across one-event and batched runs.
  The paired performance and producer qualification gates remain under section C.
  [Orthogonal visibility routing reference](https://users.monash.edu/~mwybrow/papers/marriott-diagrams-2014.pdf) · [ELK fixed-node routing](https://eclipse.dev/elk/reference/algorithms/org-eclipse-elk-alg-libavoid.html)
- [x] **Compact native trees and F01.** Measure each mind-map subtree before placing siblings.
  Keep the Notebook example in one row. Test the F01 document rejection return, the two
  parallel analysis tracks and the straight frame-to-decision connection. Record diagrams
  with the high-contrast palette and keep focus-only changes from revealing the caret.
  Producer qualification and consumer adoption remain separate.
- [x] **Route a shared enclosure as a unit.** Route before sizing the inner and outer frames.
  Grouped F03 now has the same two proper crossings as the ungrouped fixture, down from
  nine. Include all turns and captions in the enclosure. A single chain can cross nested
  borders perpendicularly with the measured title and caption clear of the line.
- [x] **Order ER ports by the opposite entity.** Keep each endpoint's measured marker
  slot and authored multiplicity when two incoming or outgoing declarations are reversed.
- [ ] Extend the boundary search to branching mixed memberships, explicit subgraph
  endpoints and independent nested directions. Keep a collision-checked fallback when
  competing titles or labels exhaust the available corridor.
- [x] **Try the layered order on flowcharts too (2026-12-26).** Flat, grouped and self-looping flowcharts
  of up to 128 nodes plus links compare a layered plan with the corridor plan. With installed fonts
  the reported Copy diagram goes from 6 crossings to 1, Move from 53 to 2, and the operation-state
  diagram from 1981 to 980 DIP wide with 2 crossings in both.
- [ ] **Improve ranks when collision comes from placement.** Use F02, grouped F03 and the dense joins to
  distinguish a routing problem from a bad order. Compare deterministic DFS and bounded greedy feedback-edge
  selection while preserving the main forward chain and authored directions. Carry long forward edges through
  intermediate ranks with virtual segments. Use forward/backward median or barycenter sweeps and bounded
  adjacent swaps with stable authored-order ties. Keep the candidate only when native whole-route crossing
  and detour checks improve. Try longest-path slack and Brandes–Köpf-style alignment for siblings and vertical
  chains before evaluating a different ranker. Reserve measured label, port and lane widths before final
  compaction, including space for cross-group endpoints.
- [x] **Order flat state and class diagrams together with their long links.** The bounded native
  route uses normalized barycenter and endpoint seeds, insertion sweeps, two-sided compaction,
  measured label bands and separate ordered ports. The exact RedTilde S01, S02 and C01 examples
  have 2/0/0 proper crossings and 46/20/22 turns. In the 2026-12-12 Mermaid Live comparison
  (v12.4.1, dark, ELK), the same sources had 5/1/0 crossings and 60/26/24 turns. Count strict
  intersections of orthogonal centerlines, replacing bridge arcs by straight runs and rounded
  elbows by their corners. This compares the rendered examples with their respective typography.
  The controlled equal-box experiment below remains open.
- [x] **Separate nearby bridge turns.** Solve the bend offsets together on a fixed face.
  S01 has two proper cancellation crossings. The digest turns and captions clear the
  crossing line by at least 20 DIPs without adding turns, length or rank space.
- [x] **Reorder the incoming lanes and reconsider the face used by a branch.** A state join
  can bypass multiple outgoing arcs by exchanging two arrival slots and sliding a return elbow.
  S01 now has one crossing with 45 turns. S02 and C01 retain zero crossings and 20 and 22 turns.
  The cyclic flowchart search considers both orientations. The measured F02 dropped from seven
  crossings to three and from 46 turns to 44. F03 and the common-frame variant dropped from
  two crossings to zero and from 26 turns to 24. These are local DirectWrite measurements.
- [x] Measure F01–F04 in TB, BT, LR and RL. F01, F03 and F04 have zero crossings.
  F02 has three crossings and 44 turns horizontally, four and 46 vertically. Reserve 8 DIPs
  between parallel segments with more than 16 DIPs of overlap. Keep arrow markers attached
  to the authored transition when equal-caption arrivals exchange ports.
- [ ] Extend the bounded search beyond monotone tracks and common frames. Keep incoming direction in
  each state to charge for each bend. Reject regressions in label clearance, shared tracks, balance
  and total bends. For small planar regions, compare minimum-bend flow on a fixed embedding.
  Prefer the prior order when a small edit admits equally readable results.
- [ ] **Compare independent references.** Feed the same authored IDs, measured boxes, labels and group
  constraints into a pinned offline elkjs run. Compare its crossing, detour and bend metrics at the same
  input dimensions. Use OGDF for independent rank and ordering comparisons. Freeze the reference versions,
  options and input data so a tool update cannot silently change the target.
  [ELK Layered](https://eclipse.dev/elk/reference/algorithms/org-eclipse-elk-layered.html) · [elkjs](https://github.com/kieler/elkjs) · [OGDF SugiyamaLayout](https://ogdf.github.io/doc/ogdf/classogdf_1_1_sugiyama_layout.html)

#### C. Qualify and adopt

- [ ] **Gate native routing risk.** Require exact topology, arrow orientation, labels, endpoint shape,
  positive clearance and no unintended overlap. Check dense crossing bridges, parallel and opposed edges,
  nested groups, Unicode labels, narrow panes, and state/class/ER marker placement. Compare repeated
  preparation and multiple work-slice sizes for deterministic coordinates and cancellation. Measure paired
  Release layout time and scratch/retained memory on the baseline and near-limit fixtures. Preserve reachable
  source and the typed fallback when the native budget is exhausted. Validate finite export bounds and
  matching editor, viewer, print, SVG and transparent raster geometry.
- [ ] **Carry the same cases into RedTilde.** After producer qualification, adopt the exact SDK pin. Rerun
  the gallery and compare F01/F02/F03/F04 at the same viewport, DPI and theme in Compose and Split.
  Check fitted and zoomed readability, local pan, transparent clipboard export, print and reading order.
  Capture source, build, pin and measured route evidence. Update
  [controls and layout](../../UI/UI_ControlsAndLayout.md) and [validation](../../Testing/Testing_Validation.md)
  as each policy ships.

## 3. Publish a common diagram representation

- [x] Expose owner-checked hit and visual bounds for a currently acknowledged native diagram, plus an
  immutable prepared snapshot or a bounded request to prepare a natural-size scene. Define document,
  publication, object, style/measurement and device identities for lookups and replay. A stale hit or
  completion gives a typed refusal and cannot bind to a replacement diagram.
- [x] Reuse the same measured labels, nodes, paths, markers and draw order for editor paint, viewer
  replay, print and export. Support a transparent surface and explicit bounds including strokes, text
  and heads. Keep raster textures/device resources separate from portable geometry. Cover every
  admitted diagram family and its text or shape primitives before promising export for that family.
- [x] Encode self-contained SVG with glyph outlines and a transparent raster from the
  recorded diagram. RedTilde handles clipboard formats and PNG delivery.
  [Public export API](../../../include/DxUi/NativeDiagramExport.h)
- [ ] Extend the transparent export and cross-application paste matrix to every new family,
  including Timeline. Compare glyphs, alpha edges and authored colors in real receivers.
- [ ] Test empty, oversized and stale requests, alpha and geometry equivalence, failed preparation,
  memory bounds and device replacement. Repainting or transforming the view over a current scene
  should reuse preparation. Clean paint and unrelated edits must meet the existing budgets.
  [Performance and resource contract](../../Core/Core_PerformanceAndResources.md)

## 4. Close shared syntax and editing gaps

- [x] Establish the eight-profile consumer baseline and the positive and refusal math corpus.
- [x] Add native Timeline with sections, repeated periods, multiple events, measured text,
  model limits, refusal recovery, accessible order and raster checks.
- [ ] Add flowchart group-boundary endpoints and nested
  direction in bounded slices. Grouped node endpoints such as F03's `A --> B & C` already parse.
  For sequences, start with safe static `loop`, `alt`/`else` and `opt` regions and gate activation bars
  on lane and reading-order proof. Keep interaction directives, arbitrary CSS, executable extensions
  and the intentional rejection specimens covered. [Mermaid sequence syntax](https://mermaid.js.org/syntax/sequenceDiagram.html)
- [ ] Strengthen inline baselines, spacing, arrays and typed failure oracles. Bare environments and
  numbered equations/references require a document identity and navigation contract before implementation.
  [KaTeX notation reference](https://katex.org/docs/support_table.html)
- [x] Recognize a complete logical line `$$...$$` in RichMarkdown. Fixtures cover exact source and body
  spans, quotes, lists, table interruption, whitespace, code, escapes, ambiguous dollar runs, adjacent
  prose, unsupported TeX, and reopening native source with F2.
- [x] Reproduce and correct title Backspace at a visible boundary with preparation pending.
  The consumer keeps its own Compose and Split input traces.
  - [x] `TestRichMarkdownHeadingBackspaceBeforePreparation` reproduces the source-space deletion
    on RedTilde's pinned library and passes with the shared boundary fix. It exercises immediate
    repeat input, ATX and Setext titles, a quoted heading with closing hashes, an emptied title,
    a literal hash, Source mode, and exact Undo and Redo.
  - [x] TestRichMarkdownEnterAfterHeading covers prepared empty headings, trailing
    ATX hashes, a quoted Setext title, native input, exact line endings, and Undo and Redo.
    RedTilde's hidden Compose and Split replay exposed the prepared empty-title Backspace case.
  - [x] Two consecutive printable-text grapheme erasures across strong, code and link bodies use
    the retained semantic ownership while new layout is pending. The structural erasure removes
    the empty wrapper and keeps its own Undo step.
- [ ] Extend existing heading lookup, table commands and menu or popup primitives only for demonstrated
  gaps. Test duplicate/Unicode/encoded heading fragments and stale target rejection. For tables, carry
  revision-local cell identities and affinity through wrap and padding; validate any new range, move or
  paste transaction, and verify Table/Grid UI Automation identity and navigation. For popup fixes, test
  actual invoker bounds, keyboard and IME handling, DPI and narrow windows across supported hosts.
  RedTilde determines the style list, table surfaces, focus destinations and localized actions.
  - [x] A collapsed caret in a current Rich table can paste tab-separated text as one rectangular
    edit. The planner preserves surrounding source and alignment, materializes only affected padded
    cells, and refuses malformed, ragged and out-of-bounds blocks. The native clipboard regression
    checks the normal shortcut, exact source, caret, Undo and Redo with private clipboard data.
  - [x] Graphical table ranges use cell frames and revision-local identity. Native regressions drive
    reverse drag, keyboard extension, a wrapped row, empty and padded cells, mismatched paste,
    exact-size TSV replacement, Undo/Redo, reflow and Escape.
  - [x] Successful local heading links report their origin for the application's return shortcut.

  - [x] Add scope selection for a row, column or table on current editable geometry.
    Preserve the pending caret reveal across a read-only link draft.

### Table sizing, graphical keys and code copy, 2026-12-11

The shipped RedTilde table examples report isolated final characters in Quantity, Samples and Complete.
The measured preferred and minimum widths now reserve room for final DirectWrite placement. Native
fixtures cover the exact table text across the supported text scales. Graphical line and paragraph
movement, Ctrl deletion during reflow, and successful code copy have independent editor checks.
Consumer adoption requires a qualified SDK and matching Compose and Split tests.

## Validation and adoption

- [ ] Write the shared API and behavior into the owning UI, rich text, rendering and validation contracts as
  each slice lands. Run the relevant Foundation, EditorControls, Accessibility and Embedded cases with
  exact expected output. Use the ordinary affected route, six-profile build matrix, x64 runtime matrix
  and real ASan detection. Record native ARM64 runtime evidence for any ARM64 behavior claim. Keep
  approved physical accessibility/TSF and desktop results explicit. Compare paired Release cold and
  warm preparation, repeated zoom/replay/export, allocations, retained geometry and clean/dirty/idle cost
  against the pinned baseline, with hardware and WARP observations identified.
- [ ] Deliver verified exported headers, any capability changes, source/SDK evidence and a compatible
  consumer upgrade path. Prefer additive seams. If an API revision is required, review it through
  [the consumption contract](../../Build/Build_ToolchainAndConsumption.md) and sequence a separate
  RedTilde pin review. Close each shared slice with its test and verified commit. Keep the consumer's
  on-canvas, clipboard and release evidence in RedTilde's plans.
