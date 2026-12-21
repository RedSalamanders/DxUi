# Red-team audit remediation — `DxUi` (`main` and the performance and motion part 2 branch)

Non-normative execution record. Two red-team audits of 21 December 2026 are merged here on the developer's instruction of the same day: one of `main` (`aa298ad7f..d913ddae3`, 53 code files, findings `DX-MAIN-01` to `DX-MAIN-08`) and one of the branch `ej/dxui-performance-motion-part2-20261218` against `main` (`d913ddae3..36e9eca21`, findings `DX-PM2-00` to `DX-PM2-07`). Their texts are kept as written; line numbers are of the audited commits and have moved since.

## How it is worked

- The developer's decisions (21 December 2026): "Yes, verify and fix", then "fix all that before continuing the plan". Every finding is verified against the code first. A finding that holds is corrected on the part 2 branch with a test that shows the fault first; a finding that does not hold is recorded with the reason. No new item of the [part 2 plan](PerformanceAndMotionPart2_2026-12-13.md) is started before the corrections are integrated and proven.
- "Trigger & Impact" and "Concrete Fix" below are the audits' claims and proposals, not verified facts or orders: the line "Verification" under a finding, once written, is what the code shows, and it wins where the two differ.
- The corrections land on the part 2 branch, also for the findings in code that is on `main`. If `main` corrects the same code meanwhile, the next merge of `main` into the branch settles the two.
- The line numbers in the audits' text are those of the commits they audited (`d913ddae3` for `main`, `36e9eca21` for the branch). The corrections move the code, so a line number below may no longer name the same statement: go by the function it names.
- Rewriting the branch's history (`DX-PM2-00`) is not started without the developer's own decision.
- Status values in the table: `Open, to verify`; `Verified: ...` with what holds; `Corrected (<commit>)`; `Does not hold`.
- Owning domain specifications likely touched: `Specs/UI/UI_ControlsAndLayout.md`, `Specs/UI/UI_InputAndAccessibility.md`, `Specs/Rendering/Rendering_Win32Host.md`, `Specs/Core/Core_PerformanceAndResources.md`, `Specs/Core/Core_FailureHandling.md`, `Specs/Testing/Testing_Validation.md`.

## Priority overview

| ID | Severity | Area | Status |
| --- | --- | --- | --- |
| `DX-MAIN-01` | High | `PaperFlow::Prepare` 2-column narrow→wide transition, divide-by-zero `scale`, band merge dropping `wide` | Verified: 1 of 3 claims holds in part; being corrected |
| `DX-MAIN-02` | High | `TrySetAppearance` leaves `PaperHeading::references` and `citationStyle` unvalidated (Debug abort + invalid UTF-16) | Verified: holds, one part worse (a process end); to correct |
| `DX-MAIN-03` | High | `paperHeadingChanged` skips semantic rejection reset, UIA retirement, and image cancellation | Verified: holds (3 of 3); to correct |
| `DX-MAIN-04` | High | `PaperFlow::PageAt` empty `_pages` underflow & `NaN` UB + `DrawPageOutlines` finiteness guard | Verified: holds in part (a NaN top through `SetBounds`); being corrected |
| `DX-MAIN-05` | Medium | W9.2 `WindowHost` stale `_hiddenReleaseRequest` survives show / `RenderInitialFrameForShow()` / `WM_SETREDRAW(FALSE)` | Verified: holds, sequence B wider; to correct |
| `DX-MAIN-06` | Medium | `SvgLength` / `SvgViewBoxSize` UTF-16→`char` truncation, `+inf` overflow skipping `viewBox` fallback, XML whitespace | Verified: 1 of 3 holds, 1 in part; to correct |
| `DX-MAIN-07` | Medium | `PaperText` breaks Markdown abbreviations, splits UTF-16 surrogate pairs per code unit, skips work budgets | Verified: 1 of 3 holds, 1 in part; to correct |
| `DX-MAIN-08` | Medium / Low | Wide-section `Quote`/default `Callout` zero right padding; `TryReadYamlFrontMatter` `\0` escapes / `CheckYamlKeys` / flow ranges; MSVC Debug `noexcept` default-ctor hazards | Verified: padding, four constructors and the YAML ranges hold; to correct |
| `DX-PM2-00` | Blocker (Hygiene) | 127 raw measurement files (12.12 MB / ~700K lines, incl. 692,108-line JSON + 72 PNGs) committed to git | Counted: true. Decision owed (history) |
| `DX-PM2-01` | High | `Grid::RowGlide` stale `drawn` after region-painted glides -> backward teleports & phantom re-glides | Corrected (`4aed6303a`); one test pass to add |
| `DX-PM2-02` | High | Re-entrant embedded-host invalidation UAF & null derefs (`Tree`, `TabControl`, `TagPicker`, `Menu`) | Corrected (`a8a79d7ee`, `34d897492`); wider than stated; 3 more places of the kind seen beside |
| `DX-PM2-03` | High | Unbalanced D3D11 `Map`/`Unmap`, D2D1 clips, `PaintInSubtreeScale` restore, & `catch (...)` violations | Corrected in part (`a8a79d7ee`, `c60829bd4`, `34d897492`); the layers, Markdown and menu parts being corrected |
| `DX-PM2-04` | Medium-High | Unclamped `ModelRowRun::count` integer overflow & `preparedTreeRows` vs `ITreeRowAvailability` UIA desync | Run count corrected (`34d897492`); one decision owed (prepared rows) |
| `DX-PM2-05` | Medium | Leaked `_motion` blocks (`Tree`, `ComboBox`), `Expander::OnHidden()` visibility, `FindUnseenPictures`, `PanelLayoutGlide` device-loss leak | Corrected (`aed65c5ef`, `c60829bd4`) except the `Tree`'s block (to do) and the `Expander`'s stale visibility (left) |
| `DX-PM2-06` | Medium | Frame-verifier paints mutating live `_motion`/`_rowState` & firing `SendRowWant`/`RequestHighlightFrames` | Corrected (`aed65c5ef`, `34d897492`) |
| `DX-PM2-07` | Medium / Low | Small-bounds inverted accent rects (`TextField`, `ComboBox`), `RenderSnapshotBody` `uint64_t` overflow, `MoveSliderThumb` null-init | Corrected (`aed65c5ef`) for the 2 that hold; the `ComboBox` accent's width stays open |

## Findings on `main` (`aa298ad7f..d913ddae3`)

