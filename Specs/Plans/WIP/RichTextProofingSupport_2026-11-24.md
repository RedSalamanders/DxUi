# RichText proofing and Markdown decoration infrastructure (`DX-SPELL-1`–`DX-SPELL-8`)

## Metadata

- **HOLD** for `DX-SPELL-1` through `DX-SPELL-7`. The `DX-SPELL-8` drawing change shipped through the existing API.
- **Created** 2026-11-24 · **Reviewed** 2026-12-13
- **Owner**: DxUi maintainers
- **Planned-at commit**: `f51be47b812372a97a77c58ab74411bc8feacb0b` (`RedSalamanders/DxUi`)
- **Owning contracts**: [repository guidance](../../../AGENTS.md), [specification authority](../../README.md), [architecture](../../Core/Core_Architecture.md), [failure handling](../../Core/Core_FailureHandling.md), [performance and resources](../../Core/Core_PerformanceAndResources.md), [controls and layout](../../UI/UI_ControlsAndLayout.md), [input and accessibility](../../UI/UI_InputAndAccessibility.md), [validation](../../Testing/Testing_Validation.md), and [run evidence](../../Testing/Testing_RunEvidence.md)
- **Coordinated plans**: [Remaining work and qualification](RemainingWork_2026-11-04.md), [Performance and motion](../Done/PerformanceAndMotion_2026-11-13.md) (API 6 history in `A8`), and [Explicit state machines and lifetime safety](../Done/ExplicitStateMachines_2026-11-10.md)
- **Consumer counterpart**: `RedTilde/Specs/Plans/WIP/DxUiProofingSimplification_2026-11-24.md` (currently `HOLD` behind this producer wave and a subsequent `Dependencies/DxUi.lock.json` pin update)

---

## 1. Architectural boundary and motivation

