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
direction and fan-in fixes. Keep those guarantees and fixtures. Use [Performance and Motion](PerformanceAndMotion_2026-11-13.md)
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

- [ ] Copy exact bodies and needed container context as standalone upstream fixtures, with provenance to the
  committed RedTilde sources. Keep the fixture runner independent of a sibling checkout. The consumer census
  covers 39 intended diagrams and 56 intended equations across 23 sample documents. A hidden 96-DPI WARP
  probe against the pinned engine found 13 distinct diagram layout refusals, seven at a 760 px host and two
  at both 1,280 and 1,920 px. All 13 had Diagram semantics before layout. Use the consumer plan's named
  inventory as the checklist. Preserve its 13 intentionally rejected objects as negative controls with both
  supported neighbors.
- [ ] Start with `complex-flowcharts.md` F02 and `complex-state-and-class-diagrams.md` S01. Isolate excessive
  extents, search or placement exhaustion, and clipping from authored size and grammar limits. Report the exact
  refusing phase, dimensions and work counters. Fix the route or layout at its source, then verify F01/F03,
  S02/C01/C02, two label/branch samples, and the narrow sequence, state, Gantt and mind-map samples.
  Keep the original labels, directions and topology. Qualify compact or natural geometry at small widths
  with complete bounds so the consumer can fit or pan a rendered object. Preserve typed exact-source refusal
  for genuine unsupported, malformed and over-budget input.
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

- [ ] **Characterize the pinned route.** Use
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
- [ ] **Simplify and round safe bends.** Remove redundant segments and short backtracking jogs before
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

## 3. Publish a common diagram representation

- [ ] Expose owner-checked hit and visual bounds for a currently acknowledged native diagram, plus an
  immutable prepared snapshot or a bounded request to prepare a natural-size scene. Define document,
  publication, object, style/measurement and device identities for lookups and replay. A stale hit or
  completion gives a typed refusal and cannot bind to a replacement diagram.
- [ ] Reuse the same measured labels, nodes, paths, markers and draw order for editor paint, viewer
  replay, print and export. Support a transparent surface and explicit bounds including strokes, text
  and heads. Keep raster textures/device resources separate from portable geometry. Cover every
  admitted diagram family and its text or shape primitives before promising export for that family.
- [ ] Serialize bounded, self-contained SVG with a tight viewBox, preserved Unicode labels and authored
  fills, and a transparent outer canvas. Define glyph handling so expected fonts and text extents survive
  in receiving applications. Emit only data from the admitted model, with escaped text and no active,
  external or remote content. For PNG delivery, expose off-screen RGBA or premultiplied BGRA with explicit
  format/stride and color/alpha semantics, padded bounds and bounded allocation. Keep arrows, gradients
  or supported style fills, edge antialiasing and untouched alpha-zero pixels correct. Consumer owns the
  clipboard operation and can use its PNG encoder.
- [ ] Test empty, oversized and stale requests, alpha and geometry equivalence, failed preparation,
  memory bounds and device replacement. Repainting or transforming the view over a current scene
  should reuse preparation. Clean paint and unrelated edits must meet the existing budgets.
  [Performance and resource contract](../../Core/Core_PerformanceAndResources.md)

## 4. Close shared syntax and editing gaps

- [ ] Qualify the current eight Mermaid families and the positive/rejection math corpus before expanding
  syntax. If accepted by the consumer support scope, add flowchart group-boundary endpoints and nested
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
- [ ] Reproduce the Compose title Backspace trace using the same source, visible caret, affinity, input,
  source-region state and publication timing in a standalone editor. Fix shared boundary editing where
  reproduced. Cover ATX/Setext, quote/list nesting, empty title, literal hashes, grapheme-safe joins,
  hidden markers, revision-current maps and exact one-transaction Undo. Keep RedTilde's original path
  in its consumer tests.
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