### `DX-MAIN-01` [HIGH] `PaperFlow::Prepare` 2-column narrow→wide transition, non-positive band height, and dropped `wide` on merge
- **Verification (21 December 2026):** Read only, nothing built or run. Claim 1 HOLDS IN PART: at a width change `Prepare` keeps `column` and starts from the last span alone, ignoring column 0; the audit's route is wrong for a callout that ends in text (its pad merges into the last narrow line); the fault is reached when `wideUntil` falls inside a panel callout whose last child is a fenced code block (Subtle style, two columns), and gives a wrong picture, not a crash. Claim 2 DOES NOT HOLD: every band push in `BuildPaperFlow` is guarded, a zero height gives a scale of 1, and no caller can make an inverted band. Claim 3 is true of the code and NOT a fault: the proposed `previous.wide || band.wide` must not be applied, since it would create the fault of claim 1 for ordinary text callouts that are placed correctly today. Correction: on a width change start below the lowest span of the page with `column = 0u`; the callout's bottom pad is wide only when the callout ends before `wideDisplay`.
- **Locations:** `src/Controls/DxUi.RichPageFlow.h:145-182`, `src/Controls/DxUi.RichSemanticGeometry.cpp:1283-1312`
- **Trigger & Impact:**
  1. In `BuildPaperFlow` (`DxUi.RichSemanticGeometry.cpp:1288-1292`), a callout panel starting before `wideDisplay` and extending past `wideDisplay` emits its bottom pad band with `wide = true` after inner narrow lines (`wide = false`). Sorting by `top` yields `wide: true -> false -> true`. In `PaperFlow::Prepare` (`DxUi.RichPageFlow.h:145-149`), `spanOpen && wasWide != band.wide` sets `spanOpen = false` and `columnStart = _spans.back().bounds.bottom - pageTop + ...` **without resetting `column = 0u`** and **ignoring column 0's bottom**. From `column == 1`, line `179` computes `left = _paper.leftDip + 1 * (fullWidth + _paper.columnGapDip)` — placing the wide span completely off the right edge of the page — and vertically overlapping column 0 whenever column 0 is taller than column 1.
  2. Line `181` computes `(bottom - columnStart) / (band.bottom - band.top)`. Any band with `band.bottom <= band.top` produces `+inf`, `NaN`, or negative `scale`, corrupting downstream `Place`/`Hit`/`VisitVisible`.
  3. Band merge (`DxUi.RichSemanticGeometry.cpp:1304-1309`) retains `previous.wide` unconditionally instead of `previous.wide || band.wide`.
- **Concrete Fix:**
  - In `PaperFlow::Prepare`: skip or reject bands with non-finite coordinates or `band.bottom <= band.top`. Maintain `pageBottom` as the maximum `bounds.bottom` across **all** spans on the current page. On `spanOpen && wasWide != band.wide`, set `columnStart = pageBottom - pageTop + (std::max)(6.f, band.top - _spans.back().bottom)`, set `column = 0u`, and set `spanOpen = false`.
  - Guard `bottom - columnStart > 0.f` before computing `scale` (or start a new page when column height is exhausted).
  - In `BuildPaperFlow`: merge `previous.wide = previous.wide || band.wide`, and compute callout bottom-pad `wide` consistently (either from `element.display.last <= wideDisplay` or clamp wide elements at `wideDisplay`).
- **Regression Tests:**
  - 2-column `PaperFlow::Prepare` fixture with `wide -> narrow (col 0 taller than col 1) -> wide`, asserting wide span has `bounds.left == _paper.leftDip` and `bounds.top >= max(col0.bottom, col1.bottom)`.
  - Zero-height (`top == bottom`) and inverted (`bottom < top`) bands producing no `NaN`/`inf`/negative `scale`.
  - Overlapping narrow + wide bands merging to `wide == true`.

### `DX-MAIN-02` [HIGH] Validate `PaperHeading::references`, `citationStyle`, and string invariants in `TrySetAppearance`
- **Verification (21 December 2026):** Read only, nothing built or run; the conductor read the two places of the worst part. Claim 2 HOLDS and is WORSE than stated: a cited reference whose `author`, `year` or `entry` holds a lone surrogate passes `TrySetAppearance`; `AdmitStage` then refuses the block as invalid source and its caller ends the process through `Failure::FailContract(E_UNEXPECTED)`, in every configuration (high). Claim 1 HOLDS IN PART: an unsorted table silently misses the citation; there is no Debug abort (`ranges::lower_bound` checks no order). The missing size cap holds in part (an oversize table ends cleanly in `CapacityExceeded` and the Source fallback). Claim 3 HOLDS (low: only a cast reaches an invalid `citationStyle`). The public header says "Sorted by exact key" and says nothing of what happens otherwise; the neighbouring fields of the appearance are refused with `InvalidSource` through the return value. No public addition is needed: a check inside `TrySetAppearance` and one specification sentence. Conductor's choices for the correction: invalid UTF-16 in any of the four strings, an embedded NUL, an out-of-range `citationStyle` and keys not in ascending order are refused with `InvalidSource`; equal keys stay accepted (the first record wins today and no document forbids them); no new size cap (the capacity path already answers).
- **Locations:** `src/Controls/DxUi.RichTextEditor.cpp:1875-1885`, `src/Controls/DxUi.RichSemanticDocument.cpp:1881-1904, 2013-2048`, `include/DxUi/RichTextPresentation.h:66-78`
- **Trigger & Impact:**
  1. `FindReference` (`DxUi.RichSemanticDocument.cpp:1886`) binary-searches `*paperHeading->references` with `std::ranges::lower_bound(records, key, {}, &PaperReference::key)`. Unsorted input aborts in MSVC Debug (`_ITERATOR_DEBUG_LEVEL=2`) and silently misses citations in Release.
  2. No `IsValidUtf16()` check or length/count cap on `PaperReference::key`, `author`, `year`, or `entry`. Lone surrogates flow directly into `output.Emit` / `output.Generated`, breaking DirectWrite/TSF/UIA UTF-16 invariants.
  3. `paperHeading->citationStyle` is not enum-validated (unlike `softBreakPolicy`, `enterPolicy`, `markdownPresentation` right below); out-of-range values silently fall through to Vancouver formatting.
- **Concrete Fix:**
  - Add `PaperHeading::IsValid()` beside `PaperLayout::IsValid()` in `include/DxUi/RichTextPresentation.h`:
    - Check `citationStyle` is one of `{None, Apa, Ieee, Vancouver}`.
    - Check `title`/`authors`/`authorDetails`/`runningTitle` bounds, `IsValidUtf16()`, no embedded `L'\0'`, and no `\r`/`\n` in single-line `runningTitle`.
    - When `references` is non-null: cap `references->size()` and per-field lengths, check `IsValidUtf16()` and no embedded `L'\0'` on all 4 string fields, and verify strict ascending key order (sorted and unique keys).
  - Call `appearance.paperHeading->IsValid()` in `RichTextEditor::TrySetAppearance`, `SemanticBuilder::SetPaperHeading`, and `PreparedSemanticGeometry::Begin`.
- **Regression Tests:**
  - Reject unsorted `references`, duplicate keys, lone surrogates in `key`/`author`/`year`/`entry`, embedded NULs, oversized vectors/strings, newline in `runningTitle`, and invalid `citationStyle` enum values via `TrySetAppearance`.