RedTilde introduced these adapters on API 5 and retained them on API 6.
The [consumer plan](https://github.com/RedSalamanders/RedTilde/blob/main/Specs/Plans/WIP/DxUiProofingSimplification_2026-11-24.md)
tracks removal after the replacements ship.

1. Walking `SemanticElement` / `StyleRun` / `DisplaySpan` and raw `MarkdownSyntax` blocks/inlines to mask non-prose spans (`Common/ProseExtractor`).
2. Manually scanning YAML/TOML `FrontMatter` text for top-level keys (`lang:` / `language:`) despite `libfyaml` and `toml++` already running inside `DxUi.lib`.
3. Slicing document decorations into viewport windows (`+/- 2,048` units), hooking scroll callbacks, and backing off `{256, 128, 64}` on `E_BOUNDS`.
4. Cloning and re-submitting filtered decorations on every caret move / active typing debounce expiry, retiring UIA annotation peers unnecessarily.
5. Converting screen `POINT` -> host DIPs -> `TryHitTestTextInputPoint` on right-click even though `RichTextEditor::OnContextMenu` already computes `HitSource(host, point)` internally.
6. Re-inventing boundary-checked disjoint `SourceEdit` builders across mid-word inline delimiters (e.g., `**re**commnd`).
7. Plumbing `_spell.immediatePending` through `WM_PAINT` and `ReconcilePostPreparePlacement` to discover when asynchronous semantic/syntax preparation publishes.

**Hard boundary invariant (permanent):** `DxUi` MUST remain pure text, Markdown, layout, decoration, input, and UIA infrastructure — **zero dictionaries, zero COM spellcheckers (`<spellcheck.h>`), zero user settings, and zero network I/O**.

---

## 2. Planned additions (`DX-SPELL-1`–`DX-SPELL-8`)

### `DX-SPELL-1` — Canonical prose-segment visitors (`TryVisitSemanticProseSegments` + `TryVisitSyntaxProseRanges`)

- **Current anchor**: `TryVisitSemanticWords` in [src/Controls/DxUi.RichSemanticDocument.cpp](../../../src/Controls/DxUi.RichSemanticDocument.cpp) ([include/DxUi/RichSemanticDocument.h](../../../include/DxUi/RichSemanticDocument.h)).
- **Current friction**: `TryVisitSemanticWords` already filters excluded semantic intervals (`Code`, `Html`, `Metadata`, `Math`, `Diagram`, `Image`, `Style::Code`, `Generated`/`Object` spans, literal URLs), then breaks text with `IsWordCharacter`, which excludes `'`, `’`, and `-` — splitting English contractions (`don't`, `won't`) and French elisions (`l'arbre`, `aujourd'hui`, `peut-être`). No comparable prose-interval visitor exists for Source mode over `MarkdownSyntax`.
- **Target API & behavior**:
  - `SourceResult TryVisitSemanticProseSegments(const SemanticDocument& document, MarkdownRange display, SemanticProseVisitor visitor, void* context, std::size_t& visitedChars)` yielding each contiguous unexcluded prose slice `(std::wstring_view displaySlice, MarkdownRange displayRange)` without altering word-counting APIs (`TryVisitSemanticWords` / `CountWords`).
  - `SourceResult TryVisitSyntaxProseRanges(const MarkdownSyntax& syntax, MarkdownRange source, SyntaxProseVisitor visitor, void* context)` yielding raw source prose intervals for `Paragraph`, `AtxHeading`, `SetextHeading`, and `TableCell` blocks while skipping fences, inline code, inline/display math, HTML, metadata, footnote references, and link/image URL tails (retaining visible link labels).
- **Ownership & failure contract**: Synchronous, pure, allocation-minimal callbacks adhering to `SourceResult` bounds validation and zero exceptions across visitor boundaries.

### `DX-SPELL-2` — Layered decoration channels (`RichTextDecorationLayer`) + viewport-clipped geometry preparation

- **Current anchor**: `TrySetDecorations` and `GetDecorationStatus` in [include/DxUi/DxUi.h](../../../include/DxUi/DxUi.h) and [src/Controls/DxUi.RichTextEditor.cpp](../../../src/Controls/DxUi.RichTextEditor.cpp) (`_state->decorationRectangleLimit = 4096u`, hard `decorations.size() > 256u` cap).
- **Current friction**: `RichTextEditor` owns a single flat `std::vector<RichTextDecoration>` capped at `256` items across the whole document and eagerly maps D2D rectangles for every off-screen item. Independent consumers (e.g., Find vs Spelling) would overwrite each other unless coordinated externally.
- **Target API & behavior**:
  - Add `enum class RichTextDecorationLayer : uint8_t { Consumer, Spelling, Grammar, Diagnostic }` and an overload `HRESULT TrySetDecorations(const RichText::SourceSnapshot& expectedSource, RichTextDecorationLayer layer, std::span<const RichTextDecoration> decorations)` (preserving existing single-layer overload mapped to `Consumer`).
  - Raise logical stored entries per layer to `4,096` (bounded to document scale) while **lazily mapping D2D geometry rectangles only for decorations overlapping the current visible viewport plus bounded overscan** during `PrepareContent`, maintaining the `4,096`-rectangle paint/resource ceiling and zero steady-state allocations on settled frames.
  - Diff UIA annotation peers (`SpellingError`, `GrammarError`) per layer so Find/diagnostic updates never retire unchanged spelling peers.

### `DX-SPELL-3` — Rich context-menu request payload (`SetOnRichContextMenu`)

- **Current anchor**: `RichTextEditor::OnContextMenu` in [src/Controls/DxUi.RichTextEditor.cpp](../../../src/Controls/DxUi.RichTextEditor.cpp).
- **Current friction**: `RichTextEditor::OnContextMenu` already calls `HitSource(host, point)` internally (`L7119`), yet `Control::OnContextMenu` forwards only `(POINT screenPoint, bool keyboardInvocation)`, forcing callers to recompute DPI conversion and `TryHitTestTextInputPoint`.
- **Target API & behavior**:
  - Add `struct RichTextContextMenuRequest { POINT screenPoint; bool keyboardInvocation; RichText::SourceSnapshot source; RichText::Selection selection; std::optional<std::size_t> hitSourceOffset; };` and an additive callback setter `SetOnRichContextMenu(std::function<bool(const RichTextContextMenuRequest&)> callback)` (retaining existing `SetOnContextMenu` intact).
  - For pointer invocations, `hitSourceOffset` carries the exact resolved source offset; for keyboard invocations (`Shift+F10` / Menu key), `hitSourceOffset` defaults to `selection.caret` (or `std::nullopt` with documented semantics).

### `DX-SPELL-4` — Lightweight `O(1)` per-layer decoration suppression (`SetDecorationSuppressionRange`)

- **Current anchor**: `RichTextEditor::TrySetDecorations` (`RetireSemanticAccessibility()`) in [src/Controls/DxUi.RichTextEditor.cpp](../../../src/Controls/DxUi.RichTextEditor.cpp).
- **Current friction**: Suppressing a squiggle under the single word touched by the caret during active typing requires re-filtering and re-calling `TrySetDecorations`, which dirty-marks overlay highlights and retires semantic accessibility peers on every keystroke/timer tick.
- **Target API & behavior**:
  - Add `void SetDecorationSuppressionRange(RichTextDecorationLayer layer, std::optional<RichText::MarkdownRange> sourceRange) noexcept` in `RichTextEditor`.
  - Paint/hit-test/UIA annotation visibility skips decorations intersecting `sourceRange` in `O(1)` without mutating stored decorations, invalidating layout geometry, or rebuilding D2D resources except repainting the affected line.

### `DX-SPELL-5` — Semantic display-range replacement planner (`TryPlanDisplayRangeReplacement`)

- **Current anchor**: `SourceEdit` and `TryApplySourceEdits` in [include/DxUi/RichSemantic.h](../../../include/DxUi/RichSemantic.h).
- **Current friction**: Words spanning inline formatting markers (e.g., `**re**commnd`) map via `SemanticDisplayMap::TrySourceRanges` to disjoint source fragments `[r0, r1]`. Constructing safe multi-fragment `SourceEdit` vectors requires delicate lifetime and boundary logic (note `SourceEdit::replacement` is a borrowed `std::wstring_view`).
- **Target API & behavior**:
  - Add `SourceResult TryPlanDisplayRangeReplacement(const SemanticDocument& document, MarkdownRange displayRange, std::wstring_view replacementText, std::vector<SourceEdit>& outEdits)` ensuring `outEdits` are sorted, non-overlapping, boundary-valid, and borrow directly from `replacementText` (preserving outer delimiters on `fragments[0]` and clearing trailing fragments).

### `DX-SPELL-6` — Read-only front-matter scalar query (`MarkdownSyntax::TryGetFrontMatterScalar`)

- **Current anchor**: `MarkdownSyntax` ([include/DxUi/MarkdownSyntax.h](../../../include/DxUi/MarkdownSyntax.h)) and front-matter diagnostics in [src/Controls/DxUi.RichSemanticDocument.cpp](../../../src/Controls/DxUi.RichSemanticDocument.cpp).
- **Current friction**: `MarkdownParser` already parses leading YAML 1.2.2 (`libfyaml`) and TOML 1.0.0 (`toml++`) envelopes (`MarkdownBlockKind::FrontMatter`) during syntax analysis, but exposes no read-only key lookup.
- **Target API & behavior**:
  - Add `[[nodiscard]] std::optional<std::wstring> TryGetFrontMatterScalar(std::wstring_view key) const` returning a validated top-level UTF-16 string scalar (e.g., `lang`, `language`) only when the envelope is valid and non-diagnostic, keeping parser ownership internal.

### `DX-SPELL-7` — Semantic and syntax publication notifications (`SetOnSemanticPublished` / `SetOnSyntaxPrepared`)

- **Current anchor**: `RichTextEditor` preparation lifecycle (`GetSemanticDocument()`, `GetMarkdownSyntax()`).
- **Current friction**: Right after `TrySetText` or a view change, `SemanticDocument` is not yet built until preparation advances. Consumers initiating background analysis (spell checking, outline refresh) must either check inside `WM_PAINT`/post-prepare messages or poll preparation state.
- **Target API & behavior**:
  - Add additive lightweight notification callbacks (matching existing `SetOnTextChanged` / `SetOnSelectionChanged` lifetime semantics with weak/token safety) invoked once immutable `SemanticDocument` or `MarkdownSyntax` preparation publishes a new revision on the owner thread.

### `DX-SPELL-8` — Familiar smooth wavy squiggle underline rendering (`RichTextDecorationKind::Squiggle`)

- [x] [DxUi #404](https://github.com/RedSalamanders/DxUi/pull/404) added `PrepareSquiggle` and
  `DrawSquiggle` in [the editor](../../../src/Controls/DxUi.RichTextEditor.cpp). A reusable path joins
  cubic half-waves with horizontal tangents and repeats over the visible width. The source decorations
  and annotation peers retain independent ranges.
- [x] [TestRichTextEditorSpellingSquiggleIsContinuousAcrossThemes](../../../Tests/Controls/Controls.Tests.RichTextEditor.cpp)
  compares undecorated and decorated Source text at the host DPI. It checks every interior column,
  smooth transitions and wave height across two adjacent fragments in light, dark and high contrast.
- [x] [DxUi #405](https://github.com/RedSalamanders/DxUi/pull/405) retained this path in the qualified API 6
  SDK at `f6d8afb61`. Release passed 23 of 23 x64 and 21 of 21 ARM64 suites without skips.
  [RedTilde #272](https://github.com/RedSalamanders/RedTilde/pull/272) adopted the wave.
  [RedTilde #273](https://github.com/RedSalamanders/RedTilde/pull/273) retained it for independently
  scrolled Split panes.
- [ ] Verify the full DPI and theme matrix below, including Paper, and retain paint allocation,
  clean, dirty and hidden resource measurements. A host-DPI pixel test covers only one part of that matrix.
- **Target rendering contract**:
  - Render `RichTextDecorationKind::Squiggle` as a continuous, symmetric sine-like wave (`~1.5–2.0` DIP peak-to-peak amplitude, `~4.0–5.0` DIP full period/wavelength, `~1.1–1.25` DIP stroke width with rounded caps/joins) positioned cleanly beneath the run's baseline/descenders and clipped symmetrically to `[first, last]` along the viewport.
  - Use connected periodic quadratic/cubic Bezier segments or a cached/pooled `ID2D1PathGeometry` / stroke style (`ID2D1StrokeStyle` with `D2D1_CAP_STYLE_ROUND`, `D2D1_LINE_JOIN_ROUND`) prepared cleanly with **zero steady-state heap or D2D factory allocations during composition/paint** and crisp pixel snapping across 100%–200% DPI scales and Light/Dark/Paper/High-Contrast themes.

---

## 3. Phased execution plan

- [ ] P1 remains on hold. Retain the block and soft-break boundaries that the consumer checks
  with `flowcharts` and `These`. Preserve a single provider word across transparent emphasis.
- [ ] P2 still needs layering, suppression, scaling and resource evidence. Keep the existing wave.
- [ ] P3 still needs the context-menu and publication interfaces. API 6 already shipped, so review
  compatibility against the current headers and coordinate any required revision before handoff.

| Slice | Scope | Primary Files | Qualification Required |
| --- | --- | --- | --- |
| **Slice P1 — Pure RichText & Markdown helpers (`DX-SPELL-1`, `DX-SPELL-5`, `DX-SPELL-6`)** | Implement semantic/syntax prose-segment visitors, display-range multi-fragment `SourceEdit` planner, and `TryGetFrontMatterScalar` (reusing `libfyaml`/`toml++` parse artifacts). | `include/DxUi/RichSemanticDocument.h`, `include/DxUi/RichSemantic.h`, `include/DxUi/MarkdownSyntax.h`, `src/Controls/DxUi.RichSemanticDocument.cpp`, `src/Controls/DxUi.RichSemantic.cpp`, `Tests/Controls/` | Unit tests for contractions, elisions, surrogate boundaries, mid-word `**re**commnd` round-trip, YAML/TOML scalar extraction, malformed front-matter refusal; `validate.ps1`, zero warnings across 6 profiles. |
| **Slice P2 — Layered viewport decorations and suppression (`DX-SPELL-2`, `DX-SPELL-4`, `DX-SPELL-8`)** | Add `RichTextDecorationLayer`, 4,096 entries per layer, viewport-clipped rectangle mapping, per-layer UIA annotation updates and `SetDecorationSuppressionRange`. Preserve continuous waves across adjacent fragments. | `include/DxUi/DxUi.h`, `src/Controls/DxUi.RichTextEditor.cpp`, `Tests/Controls/` | Check 4,096 decorations, scrolling, `E_BOUNDS`, UIA spelling and grammar peer retention, WARP across DPI and themes, allocation-free paint and clean, dirty and hidden resources and performance. |
| **Slice P3 — Rich context menu and publication callbacks (`DX-SPELL-3`, `DX-SPELL-7`)** | Add `SetOnRichContextMenu`, `SetOnSemanticPublished` and `SetOnSyntaxPrepared`. Record the API decision and update the controls, input and accessibility contracts and docs. | `include/DxUi/DxUi.h`, `src/Controls/DxUi.RichTextEditor.cpp`, `Specs/`, `docs/`, `Tests/Controls/` | Pointer and `Shift+F10` offsets, callback reentrancy and teardown, gallery and docs review, six build profiles and x64 Debug, Release and ASan runtime suites. |

---

## 4. Consumer handoff criteria

When `P1`–`P3` land and pass DxUi qualification on `main`:

1. Record the new `DXUI_API_REVISION` and qualified commit SHA.
2. Consumer adoption (`RedTilde/Specs/Plans/WIP/DxUiProofingSimplification_2026-11-24.md`) updates `Dependencies/DxUi.lock.json` cleanly in its own PR while deleting RedTilde's superseded `ProseExtractor`, viewport decoration slicing, scroll re-projection, `immediatePending`, and coordinate hit-test adapter code in the same change.