### `DX-MAIN-03` [HIGH] Changing `appearance.paperHeading` bypasses semantic rejection reset, UIA retirement, and image cancellation
- **Verification (21 December 2026):** Read only. All three hold: the semantic rejection stays latched (stuck in the Source fallback, normally until an edit; medium); the UI Automation providers are not retired until the next snapshot (the client's effect is inferred); the images are not suspended (a completion in that window is refused and the image is requested again). A trap in the proposed fix: `SemanticBuilder::SetPaperHeading` clears on a POINTER change, so guarding the new resets by a value comparison (`SamePaperHeading`) would bring the fault back for an equal heading in a new object. Correction: the resets run under the setter's own pointer condition, by widening the existing block of `TrySetAppearance`.
- **Locations:** `src/Controls/DxUi.RichTextEditor.cpp:1906, 1961-1983`
- **Trigger & Impact:** `semanticPolicyChanged` only checks `previous.softBreakPolicy != next.softBreakPolicy` (line `1906`). Changing `paperHeading` resets `_state->semantic`, **but skips lines `1967-1977`**: `_state->rejections.semantic` stays latched (permanently stuck in Source fallback after a `CapacityExceeded` rejection), `RetireSemanticAccessibility()` is never called (stale UIA element providers), and `_state->images` is not suspended/cancelled.
- **Concrete Fix:**
  - Compute `const bool paperHeadingChanged = ! SamePaperHeading(previous.paperHeading.get(), next.paperHeading.get());` (see Simplification #1 below).
  - Trigger image suspension/cancellation, `_state->rejections.semantic.reset()`, and `RetireSemanticAccessibility()` whenever `semanticPolicyChanged || paperHeadingChanged`; invoke `TrySetSoftBreakPolicy` only when `semanticPolicyChanged` is true.
- **Regression Tests:**
  - Force semantic `CapacityExceeded` with a large `paperHeading` (`appendReferences = true`), clear/shrink `paperHeading` via `TrySetAppearance`, and assert semantic rendering recovers without an edit, UIA providers are retired, and pending image jobs are cancelled/suspended.

### `DX-MAIN-04` [HIGH] `PaperFlow::PageAt` empty `_pages` underflow and `NaN` UB / OOB read
- **Verification (21 December 2026):** Read only. The empty flow DOES NOT HOLD: the flow is published only after `Prepare`, which always adds a page. The NaN HOLDS IN PART: every caller of `PageAt` checks for finite values except `DrawPageOutlines`, called only by `RichTextEditor::Paint`; the one public route found is `SetBounds` with a NaN top (a NaN bottom is removed by `TextViewport`), and the likely effect is a very long loop, not an out-of-bounds read (inferred, not proven). Correction: a finite and order guard in `DrawPageOutlines`.
- **Locations:** `src/Controls/DxUi.RichPageFlow.h:219-225`, `src/Controls/DxUi.RichSemanticGeometry.cpp:4172-4183`
- **Trigger & Impact:** `PageAt(y)` computes `static_cast<std::size_t>(std::clamp(y / Stride(), 0.f, static_cast<float>(_pages.size() - 1u)))`. When `_pages.empty()`, `_pages.size() - 1u` wraps to `SIZE_MAX`. When `y` is `NaN`, `std::clamp` returns `NaN` and `static_cast<std::size_t>(NaN)` is UB (`0x8000000000000000` on x64), causing OOB indexing in `_pages[page]`. Reachable via `PreparedSemanticGeometry::DrawPageOutlines`.
- **Concrete Fix:**
  - In `PageAt(float y)`: return `0u` when `_pages.empty()` or `! std::isfinite(y)` or `y <= 0.f`; guard `Stride() > 0.f` before division.
  - In `DrawPageOutlines`: bail out if `_pages.empty()` (or `paper.PageCount() == 0u`), `! std::isfinite(top)`, `! std::isfinite(bottom)`, or `top > bottom`.
- **Regression Tests:**
  - Unit tests calling `PageAt` on empty `PaperFlow`, `NaN`, `-inf`, `+inf`, `-100.f`, and `DrawPageOutlines` with `NaN`/`+inf` bounds.

### `DX-MAIN-05` [MEDIUM] W9.2 `WindowHost`: stale `_hiddenReleaseRequest` survives show / `RenderInitialFrameForShow()` and fires under `WM_SETREDRAW(FALSE)`
- **Verification (21 December 2026):** Read only, on the part 2 branch (the pending-release code and its test are the same as on `main`); the conductor read the handler. The premise HOLDS: a show or a primed frame does not clear the pending request, and the handler tests only `IsWindowVisible`. Sequence A HOLDS (low): it needs a message pump between the render and the show; the primed frame is lost, then a repaint. Sequence B HOLDS and is WIDER (medium to low): a redraw block or a hide on an ANCESTOR after the child's show does it too; it breaks two sentences of `Specs/Rendering/Rendering_Win32Host.md` ("A show before the message keeps the chain"; a redraw-blocked window keeps its chain). The test's label is wrong (a show between two hides) though its assertion is right today. Two of the proposed fixes are wrong: do not clear the request in `EnsureSizeDependentResources`, and do not bail out of the handler on `_nativeRedrawSuppressed` (a really hidden window would then keep its memory, and the ancestor case would stay uncovered). Correction: clear the request at `SWP_SHOWWINDOW`, before the effective-visibility test, and when `RenderInitialFrameForShow` has presented; the test's message count changes with it.
- **Locations:** `src/Controls/DxUi.WindowHost.cpp:2738-2766, 5441-5457, 5600-5608, 5753-5767, 7579-7594`; `Tests/Controls/Controls.Tests.FramePacing.cpp:1413-1418`
- **Trigger & Impact:** Neither `SWP_SHOWWINDOW`, `WM_SHOWWINDOW(TRUE)`, nor `RenderInitialFrameForShow()` clears `_hiddenReleaseRequest`, and the `WindowHostHiddenRelease` handler only checks `IsWindowVisible(hwnd) != FALSE`.
  - Sequence A: `SW_HIDE` (posts release) -> `RenderInitialFrameForShow()` (while still hidden) -> message pump -> destroys the freshly rendered initial swap chain and clears `_frameReadyForShow.valid`.
  - Sequence B: `SW_HIDE` -> `SW_SHOW` -> `WM_SETREDRAW(FALSE)` -> message pump -> tears down swap chain during redraw suppression (violating lines `5611, 5747-5752`).
- **Concrete Fix:**
  - Clear `_hiddenReleaseRequest = 0u` in `SWP_SHOWWINDOW`, `WM_SHOWWINDOW(TRUE)`, `EnsureSizeDependentResources`, and `RenderInitialFrameForShow()`.
  - In the `WindowHostHiddenRelease` handler (`5449`), also bail out without releasing if `_nativeRedrawSuppressed || IsFrameReadyForShowCurrent()`.
  - Update `Tests/Controls/Controls.Tests.FramePacing.cpp:1413-1418` (which currently mixes `SW_SHOWNOACTIVATE` between two hides and asserts `DispatchHiddenReleases == 1u`) to test two hides without an intervening show, and add tests for Sequences A and B.

### `DX-MAIN-06` [MEDIUM] `SvgLength` / `SvgViewBoxSize` UTF-16 truncation, `+inf` overflow, and XML whitespace
- **Verification (21 December 2026):** Read only. Claim 1 DOES NOT HOLD: `CreateSvgImpl` refuses every byte at or above 0x80 and every `&` before a length is read (the proposed test passes before any fix). Claim 2 HOLDS (low): a large finite length that overflows to infinity is refused instead of falling back to the `viewBox`, although a length that is already infinite as parsed falls back. Claim 3 HOLDS IN PART, a strictness: a length padded with XML spaces is not read, and with a `viewBox` the image is then accepted at the viewBox's size. Correction: return 0 when the scaled length is not finite, and trim the four XML spaces. `DecodeSvg` has no test today.
- **Locations:** `src/Controls/DxUi.RichImage.cpp:388-437, 583-595`
- **Trigger & Impact:**
  1. `static_cast<char>(unit)` at lines `393` and `418` accepts non-ASCII code units whose low byte matches ASCII (`U+0130` → `'0'`, `U+0170` → `'p'`, `U+012C` → `','`).
  2. Large finite values (e.g., `width="1e37in"`) overflow `length * 96.f` to `+inf`. Because `+inf <= 0.f` is false at line `585`, `CreateSvgImpl` skips `viewBox` fallback and returns `E_INVALIDARG`.
  3. Leading/trailing XML whitespace (`width=" 100px "`) is rejected.
- **Concrete Fix:**
  - Reject any `unit > 0x7Fu` in both `SvgLength` and `SvgViewBoxSize`.
  - Trim ASCII XML whitespace (`' '`, `'\t'`, `'\n'`, `'\r'`) in `SvgLength`.
  - Return `0.f` from `SvgLength` when the scaled result is not `std::isfinite` so line `585` falls back to `viewBox`.
- **Regression Tests:**
  - Non-ASCII `U+0130` in `width`/`viewBox`, whitespace-padded `" 100px "`, and `width="1e37in"` with a valid `viewBox`.

### `DX-MAIN-07` [MEDIUM] `PaperText` breaks Markdown abbreviations, splits surrogate pairs, and skips work budgets
- **Verification (21 December 2026):** Read only. Claim 1 HOLDS, against the specification (`Specs/UI/UI_ControlsAndLayout.md`, the paper abbreviations): a text node with `[`, `@` or a backslash loses its abbreviations, and so do the text siblings joined to it. Claim 2 DOES NOT HOLD: text, spans and runs merge before validation, which sees only the finished block; ordinary text is written the same way. Claim 3 HOLDS IN PART: no budget per step, but the work is linear and bounded, and ordinary text is not budgeted either. Correction, by judgement: the paper token match moves into the cooperative abbreviation work.
- **Locations:** `src/Controls/DxUi.RichSemanticDocument.cpp:1906-2006, 3825-3843`
- **Trigger & Impact:**
  1. `if (...) PaperText(...) else if (... !abbreviations.empty())` skips all abbreviation expansions in any text node containing `[`, `@`, or `\`.
  2. `PaperText` emits unmatched characters via `output.Emit(text.substr(index, 1u), ...)`, splitting UTF-16 surrogate pairs across two `Emit` calls and incurring O(N) per-code-unit overhead.
  3. `ContinuePaperText` greedily appends contiguous `Text` siblings in one `Step()` with no budget check.
- **Concrete Fix:**
  - Batch contiguous unmatched text runs (advancing to the next `[`, `@`, or `\`, keeping surrogate pairs intact) and pass unmatched runs through abbreviation expansion when `!abbreviations.empty()`.
  - Bound `ContinuePaperText` per step (or reuse the existing step budget).
- **Regression Tests:**
  - Paragraph combining `paperHeading` citations/figures + Markdown abbreviation + non-BMP emoji/surrogate pair in the same text node.

### `DX-MAIN-08` [MEDIUM / LOW] Wide `Quote`/`Callout` padding, YAML front-matter edge cases, Debug `noexcept` ctors
- **Verification (21 December 2026):** First bullet (read only): HOLDS, and it is the most common of this audit's faults: any quote before `wideUntil` in a two-column paper loses its right padding; the audit's one-line fix (`WidthFor(element.display.first)`) is right. Second bullet (YAML): a `\0` in a scalar is valid YAML held in a counted string, NOT a fault: it is documented, not refused (a refusal would reject YAML the parser admitted without a diagnostic); the budget literal written twice is a duplication only; `CheckYamlKeys` DOES NOT HOLD (the diagnostics gate already covers it); the flow ranges HOLD and are WIDER: every BLOCK collection reports an EMPTY range at its first key, against the public header's "the YAML body range" (read in the code, to settle by a test), and a closing-token fix alone is not enough since block ends have no extent either. Conductor's choice: the collections get the full ranges the header promises (nothing in the library uses them yet). Third bullet: HOLDS, in Debug builds only, for `headings`, `figures`, `cited`, `footerBefore` and the `Header` strings (a failed proxy allocation gives `std::terminate` instead of the named fatal record); HOLDS IN PART for `PaperReference` (only records the application builds); DOES NOT HOLD for `YamlMetadataNode::scalar` (its one construction is already explicit).
- **Wide `Quote`/default `Callout` padding (`src/Controls/DxUi.RichSemanticGeometry.cpp:3966-3970`):** `else` branch uses narrow `work.state->options.widthDip` instead of `work.state->WidthFor(element.display.first)`, clamping right padding to `0.f` in wide sections. Replace with `WidthFor(element.display.first)`.
- **`TryReadYamlFrontMatter` (`src/Controls/DxUi.YamlMetadata.cpp:295-303, 707-766`, `include/DxUi/MarkdownSyntax.h:395-399`):**
  - Double-quoted `\0` / `\u0000` escapes pass `MetadataUtf8` and survive `TryDecodeUtf8` into `scalar`, silently truncating `.c_str()` callers — reject embedded `'\0'` (matching `MetadataUtf8`) or explicitly document it.
  - Share `ValidateYamlMetadata`'s `4u * 1024u * 1024u` budget constant and run `CheckYamlKeys(graph)` directly.
  - Record closing token `end_mark` on `FYET_MAPPING_END`/`FYET_SEQUENCE_END` so flow `{...}`/`[...]` collections report full ranges (or explicitly document opener-only range semantics).
- **MSVC Debug `noexcept` default-constructor allocation hazards (missing explicit `(0u)` / `(0u, L' ')`):**
  - `src/Controls/DxUi.RichSemanticDocument.cpp:1805, 2008-2010` (`headings`, `figures`, `cited`, `footerBefore`)
  - `src/Controls/DxUi.RichPageFlow.h:351` (`Header::caption`, `Header::family`)
  - `include/DxUi/RichTextPresentation.h:62` (`PaperReference::key/author/year/entry`)
  - `include/DxUi/MarkdownSyntax.h:367` (`YamlMetadataNode::scalar`)

### Seen beside the audit while verifying (not findings of the audit; none started)
- In the Subtle style, when a fenced code block is the first thing of a column or a page, the strip above its first line belongs to no span and is clipped: its language label and the top of its fill would not be drawn (read, not proven). Same cause as `DX-MAIN-01` claim 1: the code frame is not in the bands. It needs a pixel test first, and correcting it can move page breaks: the developer's to decide.
- `Tools/tests/Test-CountedCreation.ps1` fails on `main` and on the branch for three DirectWrite creations of `PaperFlow::PrepareHeader` that are not counted (`CreateTextFormat` once, `CreateTextLayout` twice). It blocks the full validation, hence any push of the branch. The worker that corrects the page flow takes it in a commit of its own.
- `DX-MAIN-02`: whether equal reference keys should be refused, and whether the references need a size cap of their own, are left as they are (see its verification); to revisit if the developer wants them stricter.
- A use after free on an embedded host, NOT corrected and NOT yet verified by the conductor (reported on 21 December 2026 by the worker that corrected the `TabControl`): when the application destroys the PARENT inside a request made while `Panel::AddChild` attaches a child, the new child still points at the freed parent and `Control::PropagateHost` / `InvalidateMeasure` read it. Seen once, through `AddTab`; by reading, any panel can reach it. To reproduce: the `TabControl` destroy test with its "a tab added" cause attaching a page. To verify with a test of its own, then to correct with the same lifetime discipline.
- `ComboBox::ClosePopup` goes on to `MoveMotion` after `LandHighlights`, and `MoveMotion` can ask the host for a tick: by reading only, untested, it may be the same kind of re-entrancy as `DX-PM2-02` on an embedded host (reported on 21 December 2026 by the worker that corrected the `ComboBox`). To prove with a destroy test, then to correct.
- A use after free on `main`, shown by the sanitizer and NOT corrected (reported on 21 December 2026 by the worker that corrected the panels): `FlexPanel::OnHidden` calls `RequestIntrinsicLayout()` and then `Panel::OnHidden()` with no lifetime check; with an ancestor hidden on an embedded host the application can destroy the panel in between. The panels' destroy test skips that one case, with a comment: correct it with a lifetime token and remove the skip.
- `Grid::LandHoverFills` called with no host ends in the same release tick as the `Tree`'s, and its callers go on with the Grid: by reading only, untested (reported by the worker that corrected the `Tree`). To prove with a destroy test, then to correct.
- The panel glide's repaint requests are not declared to UI Automation, as before this work (stated by the worker; not assessed).
## Findings on the part 2 branch (`d913ddae3..36e9eca21`)

### `DX-PM2-00` [T0 HYGIENE] Strip 12.12 MB / ~700,000 lines of raw measurement dumps from git history
- **Verification (21 December 2026):** The count is true (127 files, 700,829 lines, one receipt of 692,108 lines). `main` already tracks 12,576 measurement files, one of 12.4 MB and one receipt of 9.6 MB among them, so keeping evidence in the repository is its practice. Taking the files out and rewriting the branch's history is the developer's decision; not started.
- **Locations:** `Measurements/PerformanceAndMotionPart2_2026-12-13/**` (127 files, 12.12 MB, >94% of branch line delta):
  - `FX9/fx9-async-embedded-warp-x64-release.json` (**9.6 MB / 692,108 lines** in one file)
  - 72 PNGs (diffs and multi-DPI montages)
  - 16 `.txt` logs, 11 `.tsv` dumps, 8 ad-hoc `.ps1` scripts, 2 `.log` files
  - `W5.12/experiment-point2.patch`
- **Concrete Fix:**
  - Archive raw evidence outside git (authorized `<Project>.Perf` root or CI artifact per `test-evidence` policy).
  - Retain only compact summary markdown/receipts in git if required by `Test-DxUiMeasurements` (`Tools/Validation.psm1:161-192`).
  - Rewrite/squash branch history before PR merge so git history does not permanently retain 12+ MB of throwaway measurements.

### `DX-PM2-01` [HIGH] `Grid::RowGlide` leaves `drawn` permanently stale after region-painted glides
- **Verification (21 December 2026):** Corrected on the branch by `4aed6303a` before the verification (the record holds the rows at rest; the paint that starts a glide adds the offsets of the glide in flight). The three cases are covered by the code, two of them by a test; one more pass of the test is owed for a second change right after a landing by a disable. The proposed `drawnValid = false` at a landing is not needed and would lose a correct glide.
- **Locations:** `src/Controls/DxUi.Grid.cpp:2314-2322, 2410, 3045, 5640, 6027, 6050-6056, 6171-6177, 6650-6656`
- **Trigger & Impact:**
  - `NotifyDataChanged()` triggers a whole paint (`wholePaint == true`), recording `rowGlide->drawn` at the pre-glide position (e.g., `y = 0`).
  - Every glide tick — including the final landing frame (lines 2314 to 2321 of the `Grid` source at the audited commit) — calls `InvalidateInk(host, *this, body)`, scheduling a **region paint** (`wholePaint == false`).
  - Because `rowGlideRecord = rowGlide && wholePaint` (line 6027 at the audited commit), `rowGlide->drawn` is never updated.
  - **Mid-glide retarget:** second `NotifyDataChanged()` reads `DrawnTop == 0`, teleporting rows backward from `y = 80 -> 0`.
  - **Post-landing phantom glide:** after landing at `y = 100`, `drawn` still says `0`; a later unrelated `NotifyDataChanged()` teleports stationary rows back to `0` and re-glides them. `LandRowGlide(false)` (`:2410, :3045`) also leaves `drawnValid == true` with stale pre-glide coordinates.
- **Concrete Fix:**
  - Update `rowGlide->drawn` on any paint visiting all rows in `bodyRect` (glide frames already disable row-clipping at line 6073 of the audited commit, and the landing frame invalidates all of `bodyRect`).
  - Compute mid-glide drawn tops analytically from `moving` + `ShownProgress(host)` on retarget.
  - Clear `drawnValid = false` when landing without a fresh full-body record.
- **Regression Tests (`Tests/Embedded/Embedded.Tests.GridRowGlide.h`):**
  - Second `NotifyDataChanged()` mid-glide after region-painted ticks (no backward teleport).
  - Second `NotifyDataChanged()` after landing via `AdvanceRowGlide` (no phantom re-glide of stationary rows).
  - `LandRowGlide(false)` clearing stale `drawn`.

### `DX-PM2-02` [HIGH] Re-entrant embedded-host invalidation callbacks cause Use-After-Free & null dereference
- **Verification (21 December 2026):** Embedded hosts only (a window host only marks a region). HOLDS: `Tree::LandHoverFills`; `TabControl::LandReorderGlide`; `TabControl::CancelTabReorderDrag`, wider than stated (about a dozen callers go on with the control unchecked, its glide back can run the application too, and its last repaint request with a drag preview shown is on `main`); `TabControl::Tick` after `TickDragAutoScroll` (old in shape, and inside `TickDragAutoScroll` too); `TagPicker::LandFrameMotion` and `TagPicker::OnHidden` (a window of one frame). HOLDS IN PART: `Tree::MoveHoverFill` (very narrow reach). DOES NOT HOLD: `TabControl::TickReorderGlide` (the lifetime is checked and only the control's own `Tick` frees the block) and `MenuContentControl::OnEnabledChanged` (a menu popup's host is always a window host, and nothing disables a menu's content). The `Tree` reorder glide's own landing was corrected by `45f6e81e3`. Way of the correction: as the `Grid`'s, a landing asks for no repaint where its cause repaints the whole control; a lifetime check elsewhere.
- **Correction:** `TabControl` and `TagPicker`: `a8a79d7ee` (21 December 2026; the conductor read the diff and the logs). Before, under the sanitizer on an embedded host whose application destroys the control inside a request: 42 of 44 cases of a reorder strip (12 causes in 4 states) were a use after free (the 2 clean ones: reordering turned off and a lost capture, both while gliding); the drag's auto-scroll gave 11 reports and the `TagPicker` 22. After: 44 of 44 retired, 6 of 6 auto-scroll ticks retired, 0 reports. What changed: `TabControl::LandReorderGlide` and the cancel with no glide back ask neither a repaint NOR the tick that releases the motion block (with a preview at rest the view is idle, so that tick request calls the application too: a finding of the correction, not of the audit); each caller's cause repaints the strip, and the callers check their lifetime after `LandSelectionPosition`; the glide back, `OnCaptureLost` (not in the verification: it failed on the base with a preview at rest), `Tick` and `TickDragAutoScroll` hold a lifetime token; a `TagPicker` landing takes the hover with no repaint and `OnHidden` checks its lifetime. A test that keeps the control shows the strip still repaints for every cause (it passes on the base too: a guard, not a proof). Suites `Control`, `NewControls`, `Accessibility` pass in Debug; the new tests pass in Debug, Release and under the sanitizer. Left: a refused tab removal that ended a drag repaints the strip, with no test; `AddTab` is left out of the destroy test because of the `Panel::AddChild` fault below (seen beside the audit); the `Tree` part is with its own worker. `Tree`: `34d897492` (the conductor read the diff and the logs). Five tests in which the application destroys the Tree inside `requestPreparation` each gave one use after free under the sanitizer before, and none after: the hover landing (`LandHoverFills`), and FOUR the audit did not name, at a selection look's landing (a data change, a new model, a selection mode, a selection): `LandSelectionLooks` asks no repaint, but the tick that releases its block is the first request an idle embedded view makes, so it calls the application at once and the callers went on with the Tree. What changed: the hover landing is the last thing done, under a lifetime token and the three-argument release; `InvalidateHoverRows` checks before each row; every caller of the two selection look functions that goes on checks first. Without a failing test of their own: the checks in `SetSelectedItemId`, `SelectVisibleIndex`, `CollapseSelectionToItem`, `RequestRemoveVisibleItemFromSelection` and `OnSelectAll`.
- **Locations:**
  - `src/Controls/DxUi.Tree.cpp:3940-3963` (`Tree::MoveHoverFill`, `Tree::LandHoverFills` — touches `_motion` and calls 2-arg `Detail::ReleaseMotionAtNextTick(*this, _motion)` after `InvalidateHoverRows` with no `lifetime` check)
  - `src/Controls/DxUi.Controls.cpp:12510-12521` (`TabControl::LandReorderGlide` — calls `RequestInvalidate()` then 2-arg `ReleaseMotionAtNextTick(*this, _motion)`)
  - `src/Controls/DxUi.Controls.cpp:12318-12325` (`TabControl::CancelTabReorderDrag` — reads `_headerGesture.kind` after `LandReorderGlide()` without `lifetime`)
  - `src/Controls/DxUi.Controls.cpp:12584-12593` (`TabControl::TickReorderGlide` — misses `! _motion || GetHost() != &host` before dereferencing `_motion->glide` and scheduling on old `host`)
  - `src/Controls/DxUi.Controls.cpp:11086` (`TabControl::Tick` — reads `_motion` after `TickDragAutoScroll` without `lifetime`)
  - `src/Controls/DxUi.Controls.cpp:9417-9419, 9476-9479` (`TagPicker::LandFrameMotion`, `TagPicker::OnHidden` — touches `_frameHovered`/`_motion` and 2-arg `ReleaseMotionAtNextTick` without `lifetime`)
  - `src/Controls/DxUi.Menu.cpp:3509-3511` (`MenuContentControl::OnEnabledChanged` — dereferences `popup->rowHighlight` after `InvalidateMenuHighlightRows` with no `lifetime` or null check)
- **Concrete Fix:**
  - Take `const std::weak_ptr<int> lifetime = GetLifetimeToken();` before every invalidation call.
  - Check `lifetime.expired()`, `_motion != nullptr`, and `GetHost() == &host` (and `popup != nullptr` for `Menu`) before touching any member afterward.
  - Always use 3-arg `Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion)`.
- **Regression Tests:** Embedded-host invalidation callback that destroys or detaches the control during each of the methods listed above.

### `DX-PM2-03` [HIGH] Unbalanced D3D11 `Map`/`Unmap`, D2D1 clips, `PaintInSubtreeScale` restore, & `catch (...)` violations
- **Verification (21 December 2026):** HOLDS: four `catch (...)` in the library's sources against `Specs/Core/Core_FailureHandling.md` (the failed row text, two in the compositor layers file, one in `DxUi.MarkdownSyntax.cpp` line 520, the last three on `main` too); `CaptureRemovedChild` catches an allocation failure by name and goes on, the same breach. HOLDS, test-only code: the `Map` with no guard in `RecordLayer`, and the same shape in `PaintElsewhere`. HOLDS IN PART: the clips of `Tree::Paint` and `MenuContentControl::Paint` have no guard, but every normal path is balanced (convention: a `wil::scope_exit` right after the push). DOES NOT HOLD: `PaintInSubtreeScale` (its callers restore by a scope guard). The proposed "catch by name and continue" is itself against the policy: the handlers enter the failure path.
- **Correction:** The failed row text (`DrawFailedRowText`): `a8a79d7ee`; an allocation failure enters `Failure::FailAllocation` and any other exception `Failure::FailUnexpected`, with no `catch (...)`. No test can fail first, and none was added. The layers' handlers, the Markdown handler, `CaptureRemovedChild` and the clip guards are with their own workers. `CaptureRemovedChild`: `c60829bd4`; an allocation failure enters `Failure::FailAllocation` and any other exception `Failure::FailUnexpected` (no test failed first; by reading). The three clips of `Tree::Paint`: `34d897492`, each under a `wil::scope_exit` (balanced before, so no test could fail first). Seen while correcting, NOT changed: `BeginLayoutGlide` and `CommitLayoutGlide` also catch an allocation failure and go on (the first is on `main`).
- **Locations:**
  - `src/Controls/DxUi.CompositionLayers.cpp:527-541` — `immediate->Map(copy.get(), ...)` has no `wil::scope_exit`; if `layer.record.bgraPixels.resize(...)` throws `std::bad_alloc`, `catch (...)` swallows it and skips `immediate->Unmap(copy.get(), 0u)`.
  - `src/Controls/DxUi.Controls.cpp:1362` (`DrawFailedRowText`, newly added in this branch) — `catch (...)` around `current->text.assign(text)` (also `DxUi.CompositionLayers.cpp:538, 1341`).
  - `src/Controls/DxUi.Tree.cpp:2422, 2680, 2841` (`Tree::Paint`) and `src/Controls/DxUi.Menu.cpp:3565` (`MenuContentControl::Paint`) — raw `dc->PushAxisAlignedClip(...)` without `wil::scope_exit` around throwing operations.
  - `src/Controls/DxUi.PageTransition.cpp:132-152` (`PaintInSubtreeScale`) — resets `t_transitionHostScale` and calls `dc.SetTransform(world)` before throwing `paint()` with no `wil::scope_exit` to restore transform and `t_transitionHostScale`.
- **Concrete Fix:**
  - Wrap `Map`, every `PushAxisAlignedClip`, and `PaintInSubtreeScale`'s transform/scale change in `wil::scope_exit`.
  - Remove all `catch (...)` in favor of `catch (const std::bad_alloc&)` / `catch (const std::exception&)` routed per repository failure policy (do not swallow allocation failures).

### `DX-PM2-04` [MEDIUM-HIGH] Unclamped `ModelRowRun::count` integer overflow & `preparedTreeRows` UIA desync
- **Verification (21 December 2026):** HOLDS: `Tree::Paint` and the `Tree`'s accessibility record take the count unclamped (the public header says the count is in [1, maxCount], so a larger one is the application's breach; the `Grid` clamps anyway, with a test). Found beside it: in an expansion glide, rows past the span's end ask one call per row. HOLDS IN PART, a decision owed: prepared accessibility rows together with `ITreeRowAvailability` is a combination the contract does not define; the proposed fix inside `FindSnapshotTreeItemRecord*` is wrong (the snapshot must not touch the live model); proposed instead: the documentation says that the model puts the state text in its prepared source.
- **Correction:** `34d897492` (21 December 2026; the conductor read the diff and the logs). A row run's count is cut to the rows asked, in the `Tree`'s paint and in its accessibility record, as in the `Grid`. Before: a model answering `SIZE_MAX` made 12 `GetRowRun` calls in one paint of pending rows scrolled to row 5 (1 call for answers of 90 and 1,000, which never failed); a glide frame of a Tree expanding 8 rows made up to 10 calls for 3 runs; the accessibility record asked again at row 20 after an over-reported run from row 1. After: 1 call, at most 3 calls, and no second ask. The prepared rows together with `ITreeRowAvailability` stay as they are: the developer's decision is owed.
- **Locations:** `src/Controls/DxUi.Tree.cpp:2524-2528`, `src/Controls/DxUi.Accessibility.cpp:5043-5064, 5074-5081, 5766-5792, 14129-14149`
- **Trigger & Impact:**
  - `runEnd = visibleIndex + (std::max)(size_t{1u}, run.count)` is unchecked in both `Tree::Paint` and `DxUi.Accessibility.cpp:5079`. A model returning `run.count = SIZE_MAX` wraps `runEnd` around, causing `O(N)` `GetRowRun` storms. During expansion glide (`bandCount > 0`), `visibleIndex >= span.endIndex` sets `maxCount = 1u`, also degrading to `O(rows)`.
  - When a `Tree` model provides both `CapturePreparedAccessibilityRows()` and `ITreeRowAvailability`, snapshot UIA skips `ITreeRowAvailability`/`TreeRowStateText` while live UIA applies it.
- **Concrete Fix:**
  - Clamp `run.count` with overflow-safe `std::clamp(run.count, size_t{1u}, maxCount)` in both `DxUi.Tree.cpp` and `DxUi.Accessibility.cpp`.
  - Compute `maxCount` against the active segment's `end` during glide.
  - Either suppress `preparedTreeRows` when `RowAvailability() != nullptr` or apply `ITreeRowAvailability` inside `FindSnapshotTreeItemRecord*`.
- **Regression Tests:** Model returning `ModelRowRun{Pending, SIZE_MAX}` and model combining `ITreeRowAvailability` + `CapturePreparedAccessibilityRows()`.

### `DX-PM2-05` [MEDIUM] Unreleased `_motion` blocks & stale visibility/pictures when hidden or on device loss
- **Verification (21 December 2026):** HOLDS, and worse than stated: remove a child, replace the device, remove another child before the first picture is dropped; the one shared context moves to the new device and the first picture, of the old device, is drawn on it (the correction must also drop the pictures in `CaptureRemovedChild`). HOLDS: `FindUnseenPictures` misses a collapsing `Expander`'s content (up to 16 MiB per holder while the window is hidden). HOLDS IN PART: the motion blocks of `Tree` (about 616 bytes) and `ComboBox` (about 296) are kept longer than needed, not leaked; `Expander::OnHidden` leaves only a stale `IsVisible()` on its content.
- **Correction:** The `ComboBox` list's motion block: `aed65c5ef`. Before: a row fading when it is scrolled out of the list was still fading 2 seconds later (2 fields), and the block (296 bytes, measured) stayed. After: the paint and the tick ask ONE tick at the settle of the highlights the last paint did not draw; they land unseen at 224 ms and the 296 bytes are freed, with one more tick and 0 pixels painted; a fade scrolled back into view before its settle goes on. The tick's request is followed by a lifetime check, with no test in which the application destroys the box there. The `Tree`'s block, the panel pictures and the `Expander` are with their own workers. The panel pictures and the `Expander`: `c60829bd4` (the conductor read the diff and the logs). Before: a child removed, the device replaced, another child removed: 9 of 36, 10 of 37 and 9 of 36 frames failed in the three orders tested, the first with 0x88990012, and both pictures were held (75,808, 75,808 and 92,288 bytes); a hidden or minimized window held 107,536 bytes of a collapsing `Expander`'s picture. After: 0 frames failed and one picture held (37,904 bytes, 0 at rest); 0 bytes held while unseen. `TickLayoutGlide` drops every picture at a device change, one not yet recorded too, and `CaptureRemovedChild` drops them before its snapshot; `FindUnseenPictures` enters the content of an `Expander` that is collapsing. Also corrected here, same family as `DX-PM2-02` and wider than the audit: a panel glide's landing asked a frame and its callers went on with the panel: 12 uses after free under the sanitizer on the base over StackPanel, FlexPanel and FormPanel (in `LandLayoutGlide`, and in `CommitLayoutGlide`, which the audit did not name), 0 after; a landing now asks no frame where its cause repaints, and only the setter turned off asks, last (recognised by a type test of the three panels inside `LandLayoutGlide`: an explicit argument from the setters would be cleaner, to assess with the simplifications). NOT done: the `Tree`'s motion block kept while a fading row is out of view (about 616 bytes; the worker stopped at its budget; the `ComboBox`'s correction is the model), so the specification's sentence that such a fill lands at its time unseen is not yet true of the `Tree`. NOT changed: after `Expander::OnHidden` the content's `IsVisible()` stays stale; the correction would ask a repaint from a hidden control, which the rules for this code exclude.
- **Locations:**
  - `src/Controls/DxUi.Tree.cpp:2814-2830, 2993-3058` and `src/Controls/DxUi.ComboBox.cpp:1252-1272, 2366-2401` — no `UnseenMotionSettleMs()` (unlike `Grid` at `DxUi.Grid.cpp:6681-6686, 7141-7143`), so fading slots scrolled offscreen leave `_motion` leaked on the heap indefinitely.
  - `src/Controls/DxUi.Expander.cpp:848-857` — `Expander::OnHidden()` omits `SyncContentVisibility()`, leaving `content->IsVisible() == true` when hidden mid-collapse.
  - `src/Controls/DxUi.PageTransition.cpp:1179-1202` — `FindUnseenPictures` walks only `GetLogicalChildCount()`, which returns `0` for collapsing `Expander` (`DxUi.Expander.cpp:764`) even while its content still paints.
  - `src/Controls/DxUi.PanelLayoutGlide.cpp:560-562` — on `!SameDevice(*dc, glide->pictureContext)`, `TickLayoutGlide` drops only `!picture.pending`, keeping `pending` pictures bound to dead D2D devices.
- **Concrete Fix:**
  - Add unseen-settle scheduling via the shared `KeyedMotionSlots` primitive (see Simplification #1).
  - Call `SyncContentVisibility()` in `Expander::OnHidden()`.
  - Visit `Expander::GetContent()` (or physical children) in `FindUnseenPictures`.
  - Drop **all** pictures (including `pending`) on device loss in `TickLayoutGlide`.

### `DX-PM2-06` [MEDIUM] Frame-verifier paints mutate live motion & async-row state
- **Verification (21 December 2026):** HOLDS IN PART, in builds with diagnostics only (`VerifierPaintDropsRequests()` is a constant false without them). Both paints visit the same rows as the frame and write the same values while the clock reads the same, so no test with a stopped clock fails first; the correction restores the `Grid`'s convention.
- **Correction:** `ComboBox::PaintOverlay`: `aed65c5ef`. The paint reads `VerifierPaintDropsRequests()` once at its head and a verifier's paint writes nothing of the box's state (the surface cache, the painted marks, the highlighted rows) and asks nothing: the `Grid`'s convention. As the verification foresaw, the new test (the clock moved 1 ms at each reading) PASSES on the base too, with the same figures before and after: only `Tick` lands a highlight, so a later clock changes colours, not state. It stays as a guard. The `Tree` part is with its own worker. `Tree::Paint`: `34d897492`. Unlike the `ComboBox`, a test DID fail on the base: with the clock moved between the frame and the verifier's paint, the ticks asked before the pending pulse is due went from 1 to 0 and when due from 0 to 1, and a verifier paint sent 1 row request (0 after). The paint reads `VerifierPaintDropsRequests()` before its first write and guards every write the verification lists (the painted marks, the highlighted rows, the scroll anchor, the paint translation, the row requests, the chevron); the bars are still drawn. The hover, selection, chevron, anchor and translation guards have no failing test of their own.
- **Locations:** `src/Controls/DxUi.Tree.cpp:2338-2382, 2428, 2539-2540, 2571, 2767-2829`; `src/Controls/DxUi.ComboBox.cpp:1211, 1253-1270, 1336-1339`
- **Concrete Fix:**
  - Compute `verifierPaint` at entry in `Tree::Paint` and guard all `_motion`, `_rowState`, `placeholderRowRects`, `SendRowWant`, and `RequestMotionTicks` mutations with `if (! verifierPaint)`.
  - Guard `_motion->highlightPainted`/`highlightRow`, `_popupPainted`, and `RequestHighlightFrames` in `ComboBox::PaintOverlay` with `if (! verifierPaint)`.
- **Regression Tests:** Assert zero mutation of `_motion`, `_rowState`, `_popupPainted`, and zero `SendRowWant` calls when `g_paintVerificationActive` / `VerifierPaintDropsRequests()` is active.

### `DX-PM2-07` [MEDIUM / LOW] Small-bounds inverted geometry, snapshot scale overflow, `MoveSliderThumb`
- **Verification (21 December 2026):** HOLDS: the `TextField` accent bar (inverted below 8 DIP of width, outside the bounds below 4) and the `ComboBox` accent (inverted in height; its width belongs to the open small-bounds point of the part 2 plan); both on `main` too. DOES NOT HOLD: `RenderSnapshotBody` (a wrapped byte count cannot pass the size check) and `MoveSliderThumb` (a dead branch: the thumb is always set first).
- **Correction:** `aed65c5ef` (21 December 2026; the conductor read the diff and the logs). Accent pixels counted by comparing two pictures whose themes differ only in the accent's colour. Before: a `TextField` of 0, 2 or 3 DIP of width drew 16, 12 and 10 accent pixels with 16, 8 and 4 of them outside its bounds, one of 7 DIP drew the bar inverted, and one of 0 or 1 DIP of height drew 384 pixels with 384 and 192 outside; a Modern `ComboBox` of 0 or 2 DIP of height drew 18 and 12 pixels with 18 and 6 outside, and one of 3 or 5 DIP drew the accent inverted. After: 0 pixels outside in every case, nothing drawn where there is no room, and the pictures at every size with room are unchanged (same hashes). Tests pass in Debug, Release and under the sanitizer; suites `ComboBox`, `TextField`, `Control` pass in Debug. LEFT OPEN, on purpose: the WIDTH of the `ComboBox` accent (at widths 0, 2 and 3 DIP all 102 of its pixels are still right of the bounds; the test prints it and does not judge it): it belongs to the part 2 plan's open point on tiny bounds.
- **`TextField::Paint` (`src/Controls/DxUi.TextInput.cpp:2134-2137`):** `accentBar` inverts when `width < 8` or `height < 2` DIP (D2D normalizes and paints outside `bounds`). Guard `right > left && bottom > top` and clamp to `bounds`.
- **`ComboBox::Paint` (`src/Controls/DxUi.ComboBox.cpp:1124-1125`):** `accentRect` inverts when `height < 6` and overflows right when `width < 6`. Guard and clamp to `bounds`.
- **`PageTransition::RenderSnapshotBody` (`src/Controls/DxUi.PageTransition.cpp:786-795`):** `bytes = static_cast<uint64_t>(w) * static_cast<uint64_t>(h) * 4u` runs before checking `<= 16384.0f` — check bounds or compute in `double` before casting to prevent wrap/div-by-zero.
- **`MoveSliderThumb` (`src/Controls/DxUi.Menu.cpp:1994-1998`):** null-init branch leaves `itemIndex = std::nullopt` (ignored by `ShownSliderThumbPosition` at `:1970`) and returns without calling `InvalidatePopup(popup)`. Set `.itemIndex = popup.draggingSliderItemIndex` and invalidate.

## Simplifications and structural improvements

None is started. The three on `main` were read by the verifiers (21 December 2026): all three are refactorings, none a fault in disguise. Comparing a `PaperHeading` by value (1) must not guard the resets of `DX-MAIN-03` (see its verification); if wanted later, `TrySetAppearance` reuses the previous pointer when the values are equal. Splitting the page flow out of its header (2) is not needed for testing (a test can include the header today) and edits the functions `DX-MAIN-01` and `DX-MAIN-04` correct: after them, in a commit of its own, if still wanted. The gap clamping of `ForFlow` (3): recommended not to do. The four on the part 2 branch are assessed after the faults.

### On `main`

1. **Value-compare `PaperHeading` (`SamePaperHeading`):** Replace pointer comparisons on `std::shared_ptr<const PaperHeading>` in `DxUi.RichTextEditor.cpp:1904, 1962`, `DxUi.RichLayoutOptions.h:79`, `DxUi.RichSemanticDocument.cpp:6092`, and `PaperHeading::operator==` (`include/DxUi/RichTextPresentation.h:77`) so recreating an identical `PaperHeading` does not trigger a full semantic + geometry + page-flow rebuild.
2. **Split `DxUi.RichPageFlow.cpp` out of `DxUi.RichPageFlow.h` (373 lines header-only):** Keep template visitors inline; move `PrepareHeader`, `DrawHeaders`, `Prepare`, `Hit`, and `Extent` into a `.cpp` so pagination edits do not force recompiling 5,593-line `DxUi.RichSemanticGeometry.cpp` and `PaperFlow` can be unit-tested directly.
3. **Tighten `ForFlow(y)` inter-band gap clamping (`DxUi.RichPageFlow.h:271-277, 301-321`):** When `y > span->bottom` and a next span exists, choose the closer span boundary instead of projecting past `span->bounds.bottom` into the bottom margin.

### On the part 2 branch

1. **Extract `Detail::KeyedMotionSlots<Id, N>` in `DxUi.ControlMotion.h` (~900 lines removed):** Unify the 6× copy-pasted 4-slot hover/selection/highlight state machines (`Grid` hover & selection, `Tree` hover & selection, `ComboBox` highlight, `Menu` row highlight) so `UnseenMotionSettleMs()`, `lifetime` safety, and `!verifierPaint` purity live in one place.
2. **Extract `Detail::RowPlaceGlide<128>`:** Unify `Grid`'s `RowGlide` (`DxUi.Grid.cpp:2121-2243`) and `Tree`'s `ReorderGlide` (`DxUi.Tree.cpp:1050-1145`), fixing `DX-PM2-01` once for both.
3. **Replace 16 copy-pasted `MotionDeleter` structs in `include/DxUi/DxUi.h` (now 10,458 lines):** Introduce a single `Detail::MotionBox<T>` and stop adding private implementation structs/helpers to the public umbrella header.
4. **Public header hygiene:** Audit direct `<windows.h>` / `<Windows.h>` includes across `include/DxUi/*.h` for consistent `WIN32_LEAN_AND_MEAN` / `NOMINMAX` discipline.

## Validation commands

As the audits give them. The part 2 branch proves a round of corrections once, on the merged tip, with the suites the corrections touch in Debug, Release and under the sanitizer, then the full validation before any push.

```powershell
pwsh -NoProfile -File .\validate-specs.ps1
pwsh -NoProfile -File .\validate-skills.ps1
pwsh -NoProfile -File .\validate.ps1
.\test.ps1 -Configuration Debug -Platform x64
.\test.ps1 -Configuration Release -Platform x64
.\test.ps1 -Configuration ASanDebug -Platform x64
.\build.ps1 -Configuration Debug -Platform ARM64
.\build.ps1 -Configuration Release -Platform ARM64
```
