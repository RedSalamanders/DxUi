# Performance and motion plan: speed, frame rate, memory and animation, 13 November 2026

Status: ACTIVE — implementation started on 13 November 2026. A ticked item is implemented, with the commit whose
subject carries its id; an unticked item is not. Line anchors in unticked items were read before implementation
began and implemented items move the cited code, so locate it by symbol. An unticked item whose first line says
it is closed will not be built as written. This is the single plan for making DxUi faster, raising
its frame rate, lowering its memory use and animating every interactive change. It replaces three documents, now
archived as records: the [runtime efficiency study](../Done/RuntimeEfficiency_2026-11-07.md), its
[challenge review](../Done/RuntimeEfficiencyReview_2026-11-12.md) and the
[frontier plan](../Done/Frontier_2026-11-11.md). It carries what survived them and nothing else: every item below is
work we intend to do, stated with the assumption it rests on. Prepared at `DxUi` `e9258f82`; `src` and `include` are
unchanged since `4acabe0e`, the commit the evidence was read at.

- **Owning contracts**: [performance and resources](../../Core/Core_PerformanceAndResources.md),
  [architecture](../../Core/Core_Architecture.md), [failure handling](../../Core/Core_FailureHandling.md),
  [controls and layout](../../UI/UI_ControlsAndLayout.md), [theme and typography](../../UI/UI_ThemeAndTypography.md),
  [input and accessibility](../../UI/UI_InputAndAccessibility.md), [design system](../../UI/UI_DesignSystem.md),
  [embedded rendering](../../Rendering/Rendering_EmbeddedD3D11.md), [Win32 host](../../Rendering/Rendering_Win32Host.md),
  [toolchain and consumption](../../Build/Build_ToolchainAndConsumption.md),
  [validation](../../Testing/Testing_Validation.md) and [documentation](../../Core/Core_Documentation.md).
- **Coordinated plans**: [remaining work](RemainingWork_2026-11-04.md) owns D-P1 (the timing policy) and D-Q1
  (platform and consumer acceptance); `W0.2` is input to D-P1, not a replacement.
  [Explicit state machines](../Done/ExplicitStateMachines_2026-11-10.md) owns `DXUI-SM-01`..`DXUI-SM-08`; `W3.1`, `W3.3` and
  `W2.5` coordinate with it and never redefine its machines. This plan never weakens an accepted bound in
  [performance and resources](../../Core/Core_PerformanceAndResources.md).
- **Reading order**: [§1](#1-goals-and-budgets) says what "better" means in numbers;
  [§2](#2-assumptions) lists what the plan takes as given; [§3](#3-where-the-time-and-memory-go-today) is the evidence;
  [§4](#4-order-of-work) is the order, and its [delivery section](#delivery-in-pull-requests) says which pull
  request carries which wave; the waves `W0`–`W10` are the work.

## 1. Goals and budgets

| Goal | What it means here | Budgets |
| --- | --- | --- |
| Better speed | Work proportional to what changed: a keystroke, a hover or a value change touches the controls and bytes involved, not the tree, the document or the window. | `G2`, `G3`, `G4`, `G11`, `G12` |
| Higher frame rate | Full frames fit a 120 Hz interval at 4K, scrolling and transitions do not miss frames, and nothing wakes when nothing changes. | `G1`, `G5`, `G6`, `G7`, `G8`, `G15` |
| Lower memory | Every large line has a number: surfaces and video memory, retained text and scenes, histories, snapshots, control objects. | `G13` |
| Better animation everywhere | One motion system; every interactive state change animates through it, at the display rate, identically at any refresh rate, and in native hosts independently of a busy UI thread. | `G7`, `G14` |

A budget is a target until a `W0` receipt confirms or replaces it (`A7`). "Today" is a receipt or a count read from
source; "not measured" means exactly that.

| ID | Budget | Today | Target | Proved by |
| --- | --- | --- | --- | --- |
| `G1` | Wakes in 10 s, focused text field | about 640 (8 ms timer; inferred) | ≤ 20; **0** with nothing armed | Wake counter on `FX1`, `FX13` (`W3`) |
| `G2` | `Paint` executions per dirty frame, one hover change | 83, every visible control | per repainted rectangle, only the changed control, its ancestors and the controls whose declared paint reach meets the rectangle; 8 on `FX5` (two rectangles of 4) (restated on 24 November 2026 from ≤ 2, on the `W4.10` receipt: a design that repaints a rectangle paints every ancestor under it) | Counter on `FX5` (`W4`) |
| `G3` | Allocations per dirty frame | 54 | **0** | Allocation counter on `FX5` (`W2`, `W4`) |
| `G4` | UI-thread CPU for a micro-change frame (caret, hover, one value) at 4K, 192 DPI, hardware | not measured | ≤ 1 ms | Thread cycle time on `FX12` (`W0.2`, `W4`) |
| `G5` | Full repaint of a 2,000-control screen at 4K, hardware | not measured | ≤ 4 ms CPU, GPU time below CPU time | `W0.7` receipt on `FX12` |
| `G6` | Missed frames, 100,000-row `Grid` scrolled for 10 s at 120 Hz | not measured | **0** | Presented-frame trace on `FX9` (`W0.8`, `W4.9`, `W5`) |
| `G7` | UI-thread frames during a page slide or fling in composition mode | every frame | **0** after the first | Counter on `FX11` (`W5.11`) |
| `G8` | Input to present | not measured | within one refresh interval at 60–240 Hz | Trace provider (`W0.8`, `W3.7`) |
| `G9` | UI Automation work with no client | embedded builds on every application call | **0** for a host whose provider no client has called, while no UI Automation client listens anywhere on the desktop; unchanged otherwise. Restated on 14 November 2026 under `A7`: `W8.1` measured that a provider is not told of a desktop-root or focus-changed subscription, and a lazier gate lost events in review | Build counter on `FX6` (`W8.1`) |
| `G10` | Devices created per menu session, embedded-only application | 1 | **0** after the first | Counter on `FX4` (`W2.4`) |
| `G11` | Text layouts created per steady repaint | one per `DrawCenteredText` call (61 call sites) | **0** | Counter on `FX5` (`W2.1`) |
| `G12` | Per-keystroke work in a 64 Ki-unit rich document | every image re-uploaded (up to 64 MiB); whole-document semantic rebuild | **0** uploads; work proportional to the edited block | Counters on `FX8` (`W2.3`, `W7`) |
| `G13` | Memory | idle window, per control, per cell, undo and video memory unbudgeted | idle native window ≤ 10 MB private above its device stack at 1080p, judged on the hardware adapter (restated on 2 December 2026 from 9 MB by the developer's decision, on three sets of five runs of which 12 of 15 were under 9,000,000 B and the highest was 9,379,840 B; restated on 29 November 2026 from "above process entry", by the developer's decision on the `W9.5` measurement: the Direct3D device alone costs 54.3 to 55.8 MB on the RTX 5080 and 0.92 MB on WARP, recorded per adapter and not bounded; and on 30 November 2026 from 8 MB, by the developer's decision: the highest of the runs made is 8.9 MB, and WARP is recorded and not judged); a minimized native window ≤ 256 KiB of local video memory above its device's floor (restated on 30 November 2026 from 8 MiB in all, by the developer's decision on the `W9.2` measurement: a device that has presented keeps 8,921,088 B until it is destroyed); ≤ 912 B per control all-in on the `FX12` 10,000-control form (restated on 24 November 2026 from 256 B per simple control, on the `W9.6` receipt: 899 B measured); ≤ 1 KB per visible single-line `Grid` cell; ≤ 4 MiB text history per editor | `W0.3` metrics (`W9`) |
| `G14` | Motion | six hand-rolled patterns; several state changes snap | every interactive state change runs through the shared motion system; identical within 1e-5 at 30/60/144/240 Hz; **0** ticks after settle; **0** ticks under reduced motion | Tests and captures on `FX11` (`W5`) |
| `G15` | Scale | 1,000 rows and 83 controls measured | 1,000,000 rows and 10,000 controls at `G2`/`G3`; memory independent of row count | `FX9`, `FX12` (`W10`) |

## 2. Assumptions

The plan takes these as given. Each says what follows from it and what would make us revisit it. "Set" means the
developer decided it; "assumed" means the plan chose it and the developer can change it.

| ID | Assumption | Status | What follows | Revisit if |
| --- | --- | --- | --- | --- |
| `A1` | The minimum system to run a product is Windows 11 version 25H2, build 10.0.26200. | Set, 13 November 2026; kept at 25H2 the same day when lowering it to the hosted build was considered | No Windows 10 code path or fallback. Facilities of that build are used unconditionally: the DWM transient backdrop, the compositor clock, `ID2D1DeviceContext7` color glyphs, `WM_POINTER`, DirectManipulation. Anything newer needs run-time detection and a tested fallback. Hosted x64 qualification runs on Windows Server 2025, build 10.0.26100: the same servicing branch, one build label lower. Every facility named here exists there, and an unconditional import must resolve there too, or the hosted suites cannot start. A hosted pass does not qualify client-only, GPU or interactive behaviour (`A6`). | A consumer must run on an older build, such as Windows 11 LTSC 2024 (build 10.0.26100). |
| `A2` | Controls keep drawing with Direct2D and DirectWrite on D3D11. | Assumed | No control's paint code is rewritten for a new renderer. A DxUi-owned GPU backend is built only under the entry condition of `W10.4`. | `W0.7` attributes most frame CPU to Direct2D after `W4`. |
| `A3` | The embedded-host contract is unchanged: it borrows the application's device and context and owns no swap chain, window, worker or periodic timer; composition does no heap work, layout, rasterization, I/O or blocking wait. | Set (repository guidance) | Threads, timers, swap chains and DirectComposition are native-host only. The embedded host gets a descriptive equivalent: it publishes what should move or when to wake, and the application acts on it. | Never without a contract change. |
| `A4` | Retained drawing uses `ID2D1CommandList`, adopted only if the `W4.0` spike meets its go criteria; library controls opt in by default, consumer-derived controls opt in explicitly. | Set, 12 November 2026 | `W4.1`–`W4.9` follow a go. A no-go runs `W4.10` instead. | The spike fails a go criterion. |
| `A5` | Compositor layers need `CompositionSwapChain` presentation. The default native mode stays `HwndSwapChain` until the `W0.9` comparison has been reviewed. | Open: the default is the developer's decision after `W0.9` | Until then `W5.9`–`W5.11` require selecting composition mode explicitly, and API revision 6 does not change the default. | `W0.9` is reviewed. |
| `A6` | A timing verdict needs a hardware GPU. Reference machines: the developer workstation that produced the existing receipts, and one integrated-GPU laptop if available. WARP is used for pixel determinism and counters only. | Assumed | Timing budgets (`G4`–`G8`) are judged on the reference machines; with one machine, claims are limited to its GPU class. `W0.7` needs a session allowed to run kernel tracing, which the workstation has refused so far (`docs/performance.md`), and `W0.10` needs a 120 Hz display. | Other reference hardware is named, or tracing stays unavailable. |
| `A7` | Budgets `G1`–`G15` are targets until a `W0` receipt confirms or replaces them. | Assumed | No item is accepted on a target alone; a budget that proves wrong is changed in §1 with the receipt that showed it. | A receipt contradicts a target. |
| `A8` | One compile-breaking API revision 6 carries the embedded animation request (`W3.5`), pointer identity in embedded dispatch (`W5.8`), `PaintRetention` (`W4.1`) and, widened by the developer on 26 November 2026, the block-shared Markdown syntax and semantic document views (`W7.1`). The first three are declared in one change at `W3.5`, the other two items implementing behind it; `W7.1` declares its own. | Set, 12 November 2026; widened 26 November 2026 | Consumers migrate once. Everything else in this plan is additive or private. | Another source break proves unavoidable. |
| `A9` | The rich-document cap stays 65,536 UTF-16 units (`include/DxUi/RichDocument.h:127`). | Assumed | `W7` optimizes within the cap; raising it is separate qualification. | Larger documents become a requirement. |
| `A10` | DxUi owns no worker but may borrow an application-supplied scheduler. | Set, 12 November 2026 | `W10.2`; the default stays cooperative slicing on the owner thread. | — |
| `A11` | Motion and material changes are design-system changes. | Assumed | Each lands with tokens in `Specs/DesignSystem/tokens.json`, a guideline in the design system and harness gallery captures; reduced motion and High Contrast keep their semantics. | The developer wants a different visual direction for a control. |
| `A12` | Popups stop capturing the screen with GDI. | Assumed | Popup windows use the DWM transient backdrop; in-window and embedded overlays blur DxUi's own retained surface during preparation; High Contrast uses the solid themed fill (`W5.12`). | The backdrop is visually unacceptable in a consumer. |
| `A13` | Native hosts handle `WM_POINTER` for touch and pen and use DirectManipulation; mouse stays on mouse messages. | Set, 12 November 2026 | `W5.8`, `W5.10`. | — |
| `A14` | New controls and application features are out of scope, as are consumer adoption and a larger document cap. The one exception is the `Expander` control (`W5.15`). | Assumed; the exception set on 13 November 2026 | See [not in this plan](#not-in-this-plan). | Another control is wanted for the same reason. |
| `A15` | Every item is one focused change with a `Changes/` fragment, scoped tests under the testing contract, and a counter or timing receipt taken before and after on the same fixture. | Set (repository guidance) | A change that cannot show its receipt is not accepted. | — |
| `A16` | Retained drawing is capped per view at 16 MiB of effect tiles and atlas bytes and 4 MiB of retained command lists; composition-mode layers are capped at 32 MiB on ComplexUi. | Assumed; the figures are estimates | `W4.3` enforces the caps and `W9.8` reports them; the performance contract gains the bounds, beside the existing surface cap, only after `W0.3` numbers confirm or replace the figures and the developer approves them. | `W0.3` shows a different need. |

## 3. Where the time and memory go today

Library source is unchanged since `4acabe0e`, where every fact below was read. Nothing was timed on hardware: weight
is frequency × work, counts come from source or the retained WARP receipt, and `W0` supplies the measurements. Paths
without a directory are under `src/Controls/`.

| Area | What happens today | Evidence | Weight | Fixed by |
| --- | --- | --- | --- | --- |
| Frame loop and scheduling | Native ticks come from an 8 ms `SetTimer` that Windows raises to its 10 ms minimum, unaligned to the display; `FrameClock::SmoothDeltaUs` only clamps hitches above 50 ms; every tick walks the whole visible tree. | `src/Support/AnimationDispatcher.h:182, 348`, `src/Foundation/FrameRuntime.cpp:125-135`, `DxUi.Controls.cpp:1571-1585` | High (motion quality), per frame | `W3.1`, `W3.4`, `W3.6` |
| Frame loop and scheduling | Focused `TextField`, `ComboBox` and `RichTextEditor` carets and a pending tooltip tick every frame, ignoring the system blink time, caret timeout and reduced motion; the timer never stops meanwhile (about 640 wakes in 10 s, inferred). | `DxUi.TextInput.cpp:1787-1813`, `DxUi.ComboBox.cpp:1883-1910`, `DxUi.RichTextEditor.cpp:5505-5511`, `DxUi.Controls.cpp:12156-12158` | Medium (idle power), per frame | `W3.1`, `W3.2`, `W3.3` |
| Frame loop and scheduling | Every control invalidation is full-window (`InvalidateRect(_hwnd, nullptr, FALSE)`), so one caret or hover change repaints the whole native window; the partial-present path runs only on system-originated invalidation. | `DxUi.WindowHost.cpp:1912, 3447-3450` | High, per frame | `W4.6`, `W4.9` |
| Frame loop and scheduling | `EmbeddedHost::Prepare` clears and repaints the whole surface for any change. | `src/Rendering/Embedded.cpp:641` | High, per frame | `W4.7` |
| Frame loop and scheduling | A dirty frame re-runs `Paint` for every visible control: 83 in ComplexUi, where the retained WARP receipt counts 54 C++ allocations per dirty frame. `Panel` and `ScrollPanel` paint every visible child regardless of clip. | `DxUi.WindowHost.cpp:5137`, `DxUi.Controls.cpp:1535-1545, 11311, 11326`, `Measurements/EmbeddedInteractionLayout/Default-B1.json` | High, per frame | `W4.1`, `W4.2`, `W4.8` |
| Frame loop and scheduling | Each `WM_MOUSEMOVE` hit-tests the tree three times: cursor, hover and target. | `DxUi.WindowHost.cpp:3581, 5833, 5868` | Medium, per input event | `W2.9` |
| Text | `DrawCenteredText` draws through `DrawTextW`, which lays out the whole string on every call. Its 61 callers include every plain `Label` and `Button`, menu, `Tree`, `ComboBox` and text-input rows, and `Grid` headers and badges. | `DxUi.Controls.cpp:1072-1095` | High, per frame | `W2.1` |
| Text | A multiline `TextField` bypasses its cached layout on 10 hot paths and builds two uncached full-document layouts on every paint, caret blinks included; one `PageDown` builds five. | `DxUi.TextInput.cpp:766, 811` | High for large text, per frame | `W2.7` |
| Text | The host brush cache is keyed by exact color, so an animated color creates a brush per distinct value and the cache clears at 256; above 96 format keys `TrimCaches` forces full-tree re-preparation every frame. | `DxUi.WindowHost.cpp:2853-2893, 4674-4682` | Medium during color animation, High above 96 keys (unmeasured), per frame | `W2.8` |
| Text | `SameLayoutOptions` includes `widthDip`, so any width change re-shapes every rich-text paragraph and chunk: no shaping reuse on resize. | `DxUi.RichLayoutOptions.h:15`, `DxUi.RichDocumentLayout.cpp:306` | High, per frame during resize | `W6.1` |
| Popups and menus | The `ComboBox` popup runs `1 + 2V` `UpdatePopupLayout` calls per paint (8,500 layouts at 500 items, 8 visible), 2–3 per mouse-move pixel while open and 2–3 per typed character even while closed. | `DxUi.ComboBox.cpp:1127, 1845, 2114, 2577-2665` | High, per frame and per input event | `W2.2` |
| Popups and menus | When every row fits, the popup costs `(1 + 2M) × M` DirectWrite layouts per paint (20,100 at 100 items), and its three hit-tests per mouse message cost 1,500 layouts at 500 items. | `DxUi.ComboBox.cpp:2616-2622, 2689-2700` | High, per frame | `W2.2` |
| Popups and menus | Every popup paint re-creates the blur (with a backdrop capture), `CreateLayer`, rounded geometry, two gradient stop collections, brushes and both shadow passes, each a command list plus a shadow effect. | `DxUi.ComboBox.cpp:217-245, 341, 414-428`, `DxUi.Menu.cpp:590-619, 710, 778-793`, `DxUi.cpp:152-201` | Medium, per frame while open | `W2.4`, `W4.4` |
| Popups and menus | The popup backdrop is a synchronous GDI `BitBlt` with `CAPTUREBLT`, a heap vector, an extra full DIB copy and a scalar alpha loop: about 1.44 MB transient for a 300×400 popup. | `DxUi.cpp:136, 305-342`, `DxUi.ComboBox.cpp:200, 331` | Medium, per open | `W2.4`, `W5.12` |
| Popups and menus | Each popup, submenus included, creates about fifteen text formats, a device context, a shadow-padded composition swap chain and a screen capture; a thread with no other native host also re-creates all shared devices per menu session. | `DxUi.WindowHost.cpp:668-672, 716-722, 4162-4307`, `DxUi.Menu.cpp:4097, 4152` | Medium, per open | `W2.4` |
| Popups and menus | While a tooltip is pending, every mouse move over the control reports a change and repaints the whole window; `Tree` rows with tooltip text do the same on every move. | `DxUi.Controls.cpp:12044-12050`, `DxUi.WindowHost.cpp:1788-1792` | High, per input event | `W1.6`, `W3.3` |
| Lists (`Grid`, `Tree`) | `Grid::Paint` calls `GetColumn`, which returns two strings by value, once per visible header and cell: 320 calls and up to 640 heap allocations per frame at 40 rows × 8 columns. | `DxUi.Grid.cpp:4155, 4435` | Medium, per frame | `W2.5` |
| Lists (`Grid`, `Tree`) | A grouped `Grid` costs O(G²) per frame through `GetRowTopDip`, runs `CollectOrderedGroups` about ten times per frame, and once per cell in right-to-left layouts. | `DxUi.Grid.cpp:7077-7114, 7393, 7424, 7866-7868` | High for grouped data, per frame | `W2.5` |
| Lists (`Grid`, `Tree`) | `Grid` key navigation allocates and walks all rows per key; each click or key copies the whole previous selection (1.53 MiB after a 200,000-row select-all) to test equality, and `Shift+Click` materializes every visible row ID. | `DxUi.Grid.cpp:1080, 5937, 6728-6804, 7027` | Medium, per input event | `W2.5` |
| Lists (`Grid`, `Tree`) | `Tree`'s default `FindVisibleItemById` is O(N) with four string copies per item on every key; an expand or collapse copies about `3N + 3N'` item records (24,576 at 4,096 items). | `DxUi.Tree.cpp:279-295, 1085, 3599-3602` | Medium, per input event | `W2.6` |
| Rich documents | Geometry reuse requires `state_->document == document` and every edit creates a new `SemanticDocument`, so each keystroke re-uploads every raster image (up to 64 MiB) and re-rasterizes every SVG. | `DxUi.RichSemanticGeometry.cpp:289, 310, 2437, 2447`, `DxUi.RichSemanticDocument.cpp:2848-2855` | High, per edit | `W2.3` |
| Rich documents | Every revision rebuilds the semantic document and `SourceDisplayMap` from scratch: a duplicate source plus dense anchors, 1.00 MiB at the 64 Ki-unit cap (3.875 MiB whole map), about 1 MiB written per keystroke. | `DxUi.RichSemanticDocument.cpp:2596-2617`, `include/DxUi/RichSemantic.h:67-70`, `DxUi.RichSemantic.cpp:146-212` | High at the cap, per edit | `W7.1` |
| Rich documents | Host text-input sync flattens the whole document twice per character and per arrow key, about 640 KiB copied per keystroke at the cap; 14 editor sites also flatten the full text. | `DxUi.WindowHost.cpp:2335, 3908`, `DxUi.NativeTextInput.cpp:1063, 1076-1077`, `DxUi.RichTextEditor.cpp:5608-5623` | Medium, per edit | `W7.4` |
| Rich documents | Layout chunks bake their absolute vertical origin into the text, so Enter re-lays out everything below; with a non-default line height, preparation skips chunks and builds one whole-document layout. | `DxUi.RichTextLayout.cpp:308-340`, `DxUi.RichDocumentLayout.cpp:338-344, 445` | High at the cap, per edit | `W7.3` |
| Rich documents | With Subtle table presentation, `MeasureTableOne` creates one uncached layout per cell: about `R·C` per one-character prose edit and `2·R·C − C` per resize. | `DxUi.RichSemanticGeometry.cpp:1421-1426, 1561-1562, 1615-1624` | High with Subtle tables, per edit | `W7.5` |
| Rich documents | Code-fence line numbers allocate one `PreparedLayout` per numbered line (up to 4,096), each through a full `RichText::Document`, `Snapshot()` and `Project()`; every fence lays out its own language badge. | `DxUi.RichSemanticGeometry.cpp:2849-2865, 2924-2944` | High in code-heavy documents, per edit | `W7.6` |
| Rich documents | Prose edits re-parse unchanged math and revalidate YAML front matter; `MathFontData::Build` re-creates the font face, copies the MATH table and does about 22,500 lookups whenever `SemanticLayout` rebuilds. | `DxUi.RichSemanticDocument.cpp:920, 940, 1286`, `DxUi.PreparedMath.h:444-459, 604-648` | Medium, per edit | `W7.2`, `W7.7` |
| Layout | Any pending layout flag walks the whole tree, copying `weak_ptr`s and running two `dynamic_cast`s per control; each ancestor reruns its layout even when the re-measured size is unchanged. | `DxUi.Controls.cpp:2393-2529`, `DxUi.cpp:1133-1154` | Medium, per frame with layout pending | `W6.3` |
| Layout | `Label::OnBoundsChanged` invalidates its typography on any bounds change, so a position-only move rebuilds the retained layout, which the theme and typography contract forbids. | `DxUi.Controls.cpp:2822-2826, 2985` | Medium, per frame while moving | `W6.3` |
| Layout | Plain `Label`s are eagerly flagged for visual preparation, and `Label` and `Button::PrepareVisualContent` run an `IsControlInTree` search before their cheap guards. | `DxUi.Controls.cpp:2808-2811, 2970, 3180-3192` | Medium, per frame during resize | `W2.9` |
| Accessibility and IME | With a client attached, a `Splitter` preview drag rebuilds the whole-window snapshot on every pointer move, and each `Slider` or `ProgressBar` value change runs three tree walks plus an index. | `DxUi.EditorControls.cpp:747`, `DxUi.Controls.cpp:5186-5198, 6467-6474` | High with a client attached, per input event | `W8.2` |
| Accessibility and IME | `EmbeddedHost::UpdateAccessibility` runs a full four-pass rebuild on every application call after a changed preparation, placement or focus, client or not; natively, one `WM_GETOBJECT` latches full rebuilds for the window's lifetime. | `DxUi.Accessibility.cpp:6377, 14897-14932` | Medium, per frame | `W8.1` |
| Accessibility and IME | With a client attached, every snapshot build finds labels by an unindexed whole-tree search per unnamed control, runs about 45 `dynamic_cast`s per `Label`, and copies up to 128 KiB of editor text 2–3 times. | `DxUi.Accessibility.cpp:2309-2942, 4092-4121, 4184` | High with a client attached on large forms, per input event | `W8.3` |
| Accessibility and IME | With a client attached, text-range word lookups scan from offset 0 and `ResolveText` copies the full text, up to 128 KiB, on every COM call. | `DxUi.Accessibility.cpp:4604-4630, 8332-8349` | High with a client attached on long documents, per input event | `W8.4` |
| Accessibility and IME | TSF `TextStoreACP` copies the whole document string about 19–21 times per lock (15–25 per CJK syllable) and imports state twice on commit; clipped `GetTextExt` falls back to per-character bound probes. | `DxUi.TextStoreACP.cpp:114-164, 936-1002` | Medium for 64 Ki-unit documents, per input event | `W8.5` |
| Motion | No shared motion system exists: at least six hand-rolled transition patterns, durations hard-coded (several in the public header), no motion tokens, and `MotionPolicy` has no caller. | `DxUi.Controls.cpp:6605-6651`, `src/Foundation/FrameRuntime.cpp:152-159`, `Specs/DesignSystem/tokens.json:815` | Medium (motion quality), per input event | `W5.1`, `W5.4`, `W5.14` |
| Motion | Several state changes snap: the `Toggle` knob jumps, the `Checkbox` mark appears without motion, and no popup or menu open or close animation was found. | `DxUi.Controls.cpp:1274, 4821-4825` | Medium (motion quality), per input event | `W5.4` |
| Motion | Nothing moves without a UI-thread repaint: no control has a transform, opacity or clip property, and `WindowHost` has one DirectComposition visual holding the swap chain. | `DxUi.WindowHost.cpp:835, 4465-4490` | High (motion quality), per frame | `W5.3`, `W5.9`, `W5.11` |
| Motion | Touch and pen arrive only as promoted mouse messages: `src` has no `WM_POINTER`, `InteractionContext` or DirectManipulation code, so there is no inertia or independent scrolling. | no occurrence in `src` | Medium, per input event | `W5.7`, `W5.8`, `W5.10` |
| Memory | A `WindowHost` keeps two swap-chain buffers, 2 × 8.29 MB at 1080p and 63.3 MiB at 4K, and no path releases them while minimized. | `DxUi.WindowHost.cpp:854, 4439-4447` | High, per window | `W9.2` |
| Memory | No video-memory budget or trim exists: `SetMaximumTextureMemory`, `ClearResources`, `Trim` and `QueryVideoMemoryInfo` are absent from `src`; hiding a view frees a 3.69 MB surface yet private bytes fall only 0.64 MB. | `Measurements/MenuDescriptions/2026-09-21/qualification/retention/candidate-9-raw.txt:1` | Medium, per window | `W0.3`, `W9.2` |
| Memory | Text undo is capped by count, not bytes: 64 full-text snapshots each way, up to 16 MiB per 64 Ki-unit `TextField`. | `include/DxUi/DxUi.h:4025`, `DxUi.TextInput.cpp:3362-3366` | High, per editor | `W9.3` |
| Memory | The heap keeps 5–15 MB free but committed, driven by text-layout churn; first-frame caches hold about 2.8 MB. | `Measurements/GridTextOverflow/2026-09-21/heap-attribution/README.md:18-22` | High, per process | `W9.5` |
| Memory | A painting `Grid` retains one layout of about 20 KB per visible cell, 6–15 MB full-screen; a 200,000-row select-all holds 3.2 MB of row IDs. | `Specs/Core/Core_PerformanceAndResources.md:778, 789`, `include/DxUi/DxUi.h:1533-1534` | High, per visible screen | `W2.5`, `W9.4` |
| Memory | With a client attached, each control's snapshot record is about 936 B by hand count, about 1–2 MB per 1,000 controls. | `DxUi.Accessibility.cpp:692-798` | Medium with a client attached, per control | `W9.7` |

## 4. Order of work

```mermaid
flowchart LR
    W1["W1 Correct now"]
    W0["W0 Truth"] --> W2["W2 Quick wins"]
    W2 --> W3["W3 Frame clock"]
    W2 --> W40["W4.0 Scene spike"]
    W40 --> W4["W4 Retained scene and regions"]
    W3 --> W5a["W5.1-W5.8 Motion system"]
    W2 --> W5a
    W4 --> W5b["W5.9-W5.12 Layers and materials"]
    W5a --> W5b
    W2 --> W6["W6 Text and layout"]
    W2 --> W7["W7 Rich documents"]
    W2 --> W8["W8 Accessibility and IME cost"]
    W0 --> W9["W9 Memory"]
    W4 --> W9
    W4 --> W10["W10 Scale"]
    W4 --> W104["W10.4 GPU backend, conditional"]
```

| Wave | What it delivers | Starts | Exit |
| --- | --- | --- | --- |
| `W0` Truth | Counters, a timing method that can say yes, memory metrics, fixtures `FX1`–`FX14`, the pixel oracle, a hardware attribution receipt | Now | Baseline receipt for every fixture; `W0.6` recorded; `W0.7` receipt from a hardware adapter |
| `W1` Correct now | Defects with deterministic tests: recovery, input, conformance, text | Now, in parallel with `W0` | Each item's regression test |
| `W2` Quick wins | The largest verified costs removed without new architecture | `W0.1` and `W0.4` exist | `G3`, `G10`, `G11` met |
| `W3` Frame clock | Deadlines instead of polling, a caret clock, native pacing, API revision 6 | `W2.10` | `G1` met; revision 6 landed |
| `W4` Retained scene and regions | Unchanged controls are replayed, unchanged pixels are not repainted | `W2.1`, `W2.3`, then the `W4.0` spike | `G2`, `G4` met; verifier clean |
| `W5` Motion | One motion system, every control animated, compositor motion in native hosts | `W3.1` and `W2.10` for `W5.1`–`W5.8`; `W4` and the `W0.9` review for `W5.9`–`W5.12` | `G14`, `G7` met |
| `W6` Text and layout | Width changes and layout proportional to what changed | `W2.1` | Gates on `FX10`, `FX12` |
| `W7` Rich documents | Per-keystroke work proportional to the edit | `W2.3` | `G12` met |
| `W8` Accessibility and IME cost | No cost without a client, small cost with one | `W1.3`, `W1.4` | `G9` met |
| `W9` Memory | Measured, enforced budgets | `W0.3`; `W9.4` and `W9.8` after `W4` | `G13` met |
| `W10` Scale | The same budgets at a thousand times the data; a GPU backend only if measured need | `W4` | `G15` met; `W10.4` built or closed |

Rules of order:

- `W1` never waits: its items need a failing test, not a baseline.
- No item in `W2` or later starts without its "before" receipt (`A15`), so `W0.1` and `W0.4` come first.
- The `W4.0` spike is measured after `W2.1` and `W2.3`, so retention is not credited with what a layout cache and a
  reuse fix already deliver.
- `W0.7` and `W0.10` decide between designs before they are built: `W0.7` orders `W4` against `W10.4`, and `W0.10`
  sets the scope of `W4.9` and `W5.9`.
- API revision 6 is declared once, at `W3.5` (`A8`).
- Two items that edit the same source file do not run at the same time.

If only ten things get done, these are the ten, in this order: `W2.1` retained text layouts; `W2.3` reuse across
edits; `W2.2` `ComboBox` popup layout; `W1.6` tooltip repaint; `W3.1` with `W3.2` (deadlines and the caret clock);
`W4.7` embedded partial preparation; `W2.5` `Grid` data paths; `W7.1` block-incremental semantic projection; `W5.1`
with `W5.4` (the motion system in every control); `W9.2` video memory.

### Delivery in pull requests

Decided by the developer on 23 November 2026. The plan stays one document; the work reaches `main` in three steps.

1. **Intermediate pull request.** The items ticked at a stable point merge first. Stable means: no known defect
   open against a ticked item, `main` merged in, and closeout step 3 green on the merged tree. Merged on 23 November 2026
   as pull request 291 (merge commit `972e3b52b`): 40 items, with the four focus-taking suites green in x64 Release,
   Debug and ASan Debug.
2. **Remaining items of `W0`–`W4` and `W6`–`W9`.** [PR #374](https://github.com/RedSalamanders/DxUi/pull/374)
   delivered 22 items on 4 December 2026. The [archived closeout](../Done/PR374Closeout_2026-12-03.md) records
   the review, final candidate and native qualification.
3. **`W5` Motion and `W10` Scale.** All 15 items of `W5` and all 4 items of `W10` move to a later pull request. No
   item of this plan waits for them, so the order of the other waves does not change.

What moves with step 3:

- Budgets `G7`, `G14` and `G15` get their receipts in step 3, not before.
- `W9.8` moves to step 3 with `W5.9`: after the `W4.0` no-go it caps nothing that exists before layers do.
- `W5.8` breaks source for pointer identity in embedded dispatch. It lands in the API revision that is open when
  step 3 is built: revision 6 if it is still unreleased, the next revision otherwise. `A8` no longer promises one
  source break for `W3.5` and `W5.8` together.
- `W0.9` stays in step 2. It is a measurement, and step 3 reads its result for `W5.9`–`W5.12`.
- `W0.10`'s judged run and the scroll rectangle of `W4.9` move to step 3 (decided by the developer on
  30 November 2026). The run needs a quiet machine with a 120 Hz display, and its receipt also decides `W5.9`'s scroll
  layers. `W0.10`'s prototypes are built and stay unmerged until then.
- `W6.5` moves to step 3 (decided by the developer on 2 December 2026). It is entered there on memory grounds, and its
  memory and CPU are measured on the hardware adapter and on WARP.
- Of the ten items listed above, `W5.1` with `W5.4` is delivered in step 3.

How step 2 closes, decided by the developer on 1 December 2026:

- **Proofs.** The corrections of a round land together and are proven once, on the tip that holds them all, with
  the suites their changes touch. A correction's own run covers only the tests it touches, in Debug and in the
  configuration where its defect shows. That the whole matrix still runs once at closeout, on an untouched desktop,
  is a reading of the delivery bar of step 1 and not part of this decision.
- **Reviews.** The round of 1 December 2026 is the last. Each item not yet reviewed independently (`W9.4`, `W2.4`,
  `W9.7`, the corrections of `W3.4` and of `W9.2`) is reviewed once. Of what those reviews prove, a crash, a wrong
  output, a leak and a false sentence are corrected; everything else is recorded as a stated limit in the item's
  row. The corrections of this round are not reviewed again: the proof round is their check.
- **`main`.** Merged into the branch on 1 December 2026, at `9b38ee543`, by three merge commits (`37dcae5bb`,
  `2a16f5084`, `a4294ac8b`): 137 commits of `main` since 23 November 2026, 30 files in conflict. Mechanics follow
  `main` (the names of private members, the layout of the test projects, the toolchain and its pinned engine);
  behaviour of both sides is kept; no test of either side is dropped. The proof round runs on the merged tree.
- **Gallery.** The five theme sheets under `docs/gallery` were republished on 2 December 2026 by the developer's
  decision, from the tree of `ab5fbfc4a`. They differ from the sheets of 23 November 2026 in three ways: `W7.7` added
  three tiles (each sheet is 380 pixels taller), ten tiles placed after them land at other fractional positions on the
  sheet with no change of their controls, and three rich-text tiles change by 4 to 12 pixels as their fragments say.
  The embedded example is unchanged. Two captures of the same tree are byte-identical.

### Step 2 follow-ups

DxUi maintainers retain the quiet RTX 5080 timing comparisons, 60/144 Hz input-to-present and pacing measurements,
and the W0.2, G4, W0.9, FX8/FX9 and FX13 replays listed in the [closeout](../Done/PR374Closeout_2026-12-03.md).
Keep the recorded budget misses open and use the exact fixture, adapter, display and calibration for each replay.
Check the taskbar thumbnail, Alt+Tab and restore animation on a physical desktop. The
[ecosystem audit](../Done/EcosystemAuditRemediation_2026-12-01.md) owns the Narrator, NVDA and real IME replays with
[remaining-work qualification](RemainingWork_2026-11-04.md#d-q1).

The W9.2 Radeon 860M replay measured `13,774,848` bytes in the closed-window device floor after first present and
`18,231,296` bytes after three cycles in either presentation mode. The unseen window retained zero extra bytes above
the history-matched closed floor. The one-show hide returned `9,175,040` bytes, or 55.3 percent of the nominal surface
size. Keep the 4.25 MiB device-floor growth and the absolute G13 targets of at most 8 MiB minimized and at least
90 percent returned open. [Radeon replay](https://github.com/RedSalamanders/DxUi/pull/374#issuecomment-7390480267)
· [Signed record](https://github.com/RedSalamanders/DxUi/pull/374#issuecomment-7394342927).

## W0 — Truth: measure before changing

Purpose: make every later claim provable with deterministic counters, timing that can confirm an improvement on
hardware, memory that is attributed, and two experiments that choose the architecture. Exit: a baseline receipt for
`FX1`–`FX14`; the `W0.6` result recorded in the Win32 host contract; a `W0.7` receipt from a hardware adapter.

- [x] **W0.1 Work counters.**
  - **Why**: the only deterministic work measure is the C++ allocation sink of the ComplexUi benchmark
    ([Embedded.Tests.ComplexUiBenchmark.h](../../../Tests/Embedded/Embedded.Tests.ComplexUiBenchmark.h) `:157-197`);
    `Paint` executions, tree visits, wakes, layouts, formats and devices are not counted. A `->Create…(` source match
    misses `CreateTextFormat` (3 of 19 sites are written with `->`), `CreateDeviceContext` (3 sites) and
    `D3D11CreateDevice`, which has no direct call site (function pointer, `src/Support/NativeRendering.h:12`).
  - **Change**: a private `Detail::WorkCounters` thread-local record of plain increments, dormant until a test sink
    reads it. Creation goes through counted helpers in [DxUi.Internal.h](../../../src/Controls/DxUi.Internal.h)
    (text layouts and formats, implicit `DrawTextW` layouts, effects, command lists, layers, brushes, geometries,
    bitmaps, device contexts, D3D11 devices, GDI captures, UI Automation snapshot builds with node and byte counts).
    Enforcement: counting COM wrappers around factory, device and device context in test executables, plus a
    `Tools/tests` check that matches creation method names regardless of receiver. Per-frame `churn = min(creates,
    destroys)`. Also counted: tree visits in `Tick`/`Paint`/`HitTest`, `Paint` executions, timer and pacer wakes by
    source, prepare/render/present, pixels painted, Direct2D draw calls.
  - **Gate**: on `FX5` the dirty frame reports 54 allocations (today's sink value) and a `Paint` count equal to the
    visible-control count; clean frames report 0 allocations, 0 creates and 0 churn; the matcher fails on a seeded
    raw `CreateTextFormat` call. No percent-overhead gate.
  - **Needs**: nothing. **Size**: L.

- [x] **W0.2 Timing that can say yes (input to D-P1).**
  - **Why**: today's runs are 5 rounds of 40 frames after 20 warm-up frames, "p95" is `frameMs[37]`, and every frame
    ends in a blocking one-pixel readback ([Embedded.Tests.ComplexUiBenchmark.h](../../../Tests/Embedded/Embedded.Tests.ComplexUiBenchmark.h)
    `:101-116`, `:151-200`); a clean round lasts about 15 ms, shorter than one scheduler quantum. A same-binary pair
    is "unstable" if any of 26 metrics moves beyond 5% or 2% ([BenchmarkGate.psm1](../../../Tools/BenchmarkGate.psm1)
    `:305-324`). Same-binary clean rate spans 9.90 to 2,626 frames per second (`Measurements/Performance/2026-10-10-aa`).
  - **Change**: at least 1,000 frames or 2 s per run; about six judged metrics; UI-thread `QueryThreadCycleTime` per
    frame with prepare and composite separate (already used by the form and grid benchmarks); D3D11 timestamp queries
    inside a disjoint query, read one frame late in test fixtures only; interleaved A/B/B/A runs; equivalence testing
    against a declared margin (3% CPU, 5% GPU) with the minimum detectable effect reported; a noise floor per metric
    from same-binary pairs; High Performance plan, pinned affinity, idle preflight with
    [Watch-BenchmarkHost.ps1](../../../Tools/Watch-BenchmarkHost.ps1). [Remaining work](RemainingWork_2026-11-04.md)
    owns D-P1; this item supplies the method and the calibration receipt and does not redefine that policy.
  - **Assumes**: `A6`.
  - **Gate**: on `FX5` dirty and `FX3`, five sessions of same-binary pairs on a hardware adapter; each judged metric's
    same-binary spread stays below the declared margin, or the metric is recorded as advisory with its noise floor.
  - **Needs**: nothing. **Size**: M.

- [x] **W0.3 Memory metrics.**
  - **Why**: receipts record private bytes, working set, `surfaceBytes`, `replacementPeakBytes` and allocation counts
    only ([Embedded.Tests.ComplexUiBenchmark.h](../../../Tests/Embedded/Embedded.Tests.ComplexUiBenchmark.h) `:200-206`);
    same-binary private-bytes noise is about 315 KB, and on WARP video memory is folded into private bytes. No
    `QueryVideoMemoryInfo`, per-cache bytes, retained live bytes or hidden residency exists in the repository.
  - **Change**: live tracked C++ bytes after scene build and after warm-up via the existing counting `operator new`;
    per-cache resident bytes and entry counts (layouts, runs, brushes, formats, bitmaps) in `EmbeddedStatistics`
    (`include/DxUi/Embedded.h:103`); `IDXGIAdapter3::QueryVideoMemoryInfo` local and non-local usage on hardware;
    hidden and minimized residency deltas; `static_assert(sizeof(T) <= N)` probes for `Control`, `Label`, `Button`,
    `Toggle`, `Checkbox`, `RadioButton`; a Debug-only live-device-object report and tracked-delta check at teardown.
    Private bytes and working set stay advisory bands.
  - **Gate**: the `FX5` receipt carries every field above; size probes compile at today's sizes; Debug teardown of
    `FX5` reports 0 live tracked bytes and 0 DxUi-created live device objects.
  - **Needs**: nothing. **Size**: M.

- [x] **W0.4 Fixtures and baseline receipt.**
  - **Why**: all retained performance evidence is one fixture: 83 controls at 1280×720, 96 DPI, WARP, offscreen,
    absolute layout, reduced motion (`Samples/ComplexUi/ComplexUiScene.h:69-116`); nothing scrolls a large list,
    resizes a window, runs at 4K, holds thousands of controls, takes text input or measures startup.
  - **Change**: add `Embedded.Tests.PerformanceFixtures.h` and `Controls.Tests.PerformanceFixtures.cpp` defining:
    - `FX1` idle caret: focused single-line `TextField`, editable and read-only, 10 s; plus a focused 64 Ki-unit
      multiline `TextField`. Proves `G1`; with `FX5`, `G4`.
    - `FX2` `ComboBox`: 500 items, open with 60 hover moves and closed with 20 typed characters; plus a 100-item popup
      in which every row fits. Proves `G3`, `G11`.
    - `FX3` `Grid`: 2,048 rows, 100 wheel notches, 60 fractional touchpad deltas, 30 column-resize steps, 200 arrow
      keys; plus a grouped variant with 10,000 groups and a 200,000-row select-all. Proves `G3`, `G8`, `G13` (cells).
    - `FX4` menus: 4,096-row `MenuPopup` with 100 keyboard steps and an open/close cycle; ten menu sessions in an
      embedded-only application. Proves `G10`, `G3`.
    - `FX5` ComplexUi: the existing 83-control fixture, clean and dirty frames. Proves `G2`, `G3`, `G11`; `G4` when
      also run at 3840×2160 and 192 DPI on hardware.
    - `FX6` accessibility: 100 mutations with 0 and with 1 UI Automation client; a word walk over a 64 Ki-unit
      document; a `Splitter` drag of 200 px; 100 `Slider` steps. Proves `G9` and the `W8` gates.
    - `FX7` IME: a 10-syllable composition and commit in a 64 Ki-unit `TextField` and `RichTextEditor`. Proves the
      `W8` gates.
    - `FX8` rich typing: a 64 Ki-unit document with 3 math blocks, 2 diagrams, 2 raster images, 1 SVG, a 200×5
      table and a numbered code fence of 2,000 lines; 100 one-character inserts, 10 Enter presses, 50 arrow keys, a
      30-step width resize. Proves `G12`.
    - `FX9` large-list scroll: 100,000-row and 1,000,000-row `Grid`, and a 10,000-row `Tree`, scrolled continuously
      for 10 s. Proves `G6`, `G15` and row-count-independent memory (`G13`).
    - `FX10` live resize: a `WindowHost` swept from 800×600 to 3840×2160 in 30 steps. Proves the `W6` gates.
    - `FX11` motion: `PageHost` slide, `Tree` expand and collapse, toggle/checkbox/slider state changes, popup open and
      close, all with motion enabled, sampled at 30/60/144/240 Hz. Proves `G14`, `G7`.
    - `FX12` dense screen: 2,000 controls at 3840×2160 and 192 DPI; a 10,000-control form; and a variant using 120
      distinct text-format keys. Proves `G5`, `G15`, `G13` (per control), `G2`.
    - `FX13` whole application: 60 s idle; cold start to first presented frame. Proves `G1` (nothing armed) and `G13`
      (idle and minimized); records cold start.
    - `FX14` tooltip path: the pointer moving inside one tooltip-bearing control during the hover delay and while
      shown. Proves `G1`, `G2`.
  - **Change (receipt)**: `Measurements/PerformanceAndMotion_2026-11-13/` holds every `W0.1` counter, `W0.3` memory
    field and, on hardware, `W0.2` timing per fixture, with source commit, dirty flag, build profile, compiler, OS build,
    adapter and driver (or WARP version), refresh rate, power plan and host-idle record, plus a README per scenario.
  - **Assumes**: `A6`, `A7`.
  - **Gate**: the receipt exists with these fields for `FX1`–`FX14`; two consecutive WARP runs give equal counters.
  - **Needs**: `W0.1`, `W0.3`; `W0.2` for timing fields. **Size**: L.

- [x] **W0.5 Incremental-versus-fresh oracle.**
  - **Why**: retention, regions and culling (`W2`, `W4`) can leave stale pixels that no counter sees. A native partial
    frame read before present holds pixels two frames old outside the dirty rectangle
    ([DxUi.WindowHost.cpp](../../../src/Controls/DxUi.WindowHost.cpp) `:5189-5194`), caret and progress phases depend
    on time, and effect intermediates may depend on the clip.
  - **Change**: add `Controls.Tests.IncrementalParity.cpp` and `Embedded.Tests.IncrementalParity.h`. Seeded mutation
    scripts (text, bounds, visibility, hover/focus/press, capture, scroll, theme, DPI 96/144/192, LTR/RTL, popup
    open/close, detach during hover or timers, rich edits) render incrementally and fresh after a new
    `DebugDropRetainedStateForTest()` on both hosts. Compare exact premultiplied BGRA on WARP, all bounds and the UI
    Automation snapshot, reading the embedded texture or the `W0.6` presented image. Frozen injectable clock; effects
    pinned to one optimization mode or exempted by name. Every cache registers with the drop hook.
  - **Gate**: 0 BGRA differences on today's code across the scripts; a test-only injected stale cache yields a nonzero
    difference; after the drop hook every registered cache reports 0 entries.
  - **Needs**: nothing (`W0.6` for native presented reads). **Size**: M.

- [x] **W0.6 Presented-frame truth test.**
  - **Why**: the comment at [DxUi.WindowHost.cpp](../../../src/Controls/DxUi.WindowHost.cpp) `:5071-5073` in
    `ControlHost::Render` credits `FLIP_SEQUENTIAL` with preserving content; the actual mechanism is the runtime copy
    of the previous frame's updated areas at `Present1`
    ([DXGI 1.2 presentation improvements](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/dxgi-1-2-presentation-improvements)).
    DxUi clears and repaints the whole dirty rectangle (`:5105-5137`) and forces a full first present after create and
    resize (`:4514-4516`, `:4591-4592`). No test observes the presented image.
  - **Change**: a `WindowHost` test presents a full frame, then partial A, then partial B through
    `DebugRenderDirtyRectForTest` (`:3046`), and observes the presented image with a non-activating capture of the
    composed window added to the test harness, on WARP and one hardware adapter, in `HwndSwapChain` and
    `CompositionSwapChain`. Expected: pixels outside B are current. It also asserts that `CaptureCurrentBackBuffer`
    (`:4960`) sees pre-present content outside B, as a property of that API. Record in
    [Win32 host](../../Rendering/Rendering_Win32Host.md); correct the comment (coordinate with `W1.1`).
  - **Assumes**: `A6`.
  - **Gate**: 0 BGRA differences between the presented image after B and a full render of the same state, per adapter
    and mode.
  - **Needs**: nothing. **Size**: M.

- [x] **W0.7 Hardware attribution receipt.**
  - **Why**: no profile of where frame time goes exists; there is no timestamp query or hardware-GPU receipt anywhere
    in `src/`, `Tests/` or `Tools/`, and the benchmark readback is not displayed FPS
    ([performance](../../../docs/performance.md) `:301-303`). The choice between `W4` and `W10.4` rests on it.
  - **Change**: a local run of at least 10 s per fixture on `FX5`, `FX3` and `FX12` at 1920×1080 and 3840×2160:
    sampled CPU by module (DxUi, `d2d1`, `dwrite`, `d3d11` plus driver, other), `EndDraw` CPU, GPU time from timestamp
    queries around `BeginDraw`/`EndDraw`, `Present` time, and the `W0.1` Direct2D call count. Receipt
    `attribution.json` with adapter and driver identity.
  - **Assumes**: `A6`; CPU sampling needs a session with kernel-trace rights, refused on the current workstation
    ([performance](../../../docs/performance.md) `:75`).
  - **Gate**: the receipt exists with these fields for all three fixtures on one hardware adapter. Decision rule: if a
    full frame of `FX12` costs ≤ 4 ms at 4K with GPU below CPU, `W4` proceeds and `W10.4` stays closed. If it exceeds
    8.33 ms and `d2d1`, `d3d11` and driver submission dominate, `W10.4`'s entry condition is evaluated. Between the
    two, `W4` proceeds and the receipt is repeated after `W4` before `W10.4` is judged.
  - **Needs**: `W0.1`, `W0.2`, `W0.4`. **Size**: M.

- [x] **W0.8 Trace provider.**
  - **Why**: input to present (`G8`) cannot be observed today; the only ETW mention is a test comment
    (`Tests/Embedded/Embedded.Tests.ComplexUiBoundaries.h:318`), and a consumer cannot diagnose a field stall without
    a debugger.
  - **Change**: one TraceLogging provider, dormant unless a session enables it, emitting input received, frame
    requested with reason, prepare begin/end, present (composite in the embedded host), and wake source. Events are
    written on the thread doing the work; the embedded host adds no thread or timer.
  - **Gate**: with no session, `FX5` dirty frames show 0 added allocations; with a session on `FX3` in a
    `WindowHost`, every input yields exactly one input-received event and every present one present event, giving
    `G8` per input.
  - **Needs**: nothing. **Size**: M.

- [x] **W0.9 Presentation-mode comparison.**
  - **Decided by the developer** (2 December 2026): the default native presentation mode stays `HwndSwapChain` in this
    release (`A5`); `CompositionSwapChain` stays selectable. Known of composition at that time: a stale first image
    after about 1 in 20 restores of a minimized window, and nothing shown when it is attached to a window that has
    already presented through an HWND swap chain.
  - **Why**: composition mode renders to a premultiplied target cleared to transparent, HWND mode to an opaque target
    cleared to the window background; `DXGI_SCALING_STRETCH` at `DxUi.WindowHost.cpp:4446` is shared by both modes and is required only
    for composition. What a consumer relying on the default would see change is unrecorded.
  - **Change**: run `FX5` and a text-heavy page in `HwndSwapChain` and `CompositionSwapChain`, on WARP and one hardware
    adapter. Pixels: antialiasing mode used, rounded-edge pixels, transparent areas (presented image, `W0.6`). Cost:
    `W0.7` breakdown, `W0.8` input to present, private bytes, video memory (`W0.3`). Behavior: live resize, occlusion
    and minimize, device loss, a DPI-changing monitor move, a remote session, a child `HWND`. Scope: every host a
    consumer creates without naming a mode. Receipt `presentation-mode.json` with a written summary.
  - **Assumes**: `A5`, `A6`.
  - **Gate**: the receipt exists with all four parts on both adapters; counters and read-back decide, timing advises.
  - **Needs**: `W0.3`, `W0.6`, `W0.7`, `W0.8`. **Size**: M.

- [ ] **W0.10 Scroll prototype, three ways.**
  - **Why**: scrolling is the most common full-viewport motion, and region invalidation alone does not make it cheaper
    than a full repaint; `ScrollPanel` only clips (`DxUi.Controls.cpp:11311`), and `Present1`'s scroll rectangle is
    unused.
  - **Change**: unmerged prototypes on `FX9` at 120 Hz: (a) full repaint; (b) scroll-rectangle band repaint through
    `Present1` in `WindowHost`, a self-copy of DxUi's texture during preparation in `EmbeddedHost`; (c) a
    DirectComposition visual offset over a retained surface (`WindowHost` only). Record missed frames (`W0.8`),
    UI-thread CPU (`W0.2`) and resident and video bytes (`W0.3`). Only the receipt is kept.
  - **Assumes**: `A6`; a 120 Hz display on the reference machine.
  - **Gate**: the receipt exists for (a)–(c). Decision rule: if (b) gives 0 missed frames (`G6`), `W4.9` carries the
    scroll rectangle and `W5.9` serves transforms and opacity, not scrolling. If only (c) does, `W5.9` adds scroll
    layers under a surface budget the developer approves (`W9.8`) and `W4.9` does not add the scroll rectangle. If
    (a) already does, neither adds scroll-specific work.
  - **Needs**: `W0.2`, `W0.3`, `W0.4`, `W0.8`. **Size**: M.

- [x] **W0.11 Evidence anchors.**
  - **Why**: plan claims cite `path:line` anchors that drift as source changes; nothing checks them against `HEAD`.
  - **Change**: a tooling test under `Tools/tests`, run by
    [Invoke-ToolingTests.ps1](../../../Tools/tests/Invoke-ToolingTests.ps1), resolves every source anchor in
    `Specs/Plans/WIP/*.md` at `HEAD`: the file exists, a line or range lies within it, and a backticked symbol written
    with the anchor occurs in that file. Anchors that lost their symbol are reported as drifted.
  - **Gate**: the test passes on this plan at `HEAD` and fails on seeded fixtures for a missing file, an
    out-of-range line and a missing symbol.
  - **Needs**: nothing. **Size**: S.

## W1 — Correct now (no dependency on W0)

Fix defects that have deterministic functional tests, independently of the measurement wave. Exit: every item's named
regression test passes in x64 Debug, Release and ASan Debug and asserts the behaviour stated in its gate.

- [x] **W1.1 Host recovery and input.**
  - **Why**: a failed device or swap-chain recreation returns from `Render` without invalidating or scheduling a retry,
    so the window stays blank (`DxUi.WindowHost.cpp:5045-5050`; failure paths `:754-808`), and a loss → recreate → loss
    loop has no backoff (`:5240-5250`). `EmbeddedHost::DispatchPointer` releases capture on the first button-up of a
    chord (`src/Rendering/Embedded.cpp:987-990`); both hosts drop `MiddleUp` (`src/Rendering/Embedded.cpp:954`,
    `DxUi.WindowHost.cpp:3628-3632`). `ScrollPanel::OnMouseWheel` invalidates and reports handled at a clamped bound
    (`DxUi.Controls.cpp:11820-11825`), repainting the window and blocking scroll chaining. Each swap-chain resize clears
    the brush cache (`DxUi.WindowHost.cpp:4612`, `:4552`) though brushes are device-context resources. The `#else`
    `Render` body is dead (`:4708-4952`, `include/DxUi/Configuration.h:4`); the comment at `DxUi.WindowHost.cpp:5070-5073` gives the wrong
    reason why partial frames present correctly.
  - **Change**: `WindowHost` schedules a one-shot retry on its own HWND after a failed recreation and backs off on
    repeated failure or loss, resetting after a successful `Present`; the embedded host reports the failure and owns no
    timer (`A3`). Embedded capture follows a button mask and ends with the last button-up. Both hosts deliver `MiddleUp`.
    `ScrollPanel` returns unhandled and invalidates nothing when the offset is unchanged. Delete both brush clears
    (`DiscardDeviceResources` still clears on device change) and the dead body. The comment states that `Present1`
    keeps the presented frame correct and only pre-present readers see older content (`W0.6` records the observation).
  - **Assumes**: item-specific: the backoff starts at one frame and doubles to a 1 s cap, declared in the Win32 host
    contract.
  - **Gate**: new cases in `DxUi.Tests.WindowHost.cpp` and the embedded suite: with `_debugSizeResourceFailureStage`
    (`DxUi.WindowHost.cpp:4421`) failing one recreation, a full frame presents after the fault clears with no external
    invalidation; a persistent injected loss retries exactly on the declared schedule (test clock); Left down, Right
    down, Left up keeps capture and Right up releases it; a middle release reaches the control in both hosts; a wheel at
    the bound is unhandled with 0 invalidations and the outer `ScrollPanel` scrolls; 30 resize steps create 0 brushes.
  - **Needs**: nothing. **Size**: L.
- [x] **W1.2 Control correctness.**
  - **Why**: `CardPanel::SetCornerRadius` stores the radius without invalidating (`DxUi.Controls.cpp:2736-2739`).
    `Grid` applies the wheel delta as a float (`DxUi.Grid.cpp:5891`), then `ClampScrollOffsets(normalizeVertical = true)`
    (`include/DxUi/DxUi.h:5525`) floors the offset to a row (`DxUi.Grid.cpp:7311`): a downward touchpad delta under a
    third of a notch is lost and an upward one jumps a whole row. `Grid` and `Tree` hard-code 3 rows per notch
    (`DxUi.Grid.cpp:5891`, `DxUi.Tree.cpp:2154-2173`); `TextField` honours `SPI_GETWHEELSCROLLLINES`
    (`DxUi.TextInput.cpp:303`). `Ctrl+Shift+Click` takes the Shift branch first and `SetRange` wipes disjoint
    selections (`DxUi.Grid.cpp:6749-6761`).
  - **Change**: `SetCornerRadius` invalidates on change. `Grid` keeps an unsnapped wheel target and draws the target
    rounded to the nearest row; any non-wheel scroll resets the target (`W5.7` replaces snapping with pixel scrolling).
    `Grid` and `Tree` read lines per notch through the helper `TextField` uses, refreshed on `WM_SETTINGCHANGE`;
    `WHEEL_PAGESCROLL` scrolls one page. `Ctrl+Shift+Click` adds the anchor-to-target range, skipping collapsed
    groups, to the existing selection and keeps the anchor.
  - **Assumes**: item-specific: DxUi follows the Windows list convention (`Ctrl+Shift+Click` adds the range to the
    existing selection).
  - **Gate**: new cases in `DxUi.Tests.Controls.cpp`, `DxUi.Tests.Grid.cpp` and `DxUi.Tests.Tree.cpp`: a radius change
    invalidates once and changes the WARP corner pixels; four 30-unit deltas move down 3 rows and four upward return
    to the start row (today: 0 rows down, 4 rows up); with the lines setting overridden to 5, one notch moves 5 rows in
    `Grid` and `Tree`; `Ctrl+Click` rows 2 and 10, then `Ctrl+Shift+Click` row 14, selects {2, 10–14}.
  - **Needs**: nothing. **Size**: M.
- [x] **W1.3 UI Automation conformance.**
  - **Why**: Win64 `WM_GETOBJECT` compares the sign-extended `lParam` (`DxUi.Accessibility.cpp:13954`), so a
    zero-extended `UiaRootObjectId` falls through to the MSAA proxy and an empty window
    ([WM_GETOBJECT](https://learn.microsoft.com/en-us/windows/win32/winauto/wm-getobject)). A toggle `Button` exposes
    Invoke and Toggle (`:5270-5284`). Every composition change, commit included, raises `Composition` with an empty
    array (`:14733-14738`). `FindRegisteredAccessibilityTarget` uses only `GetPropW` (`:1330-1336`), so unregistration
    after a missed `WM_NCDESTROY` skips the release and `UiaDisconnectProvider` (`:13723-13756`).
    `MakeEmptyAccessibilitySnapshot` allocates inside `noexcept` paths with no `Failure::Scope` (`:1338-1358`, `:13713`,
    `:13891`). An unnamed `TextField` or `ComboBox` publishes its content as Name (`:4162-4166`, `:4174`, `:2337`).
    `:1561-1566` is unreachable.
  - **Change**: compare `static_cast<DWORD>(lParam)`; `SupportsInvokePattern` excludes a `Button` with a toggle state;
    raise `Composition` with the changed slice while composing and `CompositionFinalized` with the committed string;
    fall back to the registered set when `GetPropW` fails; allocate one immutable empty snapshot at registration; Name
    comes from the label or stays empty, the content staying in Value and Text; delete the dead branch. Record the
    naming rule in [input and accessibility](../../UI/UI_InputAndAccessibility.md).
  - **Gate**: new cases in `DxUi.Tests.Accessibility.cpp` with `Support.Tests.UiaTestClient.h`: a zero-extended
    `lParam` returns the root provider; a toggle `Button` reports Toggle and not Invoke, a plain `Button` Invoke; a
    commit raises one `CompositionFinalized` carrying the committed text and no empty `Composition`; an HWND destroyed
    before `Detach` disconnects its provider and leaks no target; unregistration allocates nothing; an unnamed field
    with text reports an empty Name and raises no Name change while typing.
  - **Needs**: nothing. **Size**: M.
- [x] **W1.4 TSF conformance.**
  - **Why**: `GetACPFromPoint` ignores `dwFlags` (`DxUi.TextStoreACP.cpp:1728`), acts as nearest-and-round inside the
    view (`:558-567`) and returns `TS_E_INVALIDPOS` outside (`:553-556`), where the contract defines `TS_E_INVALIDPOINT`
    and `TS_E_NOLAYOUT`
    ([GetACPFromPoint](https://learn.microsoft.com/en-us/windows/win32/api/textstor/nf-textstor-itextstoreacp-getacpfrompoint)).
    `RequestSupportedAttrs` is a no-op and `RetrieveRequestedAttrs` always fetches 0 (`:1637-1641`, `:1682-1692`), so no
    input scope reaches a TIP. External changes notify `TS_TEXTCHANGE{0, oldSize, newSize}` (`:2012`), re-anchoring
    every TIP range though the O(N) compare at `:2005` already locates the change. The TSF path resets the conversion
    target and clauses (`DxUi.NativeTextInput.cpp:1316-1322`).
  - **Change**: honour `GXFPF_ROUND_NEAREST` and `GXFPF_NEAREST` and return the documented errors; serve
    `GUID_PROP_INPUTSCOPE` as the store's existing `ITfInputScope` (`DxUi.TextStoreACP.cpp:1388-1405`); compute the
    common prefix and suffix for `TS_TEXTCHANGE`; map `GUID_PROP_ATTRIBUTE` `TF_DISPLAYATTRIBUTE` spans to the target
    range and clause boundaries through a pure function. Masked fields keep TSF deactivated
    (`DxUi.NativeTextInput.cpp:1102-1104`).
  - **Gate**: new cases in `Controls.Tests.TextStoreComposition.h`: each flag and out-of-view point returns the
    documented result; a numeric and a URL field return their input scope; a middle edit of "abcdef" to "abXYef"
    notifies `{2, 4, 4}`; the attribute mapping turns a three-clause span set into three boundaries and one target
    range. One Japanese IME composition under `test.ps1 -Interactive`, with the developer's agreement, confirms it.
  - **Needs**: nothing. **Size**: M.
- [x] **W1.5 Text correctness.**
  - **Why**: `PreparedLayout::TryCaret` always hit-tests with `isTrailingHit = FALSE` (`DxUi.RichTextLayout.cpp:620`) and
    `Caret(position)` has no affinity (`include/DxUi/RichTextLayout.h:259`), so a caret at a soft wrap cannot sit at the
    end of the upper line. Above `MaximumCodeTokens` = 4,096 (`include/DxUi/RichCodeTokenizer.h:25`) `TokenizeCode`
    clears all coloring (`DxUi.RichCodeInk.h:103-107`). `SelectSingleLineWordAt` classes astral letters as punctuation
    (`DxUi.SingleLineTextEditing.cpp:845-857`) although a `uint32_t` overload exists (`:150-155`). `StatusStrip`
    leading elision cuts inside grapheme clusters after a binary search of layouts (`DxUi.Controls.cpp:10398-10432`).
    Multiline `TextField` selection uses the snapped width (`DxUi.TextInput.cpp:810-812`), the text its unsnapped width
    (`:1670`), so the two wrap differently at fractional DPI.
  - **Change**: an additive `Caret(position, affinity)` overload with `Upstream`/`Downstream`, carried by the editor's
    caret; on overflow keep the first 4,096 tokens and leave the rest plain; decode code points before classing; one
    layout and its cluster metrics choose a cluster-safe cut; selection and caret use the text layout's own width.
  - **Gate**: new cases in `Controls.Tests.RichTextLayout.cpp`, `Controls.Tests.RichTextEditor.cpp`,
    `Controls.Tests.TextElements.cpp`, `DxUi.Tests.Controls.cpp` and `DxUi.Tests.MultilineText.cpp`: `End` on a wrapped
    line puts the caret at the upper line's end; a 5,000-token fence colors its first 4,096 tokens; double-click inside
    U+20000 U+20001 selects both; elision of combining-mark and ZWJ-emoji text never starts mid-cluster and creates 1
    layout; at 125% and 150% the selection rectangles equal the text layout's hit-test ranges. Harness gallery captures
    of the `StatusStrip` and multiline `TextField` tiles at 100%, 125% and 150%.
  - **Needs**: nothing. **Size**: L.
- [x] **W1.6 Tooltip repaint.**
  - **Why**: while a tooltip is pending, `TooltipLayer::SetTooltipDelayed` reports a change whenever only the pending
    origin moved (`DxUi.Controls.cpp:12044-12050`) and the host requests animation and invalidates the window
    (`DxUi.WindowHost.cpp:1788-1792`), so every pointer move over a tooltip-bearing control during the hover delay is a
    full-window frame. `Tree::OnMouseMove` passes the pointer as the tooltip origin (`DxUi.Tree.cpp:1680`);
    `TooltipLayer::SetTooltip` then reports a change on every move (`DxUi.Controls.cpp:11891`) and `ControlHost`
    invalidates (`DxUi.WindowHost.cpp:1727-1730`).
  - **Change**: a moved pending origin is stored and reported unchanged; `Tree` passes an origin captured when the
    hovered row changes. Coordinate with the tooltip state machine in
    [explicit state machines](../Done/ExplicitStateMachines_2026-11-10.md); this item does not redefine it.
  - **Gate**: new cases in `DxUi.Tests.Tooltip.cpp` and `DxUi.Tests.Tree.cpp` on the `FX14` path: 50 moves inside one
    control during the delay cause 0 invalidations and the tooltip still shows at the last pointer origin; 50 moves
    within one `Tree` row cause 0 invalidations and crossing to the next row causes 1. Harness gallery capture of the
    `Tree` tooltip tile.
  - **Needs**: nothing. **Size**: S.

## W2 — Quick wins: large effect, small change

Remove the biggest verified costs with the caches and helpers DxUi already has, without new architecture. Exit: every
item's gate met on its fixture with a before-and-after receipt (`A15`), and `G3`, `G10` and `G11` met.

- [x] **W2.1 Retained text layouts.**
  - **Why**: `DrawCenteredText` (`DxUi.Controls.cpp:1072-1095`, 61 callers) calls `DrawTextW`, which lays out the whole
    string on every call; plain `Label` returns early from preparation (`:2972-2976`) and paints the same way. `Label`
    measure creates a fresh layout and a heap line-metrics vector per call (`DxUi.Layout.cpp:99`, `:266`, `:291`), and
    paint shapes the string again. `G11` today: one layout per call.
  - **Change**: a host-owned table of `Grid`-style entries reached through `FindTextLayoutEntry` and released by
    `EndTextLayoutPaint` after each host paint (`DxUi.Internal.h:333-388`), keyed by text, format `com_ptr`, rect width
    and height at 1/64 DIP and draw options; `DrawTextLayout` at the rect origin with `kTextDrawOptions`. Bound as the
    `Grid` tables (32 to 16,384 entries, `DxUi.Grid.cpp:382-384`); a hidden or detached host keeps none. `Label` measures
    with one stack `DWRITE_LINE_METRICS` and paints with the measured layout when the arranged size matches. A miss in
    embedded paint runs in preparation (`src/Rendering/Embedded.cpp:641`), never in composition (`A3`). `W4.1` revisits
    eviction once unchanged controls stop repainting.
  - **Assumes**: `A2`, `A3`; item-specific: `DrawTextLayout` of a layout sized to the rect draws what `DrawTextW` draws.
  - **Gate**: on `FX5`, 0 layouts created per hover dirty frame (`G11`) and 0 DxUi-owned allocations per `Label`
    measure; exact WARP BGRA parity with today on `FX5` and every harness gallery tile at 100%, 150% and 200%; resident
    entries never exceed the strings drawn by the last two paints.
  - **Needs**: `W0.4`, `W2.9`. **Size**: M.
- [x] **W2.2 `ComboBox` popup layout.**
  - **Why**: each `UpdatePopupLayout` measures every filtered item with a fresh DirectWrite layout
    (`DxUi.ComboBox.cpp:2577-2681`, `:2689-2700`; `DxUi.SingleLineTextEditing.cpp:374-381`), and paint calls it
    `1 + 2V` times (`DxUi.ComboBox.cpp:857`, `:3095`, `:3118`): 8,500 layouts per paint at 500 items. When every row fits, `V = M`
    (`:2616-2622`), giving `(1 + 2M) × M` (20,100 at 100 items). Three hit-tests per `WM_MOUSEMOVE` repeat it (1,500
    layouts per message at 500 items), and each typed character runs it while closed (`:2114-2115`).
  - **Change**: measure each item's width once per items and typography/DPI revision into a `float` per item; the popup
    width is the maximum over the filtered indices. `PopupLayout` is computed once per state change and
    `GetPopupItemRect`/`GetPopupItemTextRect` derive rows arithmetically and mutate nothing. The edited-text layout of
    `EnsureEditableCaretVisible` stays.
  - **Gate**: on `FX2`, width-measurement layouts (`testSingleLineMeasureLayoutCreations`, `DxUi.Internal.h:795`) are 0
    per open hover frame, 0 per typed character open or closed, and 0 per paint of the 100-item all-fit popup after the
    first measure; exact WARP parity of the open popup.
  - **Needs**: `W0.4`. **Size**: S.
- [x] **W2.3 Reuse across edits.**
  - **Why**: image and native-object reuse requires `state_->document == document` (`DxUi.RichSemanticGeometry.cpp:2437`,
    `:2447`) and every edit builds a new semantic document (`DxUi.RichSemanticDocument.cpp:2848-2855`), so each
    keystroke re-uploads every raster image (up to `MaximumDecodedBytes`, 64 MiB, `DxUi.RichImageResources.h:26`),
    re-parses and re-rasterizes every SVG, and rebuilds every formula and diagram. Raster lookup is already keyed by
    pixels (`DxUi.RichSemanticGeometry.cpp:289`), SVG by pixels and size (`:310`); math and diagrams look up by element index (`:364`, `:2671`).
  - **Change**: drop the `document ==` condition from raster and SVG reuse, keeping the target, epoch and option checks.
    Math carries by expression source, font size, display mode, DPI, reading direction, math font family and resource
    generation; diagrams by graph source, revision, palette, DPI and resource generation. The carry reads only the
    previous generation and anything the new one does not claim is released at publication, so it is bounded by what
    the previous document held.
  - **Gate**: on `FX8`, per one-character prose insert `testRichMathPreparations` 0, `testRichSvgRasterizations` 0,
    diagram preparations 0 and image upload bytes 0 (both counters added); geometry and WARP pixels equal a fresh
    preparation of the edited document; deleting a formula releases its prepared object at publication.
  - **Needs**: `W0.4`. **Size**: M.
- [x] **W2.4 Popup paint and devices.**
  - **Decided by the developer** (25 November 2026): the embedded part is not built as written. In place of a borrowed
    device, the thread's shared native device stack stays alive while an `EmbeddedHost` is attached on that thread ("yes
    put in the spec "Keep the stack alive""). And the backdrop blur of a popup is kept as a bitmap made when it opens,
    with a one-level pixel change accepted in blurred popups ("Yes, keep bitmap"); `Solid` popups stay exact.
  - **Decided by the developer** (1 December 2026): the kept stack is released after it has been idle. The review of
    that day measured what the stack costs in DxUi while no popup is shown: 41 to 43 MiB of private memory and 8.7 MiB
    of dedicated video memory (RTX 5080, x64 Release), against the 15 to 19 MiB of a standalone program that the
    decision of 25 November 2026 had before it. Asked again with the measured figure, the developer chose "Release it
    after idle" over keeping it. That the idle time is 30 seconds, and an internal constant and not a public setting,
    is a reading made while building it and not part of the decision.
  - **Why**: every popup paint re-blurs a static capture (`DxUi.ComboBox.cpp:348`, `DxUi.Menu.cpp:717`, `DxUi.cpp:179`),
    runs two shadow passes, each a `CreateCommandList` plus a shadow effect (`DxUi.Controls.cpp:258`, `:283`, `:804-805`),
    and recreates `CreateLayer`, rounded geometry, two stop collections and gradient brushes (`DxUi.ComboBox.cpp:341`,
    `:359`, `:414-428`; `DxUi.Menu.cpp:710`, `:728`, `:778-793`), which are visible pixels on `Solid` too
    (`DxUi.ComboBox.cpp:252-254`).
    `MenuPopup` renders before show (`DxUi.Menu.cpp:4224`) and again through `InvalidateRect` (`:4243`). Closing the last
    popup on a thread with no other native host destroys the shared device stack (`DxUi.WindowHost.cpp:716-722`):
    one device creation per menu session in embedded-only applications (`G10`).
  - **Change**: blur the capture once at open into a retained bitmap; pre-render both shadow passes once per popup size
    (`W4.4` generalizes); retain geometry, stop collections and brushes per popup and in `PaintTransientSurfaceBackdrop`
    (`DxUi.cpp:152-201`), gradients kept on `Solid`; `PushLayer(..., nullptr)`. Drop the redundant `InvalidateRect`;
    keep the pre-show render. A popup opened from an `EmbeddedHost` renders with that host's borrowed device
    (`src/Rendering/Embedded.cpp:253`); its DirectComposition device is owned by the embedded host and released at
    detach or `ReplaceDevice`. The capture remains until `W5.12` (`A12`).
  - **Assumes**: `A3`, `A12`.
  - **Gate**: on `FX2` and `FX4`, 0 effect, command-list, layer, geometry or stop-collection creations and 0 blur or
    shadow passes per steady popup frame; one render per menu open; 0 `D3D11CreateDevice` calls across ten
    embedded-only menu sessions after the first (`G10`); exact WARP parity for every material including `Solid` at 100%,
    150% and 200%, harness gallery captures of the `ComboBox` and `Menu` tiles unchanged.
  - **Needs**: `W0.1`, `W0.4`. **Size**: L.
- [x] **W2.5 `Grid` data paths.**
  - **Why**: `CollectOrderedGroups` (`DxUi.Grid.cpp:497-574`) runs about ten times per frame (`:4091`, `:7187`, `:7453`,
    `:7492`, `:7598`, `:7612`, `:7717`, `:7728`, `:7753`, `:7764`) and once per cell in right-to-left layout
    (`:7866-7868`); `GetRowTopDip` is O(G) (`:7077-7114`) and runs twice per group (`:7393`, `:7424`): O(G²) per frame.
    `GetColumn` copies two strings `C + C·rows` times per frame (`:4155`, `:4435`). Each arrow key allocates all
    visible rows (`:5937`, `:579`) and scans them (`:6154`); a click copies the selection to compare it (`:6332`,
    `:6728`, 1.53 MiB after a 200,000-row `Ctrl+A`); `AssignInOrder` and `SetSelectedRowIds` build hash sets (`:1080`,
    `:7027`); `Shift+Click` materializes every visible id (`:6756`).
  - **Change**: fill `_cachedGroups` and a prefix array of group top offsets once per data change or group toggle (rows
    have a fixed height), so `GetRowTopDip` is a binary search and every getter reads the cache. Cache `GridColumnDesc`
    per column on data or column-layout change. Arrow keys and `Shift+Click` walk the offsets and skip collapsed groups
    in O(range); `SelectedIdFilter` replaces the sets; a selection epoch that moves only on a membership change
    replaces the copy. Column resize keeps re-creating only the resized column's visible cell layouts, never
    `SetMaxWidth` on shared layouts, within the last-paint retention contract
    ([performance and resources](../../Core/Core_PerformanceAndResources.md)). Coordinate column drag with the
    explicit-state-machines plan.
  - **Assumes**: item-specific: models signal group changes through `NotifyDataChanged` (not verified).
  - **Gate**: on `FX3`, 0 `CollectOrderedGroups` and 0 `GetColumn` calls per steady frame with 10,000 groups;
    0 DxUi-owned allocations per arrow key and per click after the 200,000-row select-all; cell layouts held never
    exceed the cells the last paint drew; exact WARP parity.
  - **Needs**: `W0.1`, `W0.4`. **Size**: L.
- [x] **W2.6 `Tree` data paths.**
  - **Why**: the default `ITreeModel::FindVisibleItemById` is O(N) and copies four strings per item
    (`DxUi.Tree.cpp:279-295`); it runs on every key through `FindFocusedVisibleIndex` (`:3035`, `:2265`), on selection
    and toggle paths (`:1139`, `:2325`), and `SetFocusedItemId` looks up twice (`:892`, `:901`).
    `BeginTreeExpansionAnimation` copies about `3N + 3N'` four-string records (`:1085`, `:3599-3602`, `:3658-3660`):
    24,576 records at 4,096 items. The collapse animation draws removed rows from those records (`:1443-1479`).
  - **Change**: a `Tree`-owned id-to-visible-index map rebuilt on data or expansion change; one lookup in
    `SetFocusedItemId`. Full records only for removed rows that intersect the viewport, ids elsewhere, built in place by
    `emplace()` and `swap` without copy or move. Coordinate the reorder drag with the explicit-state-machines plan.
  - **Assumes**: item-specific: models signal visible-set changes through `NotifyDataChanged` (not verified).
  - **Gate**: on `FX9` (10,000 rows), 0 model item copies per arrow key beyond the focused row; on `FX11`, record copies
    per expand or collapse at most the viewport's rows; collapse frames sampled with a frozen clock are WARP-identical
    to today.
  - **Needs**: `W0.4`. **Size**: M.
- [x] **W2.7 Text field paint.**
  - **Why**: multiline `TextField` has 15 uncached full-text layout sites (`DxUi.TextInput.cpp:353`, `:483`, `:585`,
    `:713`, `:729`, `:766`, `:811`, `:1521`, `:1627`, `:1958`, `:2027`, `:2088`, `:2180`, `:3215`, `:3679`): every focused paint
    builds two (`:766`, `:811`), `PageDown` five, a sub-notch wheel two before the zero-step check (`:2180-2203`). A
    single-line cache hit still clears and copies the text (`DxUi.SingleLineTextEditing.cpp:527-540`), every field is
    treated as secure (`DxUi.TextInput.cpp:3620`), and paint copies the composition state twice
    (`:1703-1704`, `DxUi.NativeTextInput.cpp:2094`) with no composition active.
  - **Change**: every multiline path uses `_cachedMultilineLayout` and its line metrics; the zero-step check runs
    first; the "Ag" fallback height is cached per font role and typography revision. A cache hit neither clears nor
    copies; secure clearing applies to masked fields only; paint reads the display text by view and copies composition
    state only while a composition is active.
  - **Gate**: on `FX1` and a 64 Ki-unit multiline field, 0 layouts per focused paint, sub-notch wheel and `PageDown`
    with unchanged text and width, and 0 DxUi-owned allocations per focused single-line paint; exact WARP parity.
  - **Needs**: `W1.5`, `W0.1`, `W0.4`. **Size**: M.
- [x] **W2.8 Format and brush caches.**
  - **Why**: above 96 format keys `TrimCaches` clears the format map and forces every visible control to re-prepare,
    every frame while the working set stays above 96 (`DxUi.WindowHost.cpp:4678-4682`, `include/DxUi/DxUi.h:6365`); the
    flag exists because some retained keys hold a raw format pointer (`include/DxUi/DxUi.h:2926`) or no format at all
    (`DxUi.Controls.cpp:2985-2987`). Brushes are keyed by exact color (`DxUi.WindowHost.cpp:2853-2893`), so each
    animated color creates one and the map clears at 256 (`:4674-4677`).
  - **Change**: stamp format and brush entries with their last-use frame and evict only entries unused in the current
    and previous frame, as `FindTextLayoutEntry` does (`DxUi.Internal.h:356`), with a format bound of 256. Every
    retained key holds its format by `com_ptr` or a format revision (audit `include/DxUi/DxUi.h:718`, `:2926`, `:5117`,
    `:5128`); then delete `_forceAllVisualPreparation`. Colors from a running transition draw through reusable brushes
    set with `SetColor`, used before the next request, as `DrawRawCenteredText` does (`DxUi.Controls.cpp:883`).
  - **Assumes**: item-specific: a brush's color is captured per draw call, so `SetColor` between draws is safe.
  - **Gate**: on a 120-key typography variant of `FX12`, 0 forced full re-preparations per frame; on `FX11` color
    transitions, 0 brushes created per frame after the first; exact WARP parity.
  - **Needs**: `W0.1`, `W0.4`. **Size**: M.
- [x] **W2.9 Pointer-move cost.**
  - **Why**: one `WM_MOUSEMOVE` hit-tests three times: cursor, hover and target (`DxUi.WindowHost.cpp:3581`, `:5833`,
    `:5868`); in an open `ComboBox` each repeats the popup layout (`W2.2`). `Label` and `Button` preparation run the
    `IsControlInTree` depth-first walk (`DxUi.WindowHost.cpp:1225-1243`) before their cheap guards
    (`DxUi.Controls.cpp:2970`, `:3191`), and `Label::Label` marks every plain label for preparation (`:2808-2811`),
    renewed on every bounds change (`:2822-2826`): `L × O(T)` visits per resize pass.
  - **Change**: `ControlHost` keeps one hit result per client point and hit revision, used by the cursor query, hover
    and dispatch; any tree, bounds or visibility change moves the revision. Delete the walk from both
    `PrepareVisualContent`s: the host traversal reaches the control from the root (`DxUi.Controls.cpp:2474-2477`); the
    O(1) revision checks stay. Plain labels are not prepared; an override or a mnemonic set later enables preparation.
  - **Gate**: on `FX14` and `FX2`, 1 hit-test per `WM_MOUSEMOVE`; on `FX10`, 0 `IsControlInTree` calls during
    preparation and 0 plain labels pending preparation after each step; exact WARP parity on `FX5`.
  - **Needs**: `W0.1`, `W0.4`. **Size**: M.
- [x] **W2.10 One way to assign a property.**
  - **Why**: about 30 setters invalidate without an unchanged-value guard, 28 counted
    (`DxUi.Controls.cpp:2911`, `:3495`, `:5186`, `:5205`, `:5223`, `:5304`, `:6051-6103`, `:6476`, `:7334`, `:7360`,
    `:7958`, `:10537`, `StackPanel` `:10660-10701`; `NumericStepper` and `ColorPicker` in
    `DxUi.EditorControls.cpp:856-1017`);
    `ProgressBar::SetValue` also refreshes UI Automation on every call (`DxUi.Controls.cpp:5197`). `DxUi.cpp` setters are
    not yet enumerated.
  - **Change**: a private `bool Control::Assign(T& field, T&& value, Affects affects)` with
    `Affects { Paint, Layout, Hit, SemanticName, SemanticValue, SemanticState }` returns `false` on an equal value and
    otherwise stores and routes: `Paint` invalidates, `Layout` calls `InvalidateMeasure`, `Hit` moves the `W2.9` hit
    revision, `Semantic*` raises the matching accessibility mutation. A PowerShell tooling test in
    `Tools/tests/Invoke-ToolingTests.ps1` requires every public `Set*` under `src/Controls` to use `Assign` or sit on a
    reviewed allow list. Coordinate the `NumericStepper` setters with the explicit-state-machines plan.
  - **Gate**: a test sets every public setter twice to the same value on `FX5`: the second set causes 0 invalidations,
    0 measure invalidations and 0 accessibility mutations; the tooling test passes.
  - **Needs**: `W2.9`, `W0.4`. **Size**: L.

## W3 — Frame clock: nothing runs unless something changes

Purpose: replace the fixed 8 ms dispatcher timer with event-driven scheduling, so an idle or blinking UI wakes only when
something is due, and pace native animation frames to the display. Exit: `G1` met on `FX1`; API revision 6 landed with
`W3.5` (`A8`); the `W3.6` no-deadlock gate passes.

- [x] **W3.1 One frame scheduler per host.**
  - **Why**: native ticks come from `SetTimer(8 ms)` (`src/Support/AnimationDispatcher.h:182, 348`), which Windows
    raises to the 10 ms `USER_TIMER_MINIMUM`; it runs while any `Tick` returns `true` (`:331-391`), so a focused caret
    keeps it running (about 640 wakes in 10 s, inferred). Each tick walks the whole tree (`Panel::Tick`,
    `DxUi.Controls.cpp:1571-1585`, from `DxUi.WindowHost.cpp:6025` and `src/Rendering/Embedded.cpp:433`); the first
    tick after idle adds a phantom 8 ms (`src/Support/AnimationDispatcher.h:431-447`).
  - **Change**: `ControlHost` keeps one schedule of `Continuous`, `Deadline(tickMs)` and `Once` requests and ticks only
    the controls holding one, not the tree. Native: one `SetCoalescableTimer` on the dispatcher window for the earliest
    deadline; `Continuous` frames come from `W3.6`. A deadline wake runs `Tick` and renders only if something
    invalidated. Hidden, minimized or `SetNativePresentationVisible(false)` hosts hold expired deadlines and fire them
    once on show. `ControlHost::ForgetControl` scrubs deadlines, hover targets, region owners and captures on detach,
    hide and popup close. The first tick after idle takes real elapsed time only. Embedded: no timer; the schedule is
    published through `W3.5`. Coordinate with [explicit state machines](../Done/ExplicitStateMachines_2026-11-10.md)
    (`AnimationDispatcher` `RunState`/`TickClockEpoch`, `DXUI-SM-03`; `ControlHost` tick mode, catalog `1.2`).
  - **Assumes**: `A3`.
  - **Gate**: `FX1` editable: wakes in 10 s ≤ 20 (`G1`); 0 wakes with nothing armed and 0 while minimized; `FX5`:
    `Tick` calls per wake equal requesting controls; detach and popup-close fuzz under ASan with 0 stale pointers.
  - **Needs**: `W0.1`, `W0.4`. **Size**: L.

- [x] **W3.2 Caret clock.**
  - **Why**: `TextField` blinks at a fixed 530 ms (`DxUi.TextInput.cpp:17`) and its `Tick` returns `true` while focused
    (`:1787-1813`); `ComboBox` the same while editable and focused (`DxUi.ComboBox.cpp:1883-1910`); `RichTextEditor` at
    500 ms (`DxUi.RichTextEditor.cpp:5505-5511`). `GetCaretBlinkTime` and `SPI_GETCARETTIMEOUT` appear nowhere in `src`,
    and `TextField`/`ComboBox` ignore reduced motion (`RichTextEditor` honors it, `:5492`).
  - **Change**: one `CaretClock` per host serving all three controls. Period from `GetCaretBlinkTime` (`INFINITE` means
    steady); blinking stops after `SPI_GETCARETTIMEOUT` with the caret left visible; steady under reduced motion; both
    re-read on `WM_SETTINGCHANGE`. Each phase flip is one `Deadline` on `W3.1`; input restarts the phase. A read-only
    field shows a steady (non-blinking) caret, because the [controls contract](../../UI/UI_ControlsAndLayout.md)
    requires the caret drawn "editable or read-only"; it schedules nothing.
  - **Gate**: `FX1` editable at the 530 ms default: ≤ 20 wakes in 10 s; read-only: 0 wakes and caret present in every
    frame; 0 wakes after the caret timeout; harness gallery capture of focused read-only and editable `TextField`.
  - **Needs**: `W3.1`. **Size**: M.

- [x] **W3.3 Tooltip deadlines.**
  - **Why**: `TooltipLayer::Tick` returns `true` on every tick while a show is pending and while shown
    (`DxUi.Controls.cpp:12156-12158, 12183-12186`); the show delay is `SPI_GETMOUSEHOVERTIME` clamped to 100–2,500 ms
    (`DxUi.WindowHost.cpp:499-507`) and the hide 5,000 ms (`DxUi.Controls.cpp:12167`): about 345 ticks per tooltip at
    the 400 ms system default.
  - **Change**: show and hide become `Deadline` requests on `W3.1`, armed on entry to and cancelled on exit from the
    waiting modes of `TooltipLayer::Mode`; `Tick` returns `false` while only waiting. The machine itself (`Hidden`,
    `ShowScheduled`, `VisiblePassive`, `VisibleHideScheduled`, …) is owned by
    [explicit state machines](../Done/ExplicitStateMachines_2026-11-10.md) (catalog `1.13`); coordinate with it, do not redefine
    it. The hover time is read once and refreshed on `WM_SETTINGCHANGE`.
  - **Gate**: `FX14`: wakes from the tooltip ≤ 2 per show (one show, one hide); 0 `Tick` calls between deadlines.
  - **Needs**: `W3.1`, `W1.6`. **Size**: S.

- [x] **W3.4 Unseen motion.**
  - **Why**: `Panel::Tick` tests only `IsVisible` (`DxUi.Controls.cpp:1571-1585`), so a control scrolled out of a
    viewport or on a page slid away keeps ticking; phase loops (`ProgressBar`, `DxUi.Controls.cpp:5418-5445`) request
    frames for as long as they exist.
  - **Change**: the host marks a control *seen* when it and its host are visible and its bounds meet a viewport clip. A
    transition that starts and ends while unseen lands at its target with one invalidation and no ticks. Loops suspend
    while unseen and resume in phase, because phase is computed from the clock, not accumulated. Unselected `TabControl`
    and `PageHost` pages and collapsed `Tree` branches schedule 0 ticks and get one catch-up update on re-show.
  - **Gate**: `FX11` with an indeterminate `ProgressBar` on the page slid out: 0 ticks from it after the slide settles;
    `FX9` `Tree` with collapsed branches: 0 ticks from collapsed rows; `W0.5` oracle 0 differences on re-show.
  - **Needs**: `W3.1`, `W0.5`. **Size**: M.

- [x] **W3.5 Embedded animation request (API 6).**
  - **Why**: `EmbeddedHost::NeedsAnimation()`/`AdvanceAnimation()` (`include/DxUi/Embedded.h:144-148`) is a boolean, so
    an application must advance every frame while anything is armed, including a 530 ms caret, and each advance ticks the
    whole tree (`src/Rendering/Embedded.cpp:433`).
  - **Change**: replace both with `EmbeddedAnimationRequest GetAnimationRequest() const noexcept` and
    `EmbeddedAnimationRequest AdvanceAnimation(uint64_t nowTickMs) noexcept`, where the request is
    `{ None | Continuous | Deadline, dueTickMs }` from the `W3.1` schedule. The application decides when to call; DxUi
    owns no timer or worker. The clock rules of the [embedded contract](../../Rendering/Rendering_EmbeddedD3D11.md)
    (baseline after a pause, no going back, saturation) are unchanged. Update [hosting](../../../docs/hosting.md),
    [upgrade](../../../docs/upgrade.md), samples and `Tools/ConsumerApi`. Coordinate with the embedded `WakeSchedule`
    in [explicit state machines](../Done/ExplicitStateMachines_2026-11-10.md) (catalog `1.1`).
  - **Assumes**: `A3`, `A8`.
  - **Gate**: scheduler simulation in `Embedded.Tests` on embedded `FX1`: ≤ 2 application wakes per blink period, 0 when
    idle, 0 while hidden.
  - **Needs**: `W3.1`, `W3.2`. **Size**: M.

- [x] **W3.6 Native pacing.**
  - **Why**: frames follow `WM_TIMER` (`src/Support/AnimationDispatcher.h:281-285, 429-447`), not the display;
    `FrameClock::SmoothDeltaUs` only clamps deltas above 50 ms (`src/Foundation/FrameRuntime.cpp:125-135`); the swap chain
    has no frame-latency waitable and `ResizeBuffers` passes flags 0 (`DxUi.WindowHost.cpp:4571`).
  - **Change**: create the chain with `DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT` at latency 1 and pass the same
    flag to `ResizeBuffers`, which rejects a changed flag
    ([latency article](https://learn.microsoft.com/en-us/windows/uwp/gaming/reduce-latency-with-dxgi-1-3-swap-chains)).
    While a frame is wanted, a thread-pool wait (`SetThreadpoolWait`, re-armed per frame) on that handle posts one frame
    message; DxUi starts no thread and polls nothing. Credit: set on signal, cleared by `Present`/`Present1`,
    `ResizeBuffers` or recreation; never wait while held. A tick that skips `Present` keeps its credit and arms a
    one-shot timer at the refresh period. Every native render (frame message, `WM_PAINT`, resize, first frame) waits
    first, or defers to the frame message, so it never blocks in `Present`. Animation time is the predicted present
    time from the compositor clock (`DCompositionGetFrameId`, `DCompositionGetStatistics` →
    `COMPOSITION_FRAME_STATS::targetTime`, `framePeriod`), not an averaged delta; the hitch clamp stays. Teardown
    cancels the wait and drains its callbacks before releasing the chain. Device flags stay as they are
    (`D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS` is not for general use); composition chains keep
    the mandatory `DXGI_SCALING_STRETCH`. Embedded: the application's time and scheduling, unchanged.
  - **Assumes**: `A1`, `A6`; timing policy is D-P1's ([remaining work](RemainingWork_2026-11-04.md)).
  - **Gate**: 0 pacer wakes with nothing armed (`FX1` read-only); 10 consecutive ticks skipping `Present`: 0 deadlocks,
    ≤ 1 wake per refresh period; `FX10`: 0 `ResizeBuffers` failures, 0 renders presenting without credit; `FX11` at
    60/144 Hz on hardware: animation sample time equals the frame's `targetTime` in ≥ 99% of frames (`W0.8` trace).
  - **Needs**: `W3.1`, `W0.2`, `W0.8`. **Size**: L.

- [x] **W3.7 Input latency.**
  - **Why**: every control invalidation is full-window (`InvalidateRect(_hwnd, nullptr, FALSE)`,
    `DxUi.WindowHost.cpp:1912`) and each `WM_MOUSEMOVE` is dispatched and hit-tested on arrival; input to present is
    not measured (`G8`).
  - **Change**: native pointer moves accumulate the latest position and are dispatched once at the start of the next
    frame, before `Tick`; a button, wheel or key event first flushes a pending move so ordering holds. A frame requested
    by input renders as soon as it holds a `W3.6` credit and presents at the next vertical blank, instead of waiting for
    the next animation tick. Keyboard input is not coalesced. Embedded: the application owns input pacing; nested input
    already coalesces to one wake ([embedded contract](../../Rendering/Rendering_EmbeddedD3D11.md)).
  - **Gate**: `FX3` and `FX2` on hardware with the `W0.8` trace: ≤ 1 pointer-move dispatch per frame; input to present
    within one refresh interval at p99, 60 and 144 Hz (`G8`); ordering tests: a button-down sees the latest position.
  - **Needs**: `W3.6`, `W0.8`. **Size**: M.

## W4 — Retained scene and regions: repaint only what changed

Purpose: stop running `Paint` for controls that did not change and stop repainting pixels that did not change, after a
one-week spike decides the mechanism. Exit: `G2` and `G4` met on `FX5`; `W4.5` verifier clean across the Controls and
Embedded suites; or, on a no-go, `W4.10` gates met.

Outcome of the spike: **no-go**, decided by the developer on 23 November 2026
([receipt](../../../Measurements/PerformanceAndMotion_2026-11-13/W4.0/README.md)). Replaying a recorded control cost 0.85
to 1.07 of painting it on hardware, against the required half. Not drawing an unchanged control cost 0.04 to 0.09
of painting it. So `W4.10` is the mechanism of this wave, `W4.7` and `W4.9` run on its region, and the other items
close as each one says below.

- [x] **W4.0 Spike and go/no-go.**
  - **Why**: every dirty frame paints every visible control: native clips, clears and paints the whole tree
    (`DxUi.WindowHost.cpp:5105-5137`), embedded clears and repaints the whole surface (`src/Rendering/Embedded.cpp:631,
    641`); one hover change on `FX5` costs 83 `Paint` executions and 54 allocations (`G2`, `G3`).
  - **Change**: behind a private flag, record `Label`, `Button` and `CardPanel` `Paint` into `ID2D1CommandList` during
    preparation and replay with `DrawImage`; run `FX5`. Timebox one week. **Go** if all hold: `Paint` executions per
    dirty frame equal changed controls; `W0.5` oracle 0 BGRA differences at 96, 144 and 192 DPI; on hardware, replaying
    a retained control costs at most half the CPU of painting it, against a baseline measured after `W2.1` and `W2.3`
    landed, so the spike is not credited with what retained layouts and reuse already deliver; text position identical
    after whole-pixel translation. **No-go** otherwise: `W4.1`–`W4.9` close unbuilt and `W4.10` runs; `W0.7` decides
    whether `W10.4` comes forward.
  - **Assumes**: `A2`, `A4`, `A6`.
  - **Gate**: the go criteria above, recorded in a receipt under `Measurements/PerformanceAndMotion_2026-11-13/`.
  - **Needs**: `W0.2`, `W0.5`, `W0.7`, `W2.1`, `W2.3`. **Size**: M.

- [ ] **W4.1 Retention mechanism.**
  - **Closed unbuilt**: `W4.0` was a no-go (23 November 2026), so no control drawing is retained as a command list.
  - **Why**: `W4.0` go; nothing today retains a control's drawing between frames.
  - **Change**: `Control` gains a private `uint32_t` paint revision advanced by `InvalidateVisual()`. The host keeps a
    side table (not in `Control`, so `W9.6` sizes hold) of `{command list, ink bounds, paint revision, resource epoch}`;
    the epoch covers theme, DPI, device generation, font generation, text rendering parameters and the content revision
    of every referenced bitmap, because a command list references bitmaps rather than copying them. Ink bounds come
    from `ID2D1DeviceContext::GetImageLocalBounds`. Recording happens in preparation on a host-owned recording context;
    rendering and embedded composition only replay. Public `PaintRetention { Auto, None }`: library controls `Auto`,
    consumer-derived controls `None` until they opt in. Whole-pixel scroll translation replays without re-recording.
  - **Assumes**: `A4`, `A8`.
  - **Gate**: `FX5` one hover change: `Paint` executions ≤ 2 (`G2`), 0 allocations (`G3`), 0 layouts, effects,
    geometries or brushes created for untouched controls; `W0.5` 0 differences; retained operations and bytes reported
    in `EmbeddedStatistics`; micro-change frame CPU ≤ 1 ms at 4K (`G4`, hardware).
  - **Needs**: `W4.0` (go), `W0.3`. **Size**: L.

- [ ] **W4.2 Parts for self-painting controls.**
  - **Closed unbuilt**: `W4.0` was a no-go (23 November 2026); parts are command lists.
  - **Why**: large controls paint all their rows in one `Paint`, so one changed row re-runs the whole control.
  - **Change**: `host.PaintPart(owner, key, revision, fn)` retains one slice of a control as its own command list:
    `MenuPopup` chrome and each row, the `ComboBox` popup, `Grid` header and each visible row, `Tree` rows,
    `TabControl` headers, `StatusStrip` segments. Parts are bounded to visible rows plus one viewport of overscan and
    evicted by frame stamp.
  - **Gate**: `FX3` arrow key and `FX4` keyboard step: ≤ 2 rows re-recorded per step; `FX2` hover move: ≤ 2 popup rows;
    retained parts never exceed visible rows plus one viewport; `W0.5` 0 differences.
  - **Needs**: `W4.1`. **Size**: L.

- [ ] **W4.3 Raster promotion and retention cap.**
  - **Closed unbuilt**: `W4.0` was a no-go (23 November 2026), and the design review of `W4.10` found nothing to
    tile: no shadow or blur effect is painted inside the control tree outside the popups of `W2.4`. No tile cap is
    added to the performance contract.
  - **Why**: shadow and blur effects cost an intermediate pass on every replay. The only surface bound today is the
    single embedded surface: at most 64 MiB, with a 128 MiB replacement peak per view
    ([performance and resources](../../Core/Core_PerformanceAndResources.md)); it is not a per-view retention budget, and
    `WindowHost` has no such cap. A 16 MiB budget holds 16,777,216 / (3,840 × 4) ≈ 1,092 rows at 4K, about half a
    viewport, so tiles serve effects, not viewport strips.
  - **Change**: a retained control or part containing effect operations (shadow, blur) that stays unchanged for three
    frames is rasterized once into a host atlas tile; any change demotes it; tiles are evicted under the cap, and
    trimming happens only at preparation start. Retained bytes and tile bytes are reported in `EmbeddedStatistics`.
    The cap becomes a new bound in the performance contract, approved by the developer (surface budgets allow no
    silent growth); enforcement is shared with `W9.8`.
  - **Assumes**: `A16` (per view, effect tiles ≤ 16 MiB and retained command lists ≤ 4 MiB resident, confirmed or
    replaced by `W0.3` numbers before the contract bound is written).
  - **Gate**: `FX5` and `FX4` steady frames: 0 effects and 0 intermediate surfaces created; tile bytes ≤ cap; `W0.5`
    0 differences with effects pinned to `QUALITY`.
  - **Needs**: `W4.1`, `W0.3`. **Size**: M.

- [ ] **W4.4 Nine-slice shadows.**
  - **Closed unbuilt**: `W4.0` was a no-go (23 November 2026). Popup shadows stay with `W2.4`, and no other
    elevated surface draws a shadow today.
  - **Why**: `ComboBox` and `Menu` popups recreate both shadow passes (`CreateCommandList` plus a shadow effect each)
    on every paint (`DxUi.ComboBox.cpp:414-428`, `DxUi.Menu.cpp:778-793`).
  - **Change**: one blurred corner tile per `(corner radius, sigma, color, scale)` in a small host atlas; any rectangle
    draws its shadow as nine bitmap pieces. The effect path remains only for a rectangle smaller than twice the blur
    reach. Generalizes the per-popup-size shadows of `W2.4` to every elevated surface.
  - **Gate**: `FX2` and `FX4`: 0 effects, command lists or intermediate surfaces per steady frame; `W0.5` maximum
    channel difference within the declared effect tolerance; harness gallery capture of popup, card and dialog
    elevations at 96 and 192 DPI.
  - **Needs**: `W4.3`, `W2.4`. **Size**: M.

- [ ] **W4.5 Paranoid verifier.**
  - **Closed unbuilt**: `W4.0` was a no-go (23 November 2026); there is no retained drawing to verify. The `W0.5`
    oracle after every partial frame is the check for `W4.10`.
  - **Why**: a retained drawing goes stale if a control's `Paint` reads state that nothing invalidated; users would
    see it before tests do.
  - **Change**: in Debug and ASan Debug, every Nth frame re-record retained controls and parts and compare 64-bit
    hashes produced by streaming each command list (`ID2D1CommandList::Stream`) into a hashing `ID2D1CommandSink`. A
    mismatch fails the test with the control kind and the first differing operation. Compiled out of Release.
  - **Gate**: 0 mismatches across the Controls and Embedded suites; a seeded control that reads uninvalidated state is
    reported within N frames.
  - **Needs**: `W4.1`. **Size**: M.

- [ ] **W4.6 Region invalidation.**
  - **Closed as written**: `W4.0` was a no-go (23 November 2026). `W4.10` builds the region, with overhang each
    control declares per state in place of ink bounds read from a command list.
  - **Why**: every control invalidation is full-window (`DxUi.WindowHost.cpp:1912`); `rcPaint` is the bounding box of
    the update region ([GetUpdateRect](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getupdaterect)),
    so a region passed through `WM_PAINT` collapses two far-apart rectangles into one.
  - **Change**: `ControlHost` holds an eight-rectangle region snapped outward to device pixels. `InvalidateVisual()`
    adds the control's previous ink bounds and, after re-recording, its new ink bounds, both from the recorded command
    list, so state-dependent overhang (focus ring, elevation, glow) is included and no public overhang API is needed.
    The host invalidates the window only to get a `WM_PAINT`; `rcPaint` adds OS damage only. The region collapses to
    full above 50% coverage and on topology, theme, DPI, size or device change; `RequestInvalidate()` stays full.
    Merge and collapse thresholds are provisional until `W0.7`.
  - **Gate**: `FX1` caret flip: region area ≤ caret ink bounds + 2 px; `FX5` hover: region ≤ the changed control's old
    and new ink bounds; `W0.5` 0 differences after every partial frame.
  - **Needs**: `W4.1`, `W0.7`. **Size**: M.

- [x] **W4.7 Embedded partial preparation.**
  - **Changed by the `W4.0` no-go** (23 November 2026): stays open and runs on the region of `W4.10`. Per region
    rectangle it paints the controls that intersect it; there are no retained lists to replay, so its gate counts
    `Paint` executions where it says replays.
  - **Why**: `EmbeddedHost::Prepare` clears and repaints the whole surface for any change
    (`src/Rendering/Embedded.cpp:631, 641`), although the texture persists while its size is unchanged (`:544-574`).
  - **Change**: per region rectangle, push an aliased axis-aligned clip, clear to premultiplied `(0, 0, 0, 0)` and
    replay only the retained lists that intersect it. One persistent texture means no buffer history. `Composite` is
    unchanged: it still draws the full texture and does no heap work.
  - **Assumes**: `A3`.
  - **Gate**: embedded `FX1`: pixels written per caret flip ≤ caret ink bounds + 2 px; embedded `FX5`: replays per
    hover frame ≤ 2; `W0.5` 0 differences reading the embedded texture.
  - **Needs**: `W4.6`, `W4.8`. **Size**: M.

- [ ] **W4.8 Culling.**
  - **Closed as written**: `W4.0` was a no-go (23 November 2026). `W4.10` builds culling as a test of child bounds
    plus overhang against the paint clip.
  - **Why**: `Panel::Paint` tests only `IsVisible` and `ScrollPanel::Paint` clips but paints every child
    (`DxUi.Controls.cpp:1535-1545, 11311, 11326`); without culling a per-rectangle loop repeats a full traversal per
    rectangle.
  - **Change**: the replay loop skips lists whose ink bounds miss the current clip. Children outside a `ScrollPanel`
    viewport are neither recorded nor replayed until first visible. Lands before `W4.7` and `W4.9`.
  - **Gate**: `FX12` 10,000-control form scrolled: child replays per frame ≤ visible children + one row; `FX9`: parts
    recorded per frame ≤ visible rows + overscan; `W0.5` 0 differences.
  - **Needs**: `W4.1`. **Size**: M.

- [x] **W4.9 Native partial present and scrolling.**
  - **Changed by the `W4.0` no-go** (23 November 2026): stays open and presents the region of `W4.10`; where it names
    `W4.6` and `W4.8`, read `W4.10`.
  - **Why**: with dirty rectangles on a flip-model chain the runtime copies the previous frame's updated areas onto the
    current back buffer at present
    ([DXGI 1.2 presentation](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/dxgi-1-2-presentation-improvements)),
    so today's clip, clear and repaint path (`DxUi.WindowHost.cpp:5105-5137`, `Present1` `:5217-5221`) is correct and
    needs no history union; it simply never runs, because invalidation is full (`:1912`). A non-loss `Present1` failure
    is only logged (`:5271-5277`).
  - **Change**: render and present the `W4.6` region: clamp each rectangle to the back buffer, skip empty ones, pass
    them as dirty rectangles, and fall back to a full `Present` on any non-loss failure. Code that reads the target
    before present (`CaptureCurrentBackBuffer`, `:5189-5194`; own-surface blur under `A12`) requests a full frame. If
    `W0.10` shows band repaint holds 120 Hz, scrolling an opaque viewport with no translucent overlay across its edge
    passes `DXGI_PRESENT_PARAMETERS::pScrollRect`/`pScrollOffset` and repaints only the exposed band and overlays;
    the embedded equivalent is a copy inside DxUi's own texture during preparation (a ping-pong texture if an
    overlapping self-copy is not allowed).
  - **Gate**: native `FX1`: dirty-rectangle area per caret flip ≤ caret ink + 2 px; `W0.6` presented-image readback
    after every partial present: 0 differences on WARP and one hardware adapter in both modes; with the scroll
    rectangle, `FX9` at 120 Hz: 0 missed frames (`G6`).
  - **Changed by the developer** (30 November 2026): the scroll rectangle moves to step 3 with `W0.10`'s judged run,
    whose receipt also decides `W5.9`'s scroll layers. In step 2 this item is its first two gate clauses: the partial
    present is built without `pScrollRect`, and the third clause is judged in step 3.
  - **Needs**: `W4.6`, `W4.8`, `W0.6`, `W0.10`. **Size**: L.

- [x] **W4.10 Fallback if the spike says no.**
  - **Why**: `W4.0` no-go: replay is not cheaper than painting, or text snaps differently; the costs `G2` and `G4`
    measure remain.
  - **Change**: `ControlHost` tracks the current paint clip in DIPs; `Panel`, `ScrollPanel`, `FlexPanel` and
    `FormPanel` skip children whose bounds plus overhang miss it and skip an inner `PushAxisAlignedClip` already
    enclosed by the parent clip. Region invalidation as in `W4.6`, with overhang declared per state by each control
    (focus ring, elevation, glow, plus blur sampling reach) and unioned old and new. Raster tiles as in `W4.3` for
    effect-heavy controls only. `W4.7` and `W4.9` then run on this region.
  - **Assumes**: `A8`: the per-state overhang query is a defaulted virtual, declared with the revision-6 surface if
    `W4.0` fails before `W3.5` lands and added as a source-compatible member otherwise.
  - **Gate**: `FX5` hover: `Paint` executions ≤ 2 (`G2`); `FX12` scrolled: child paints ≤ visible children + one row;
    enclosed clips emit 0 inner `PushAxisAlignedClip`; `W0.5` 0 differences after every partial frame.
  - **Needs**: `W4.0` (no-go), `W0.5`. **Size**: L.

## W5 — Motion: better animation everywhere

Delivered in a later pull request than the other waves ([delivery](#delivery-in-pull-requests)).

Purpose: one motion system behind every interactive state change, with motion that keeps running while the UI thread is
busy in native composition mode and degrades to cooperative ticks everywhere else. Exit: `G14` met on `FX11` for every
row of the `W5.4` table; `G7` met on `FX11` and `FX9` in composition mode.

- [x] **W5.1 Animation core.**
  - **Why**: at least six hand-rolled patterns (eased snapshot restarted on retarget, `Slider`
    [DxUi.Controls.cpp](../../../src/Controls/DxUi.Controls.cpp) `:6605-6651`; constant-rate linear `:4445-4454`,
    [DxUi.Scrollbar.cpp](../../../src/Controls/DxUi.Scrollbar.cpp) `:117-142`; clamped accumulation `DxUi.Controls.cpp:4468-4508`; `Tree`
    stamps `DxUi.Tree.cpp:3507-3571`; inline `1-(1-t)^3` `DxUi.Controls.cpp:6349-6350`, `DxUi.Menu.cpp:1695-1698`; phase loop
    `DxUi.Controls.cpp:5418-5445`). A `Slider` retarget restarts the full 100 ms and resets velocity (`:6619-6641`); linear patterns
    reverse velocity instantly. Durations are constants, several in the public header (`include/DxUi/DxUi.h:2040`, `2301-2302`,
    `2709`, `2849-2850`, `5223-5224`); `tokens.json` has only `caretPhaseMs` (`Specs/DesignSystem/tokens.json:815`); `MotionPolicy` has no caller
    ([FrameRuntime.cpp](../../../src/Foundation/FrameRuntime.cpp) `:152-159`).
  - **Change**: private `MotionValue` (scalar; colors use four, `W5.2`), about 24 B, no `alignas`: `float target, x0,
    v0`; `uint64_t t0Us`; `uint16_t token`; `uint8_t mode, flags`; `static_assert(sizeof ≤ 24)`. Spring: displacement
    `x = value − target`, `ω` from the token's response, damping ratio `ζ`. Under-damped `ζ<1`, `ω_d = ω√(1−ζ²)`:
    `x(t) = e^{−ζωt}(A cos ω_d t + B sin ω_d t)`, `A = x0`, `B = (v0 + ζω x0)/ω_d`; critical `ζ=1`:
    `x(t) = (A + Bt)e^{−ωt}`, `B = v0 + ω x0`; over-damped `ζ>1`, `r_{1,2} = −ω(ζ ∓ √(ζ²−1))`:
    `x(t) = C1 e^{r1 t} + C2 e^{r2 t}`, `C1 = (v0 − r2 x0)/(r1 − r2)`, `C2 = x0 − C1`; `x'(t)` by differentiation.
    Retarget at `t`: `x0 = x(t) + oldTarget − newTarget`, `v0 = x'(t)`, `t0 = t`. Settle bound for tolerance `ε`:
    `t_s = ln((|A|+|B|)/ε)/(ζω)`; critical `t_s = 2 ln((|A| + 2|B|/(eω))/ε)/ω`; over-damped
    `t_s = ln((|C1|+|C2|)/ε)/|r1|`; at `t_s` the value lands on target and stops ticking. Timed mode: cubic-bezier
    (Newton with bisection fallback, replacing the 14-step solver `DxUi.Controls.cpp:376-401`), `steps(n, jump-start|end|none|both)`,
    repeat and reverse; a timed retarget builds a cubic Hermite segment from `(x, x')` to `(target, 0)` over the token
    duration, so every mode keeps C¹. Delay, a fixed-capacity sequence (four inline segments) and stagger
    (`index × token.staggerUs`). Time is microseconds from the host clock (`W3.6` predicted present time); tests inject
    it through `DebugSetAnimationClockForTest` (`include/DxUi/DxUi.h:6428`) natively and `AdvanceAnimation` embedded. Every value
    consults `MotionPolicy`. Tokens: a `motion` group in [tokens.json](../../DesignSystem/tokens.json) (`spring.micro`,
    `spring.control`, `spring.spatial`, `curve.page`, `curve.fade`, `curve.loop`, `curve.blink`, `stagger`) and a motion
    section in the [design-system guideline](../../DesignSystem/README.md). Coordinate with the explicit-state-machines
    `AnimationDispatcher` and with D-P1.
  - **Assumes**: `A7`, `A11`.
  - **Gate**: unit tests with the injected clock: `|Δx'| = 0` at retarget; samples at 30/60/144/240 Hz identical within
    1e-5 at shared instants; settle ≤ `t_s` + one frame; 0 ticks after settle; 0 ticks under reduced motion; 0
    allocations (`W0.1`) over `FX11`.
  - **Needs**: `W0.1`, `W0.4`, `W3.1`, `W3.6`. **Size**: M.
- [x] **W5.2 Animated assignment.**
  - **Why**: each control stores and advances its own transition state (`include/DxUi/DxUi.h:2271-2310`, `2793-2850`, `5225-5253`);
    `BlendColor` lerps straight, gamma-encoded components including alpha
    ([DxUi.Theme.cpp](../../../src/Controls/DxUi.Theme.cpp) `:198-202`), and the strongly different checked-track pair
    (`DxUi.Theme.cpp:573`) does not animate at all.
  - **Change**: `Control::AssignAnimated(field, target, token)` on `W2.10`'s `Assign`: an equal target is a no-op that
    keeps velocity; otherwise it retargets the field's `MotionValue` and routes `Affects::Paint` each frame (geometry
    moves through `W5.3`'s transform, never `Layout`). Colors interpolate premultiplied (lerp `rgb·a` and `a`, divide
    back for the brush). Pairs whose OKLab difference at the midpoint exceeds the `motion.color.perceptualThreshold`
    token interpolate in OKLab; float math, no table. The 172 static `BlendColor` derivations are untouched. Reduced
    motion lands at once. Fields that map to layer offset or opacity go to the compositor in composition mode (`W5.11`).
  - **Gate**: a test enumerates every animated color pair of the `W5.4` table in Light, Dark and High Contrast,
    measures the ΔE_OK between the sRGB-lerp midpoint and the OKLab midpoint, and requires the perceptual path for every
    pair above the threshold; transparent→opaque shows no dark fringe (exact premultiplied values); no-op assignment: 0
    invalidations; 0 allocations on `FX11`.
  - **Needs**: `W5.1`, `W2.10`. **Size**: M.
- [ ] **W5.3 Per-control transform, opacity and clip.**
  - **Why**: no control has a transform, opacity or clip property (`DxUi.h`: none), so motion of geometry needs layout or
    bespoke paint code. A control paints overlapping primitives (`DrawRoundedRect` fills then strokes the same rect,
    `DxUi.Controls.cpp:652-655`), so group opacity cannot be folded into its brushes: fills would show through borders
    and backgrounds through text.
  - **Change**: additive `Control::SetRenderTransform(D2D1_MATRIX_3X2_F)`, `SetOpacity(float)`, `SetClip` (rectangle
    or rounded rectangle), each through `AssignAnimated`. Opacity 1 draws directly, 0 skips paint, otherwise
    `PushLayer(params, nullptr)` (as `DxUi.cpp:198` already does) or the control's retained tile (`W4.3`); folding is
    allowed only for a control that declares a single-primitive paint. Rectangular clips use `PushAxisAlignedClip`.
    Transformed ink bounds feed `W4.6` region invalidation; hit testing applies the inverse transform; UI Automation
    bounding rectangles report transformed bounds.
  - **Gate**: `W0.5` oracle: opacity 0.5 on a fill+border+text control equals an offscreen-group reference exactly on
    WARP; 0 `CreateLayer` and 0 allocations per frame on `FX5` with ten animated opacities; hit test and UIA bounds under
    rotation and scale; harness gallery capture of a transformed and faded tile.
  - **Needs**: `W5.2`, `W4.6`. **Size**: M.
- [ ] **W5.4 Motion in every control.**
  - **Why**: the state changes users notice most snap: the `Toggle` knob (`DxUi.Controls.cpp:1274`), the `Checkbox`
    mark (`:4821-4825`), the checked color (`DxUi.Theme.cpp:573`), popup open and close; the rest use one of the six
    patterns of `W5.1`.
  - **Change**: every row below moves to `AssignAnimated` or a `MotionValue` with the named token; the per-control
    duration constants and `Debug…AnimationProgress` probes become token reads and one shared motion probe. There is no
    `Expander` control in the catalog today; disclosure is the `Button` chevron and the `Tree` expander, and `W5.15`
    adds the control. One PR per
    control family; each lands with its tokens, its `components/<Control>/README.md` guideline and
    [gallery](../../../docs/gallery/README.md) captures.

    | Control | State change | Today | Motion |
    | --- | --- | --- | --- |
    | `Button` | hover, focus tint | animates: constant-rate linear 140 ms, velocity reverses on retarget (`DxUi.Controls.cpp:4397-4466`, `include/DxUi/DxUi.h:2301`) | `spring.micro` |
    | `Button` | press | snaps: `Button::Tick` advances only hover, focus and disclosure (`DxUi.Controls.cpp:4199-4212`) | `spring.micro` |
    | `Button` | disclosure chevron | animates: 240 ms `PointToPoint`, accumulated time, 100 ms tick clamp (`DxUi.Controls.cpp:4468-4508`, `include/DxUi/DxUi.h:2302`) | `spring.control` |
    | `Toggle` | knob position | snaps: `checked ? right : left` (`DxUi.Controls.cpp:1274`) | `spring.control` (transform, `W5.3`) |
    | `Toggle` | knob diameter rest/hover/press | snaps by state (`DxUi.Controls.cpp:4608`) | `spring.micro` |
    | `Toggle` | track fill and border | snaps (`DxUi.Theme.cpp:573`) | `spring.control`, perceptual color (`W5.2`) |
    | `Toggle`, `Checkbox`, `RadioButton` | hover, focus tint | animates as `Button` (`DxUi.Controls.cpp:4595-4596`, `:4792-4793`, `:4896-4897`) | `spring.micro` |
    | `Checkbox` | check mark | snaps: glyph drawn when checked (`DxUi.Controls.cpp:4821-4825`) | `spring.control` (clip reveal and scale, `W5.3`) |
    | `Checkbox` | indicator fill | snaps (`DxUi.Theme.cpp:573`) | `spring.control`, perceptual color |
    | `Checkbox` | indeterminate dash | snaps (`DxUi.Controls.cpp:4812-4820`) | `spring.control` |
    | `RadioButton` | selected dot | snaps: drawn when checked (`DxUi.Controls.cpp:4920-4925`) | `spring.control` (dot diameter) |
    | `Slider` | thumb hover, press, touch halo | animates: eased from snapshot, 100 ms, restarts on retarget (`DxUi.Controls.cpp:6605-6651`, `include/DxUi/DxUi.h:2849`) | `spring.micro` |
    | `Slider` | keyboard and pointer value | animates: 167 ms, restarts on retarget (`DxUi.Controls.cpp:6619-6641`, `include/DxUi/DxUi.h:2850`) | `spring.control` |
    | `Slider` | `SetValue` | snaps by contract ([controls guide](../../../docs/controls.md)) | unchanged |
    | Scrollbar (`Grid`, `Tree`) | track and thumb hot color | animates: constant-rate 140 ms (`DxUi.Scrollbar.cpp:14`, `:117-142`) | `spring.micro` |
    | `ScrollPanel`, `Grid`, `Tree` | scroll offset | snaps per wheel event (`DxUi.Grid.cpp:5891-5898`, `DxUi.Tree.cpp:2154-2173`) | `spring.spatial` (`W5.7`) |
    | `ProgressBar` | determinate value | snaps: no transition state (`include/DxUi/DxUi.h:2525-2536`) | `spring.control` |
    | `ProgressBar` | indeterminate sweep | animates: phase loop (`DxUi.Controls.cpp:5418-5445`) | `curve.loop`; compositor in `W5.11` |
    | `ThroughputGraph` | values | animates: inline cubic ease-out 160 ms (`DxUi.Controls.cpp:6349-6350`, `include/DxUi/DxUi.h:2709`) | `spring.control` |
    | `PageIndicator` | selected dot | snaps: painted from the selected index, no `Tick` (`DxUi.Controls.cpp:5564-5584`) | `spring.spatial` |
    | `TabControl` | selected tab chrome | snaps: no `Tick`; painted from `_selectedIndex` (`DxUi.Controls.cpp:9773-9778`) | `spring.spatial` (indicator transform) |
    | `TabControl` | page change | not verified | `curve.page` cross-fade (`W5.6`) |
    | `TabControl` | tab reorder drag | not verified | `spring.spatial` glide (`W5.5`) |
    | `PageHost` | page change | animates: 250 ms fade and 24 DIP slide, up to four layers per frame (`DxUi.Controls.cpp:1819-1843`, `:1803`, `:1936`, `include/DxUi/DxUi.h:2040`) | `curve.page` (`W5.6`) |
    | `PageHost` | connected element | placeholder accent rectangle (`DxUi.Controls.cpp:1968-1980`) | `spring.spatial` (`W5.6`) |
    | `Tree` | expander chevron | animates: 240 ms, stamp-based reversal (`DxUi.Tree.cpp:3507-3571`, `include/DxUi/DxUi.h:5223`) | `spring.control` |
    | `Tree` | row slide on expand/collapse | animates: 320 ms before/after snapshots of every visible item (`DxUi.Tree.cpp:3608-3663`, `include/DxUi/DxUi.h:5224`) | `spring.spatial` (`W5.5`) |
    | `Tree` | hover and selection highlight; reorder drop | not verified | `spring.micro`; drop glide `spring.spatial` |
    | `Grid` | hover and selection highlight | not verified | `spring.micro` |
    | `Grid` | sort glyph | animates: linear 140 ms (`DxUi.Grid.cpp:695`, `:4787-4802`) | `spring.micro` |
    | `Grid` | rows after sort; column resize and reorder drop | not verified | `spring.spatial`, visible rows only (`W5.5`) |
    | `Grid` | spinner and marquee | animates: timed loops (`DxUi.Grid.cpp:31-32`) | `curve.loop` (`steps` for the spinner) |
    | `ComboBox` | popup open/close | snaps: "an open list has nothing that moves" (`DxUi.ComboBox.cpp:1887`) | `spring.spatial` offset + `curve.fade`; compositor in `W5.11` |
    | `ComboBox` | item highlight | not verified | `spring.micro` |
    | `MenuPopup` | open/close | no open animation found (not exhaustively verified) | `spring.spatial` + `curve.fade`; compositor in `W5.11` |
    | `MenuPopup` | row highlight | not verified | `spring.micro` |
    | `MenuPopup` | slider item | animates: inline cubic 160 ms (`DxUi.Menu.cpp:80`, `:1645-1705`) | `spring.control` |
    | `MenuBar` | item highlight | snaps: no `Tick` override (`include/DxUi/DxUi.h:2875-2960`) | `spring.micro` |
    | `TooltipLayer` | show/hide | snaps at the deadline (`DxUi.Controls.cpp:12152-12196`) | `curve.fade`; coordinate with the tooltip state machine |
    | `TextField` | focus border and ring | snaps: style resolved from `HasFocus()` (`DxUi.TextInput.cpp:1642`) | `spring.micro` |
    | `TextField`, `ComboBox`, `RichTextEditor` | caret | on/off phase (`DxUi.TextInput.cpp:1804`, `DxUi.ComboBox.cpp:1901`, `Specs/DesignSystem/tokens.json:815`) | `curve.blink`; clock owned by `W3.2` |
    | Focus ring (`PaintFocusRing`) | appear, disappear | animates in the `Button` family; snaps in `TextField` (`DxUi.TextInput.cpp:1642`); elsewhere not verified | `spring.micro` opacity |
    | Popups (`MenuPopup`, `ComboBox`) | elevation | not verified | cross-fade of two cached nine-slice shadows (`W4.4`) |
    | `Splitter`, `NumericStepper`, `ColorSwatch`, `TagPicker`, `ColorPicker` | hover, press, selection | not verified | `spring.micro` |

  - **Gate**: a catalog test drives each row's state change on `FX11` and requires one `MotionValue` start (shared motion
    probe); `G14` at 30/60/144/240 Hz; 0 ticks after settle and under reduced motion; a tooling test finds 0
    transition fields or `EvaluateEasing` calls outside the motion core; harness gallery captures at frozen progress 0,
    0.5 and 1 per row in Light, Dark and High Contrast.
  - **Needs**: `W5.1`, `W5.2`, `W5.3`. **Size**: L.
- [ ] **W5.5 Layout transitions.**
  - **Why**: only `Tree` animates layout change, by copying every visible `TreeItemData` (four `std::wstring` each,
    `include/DxUi/DxUi.h:868-882`) twice per expand and sorting both (`DxUi.Tree.cpp:3578-3663`): O(n) allocation, not O(viewport).
    Panels, `TabControl` reorder and `Grid` rows jump.
  - **Change**: one private before/after recorder: at layout commit it keeps `{stable id, rect}` for visible items in a
    reused buffer; after layout it starts a `spring.spatial` `MotionValue` per moved item on `W5.3`'s transform
    (inserted: fade and scale in; removed: a short-lived ghost from `W5.6`'s snapshot), with optional stagger. No layout
    runs during the glide. Adopted by `StackPanel`, `FlexPanel`, `FormPanel`, `TabControl` tab reorder, `Tree` (replacing
    its copies) and `Grid` visible rows after sort or insert.
  - **Gate**: `FX11` `Tree` expand on the 10,000-row `Tree` of `FX9`: recorder bytes proportional to visible rows, 0
    string copies, 0 allocations per animated frame, 0 `Measure`/`Arrange` calls during the glide (`W0.1`); retarget
    mid-glide keeps C¹; harness gallery capture of a mid-glide panel at frozen progress 0.5.
  - **Needs**: `W5.1`, `W5.3`, `W5.6`. **Size**: M.
- [ ] **W5.6 Connected transitions.**
  - **Why**: `PageHost` connected animation draws an accent rectangle over `LerpRect(source, target)`, not content
    (`DxUi.Controls.cpp:1968-1980`, `1839-1840`), and `PaintPage`/`PaintOverlay` call `CreateLayer` up to four times per
    transition frame (`:1802-1815`, `:1935-1948`).
  - **Change**: at transition start take one snapshot of the source subtree (bitmap tile at device scale; a retained
    command list only where `W4.0` showed text stays crisp) and of the outgoing page. The outgoing snapshot fades through
    `DrawBitmap` opacity (no layer); the incoming page uses `PushLayer(params, nullptr)` or its retained tile; the
    connected snapshot is transformed from source to target rect and cross-faded with the target's live paint.
    `PageHost` owns the snapshots, releases them at settle and counts their bytes against the `W9.8` cap. A retarget
    (`SetPage` mid-flight) starts from the current visual state and velocity.
  - **Gate**: `FX11` `PageHost` slide: 0 `CreateLayer` and 0 allocations per animated frame after the first; retarget
    mid-flight: no position jump above 0.5 device px and `|Δx'| = 0`; source destroyed mid-flight: transition completes
    from the snapshot, clean under ASan; reduced motion "reduce" is a cross-fade only, "remove" lands at once; harness
    gallery capture at frozen progress 0.5.
  - **Needs**: `W5.1`, `W5.3`, `W4.3`. **Size**: M.
- [ ] **W5.7 Scrolling feel.**
  - **Why**: wheel scrolling is immediate with no inertia; `Grid` applies a fractional delta, then `ClampScrollOffsets`
    floors the offset to a row (`DxUi.Grid.cpp:7311`), so vertical scrolling is row-quantized; `Tree` keeps a pixel
    offset but steps whole `WHEEL_DELTA` notches (`DxUi.Tree.cpp:2154-2173`). Edge fades: none verified.
  - **Change**: wheel input retargets a `spring.spatial` scroll target, accumulating notches; precision-touchpad
    fractional deltas apply pixel-exact; `Grid` scrolls by pixel (the row floor leaves the wheel and touch paths;
    keyboard navigation still brings the focused row fully into view); offsets in `double` for content above 16M px; a
    UI-thread fling for touch and pen with release velocity from a least-squares fit of the last samples and exponential
    decay; rubber-band overscroll that is invertible so a reversal has no dead travel; 16 DIP edge fades as a token.
    Wheel lines come from `W1.2`. This path serves the embedded host and every scroller outside `W5.10`.
  - **Gate**: `FX3` 60 fractional deltas move the offset by their sum within 1e-3 DIP; `FX9` 0 frames at rest after
    settle and `W0.5` parity at rest; `G6` on `FX9` at 120 Hz on hardware (`A6`); harness gallery capture of edge fades.
  - **Needs**: `W5.1`, `W1.2`, `W5.8`. **Size**: M.
- [x] **W5.8 Pointer input (API 6 for the embedded part).**
  - **Why**: `src` has zero `WM_POINTER`, `PT_TOUCH`, `IDirectManipulation`, `InteractionContext` or `WM_GESTURE`
    references, so native touch arrives as promoted mouse and pen pressure is lost; embedded dispatch
    carries only a device kind (`PointerEvent::device`).
  - **Change**: `WindowHost` handles `WM_POINTER*` for touch and pen (mouse stays on mouse messages, `A13`): contact
    identity, pen pressure and tilt, palm-rejection flags, capture per contact. `EmbeddedHost::DispatchPointer` carries
    pointer identity and kind (compile-breaking, revision 6, `A8`). Controls receive one pointer event shape in both
    hosts; `Slider`'s touch halo and the `W5.7` fling read it. Chord capture stays in `W1.1`.
  - **Gate**: a native touch drag on `FX9` handles 0 promoted mouse messages; two simultaneous contacts keep separate
    capture; pen pressure reaches the control unchanged; embedded dispatch round-trips identity and kind; UI Automation
    and keyboard behaviour unchanged (`FX6`).
  - **Needs**: `W3.5` (same API revision). **Size**: L.
- [ ] **W5.9 Compositor layers.**
  - **Why**: `WindowHost` owns a DirectComposition device with one visual whose content is the swap chain
    ([DxUi.WindowHost.cpp](../../../src/Controls/DxUi.WindowHost.cpp) `:835`, `:4465-4490`); every slide, fade or
    scroll repaints the window on the UI thread, so a busy UI thread stalls motion (`G7` today: every frame).
  - **Change**: private `Layer { content, offset, opacity, clip }`, native composition mode only (`A5`): a
    DirectComposition visual with its own surface; scroll content uses a virtual surface updated sparsely and trimmed
    to the viewport plus overscan. Promoted only while needed: `PageHost` pages and snapshots in transition, in-window
    popups and flyouts, drag ghosts, scrollers under `W5.10`. Memory per full-size layer: 1920×1080×4 = 8,294,400 B
    (7.9 MiB); 3840×2160×4 = 33,177,600 B (31.6 MiB). Layer bytes are reported in host statistics and capped (cap in
    `W9.8`; growth beyond the deterministic surface budget of
    [performance and resources](../../Core/Core_PerformanceAndResources.md) needs developer approval); at the cap the
    subtree stays in the main surface. Embedded hosts get no layers (`A3`); `W5.11` publishes descriptions instead.
  - **Assumes**: `A5`, `A3`.
  - **Gate**: `W0.5` oracle: layered output equals a full repaint on WARP; hit testing and UIA bounds match under layer
    offset; device loss rebuilds layers with 0 live objects leaked at teardown (`W0.3`); `FX5` layer memory reported.
    **Kill**: if layer memory for `FX5` exceeds 32 MiB, `W5.10` stays opt-in per scroller.
  - **Needs**: `W0.9`, `W0.10`, `W5.3`, `W9.8`. **Size**: L.
- [ ] **W5.10 Independent scrolling.**
  - **Why**: scrolling, fling and overscroll run on the UI thread (`W5.7`), so they hitch whenever it is busy.
  - **Change**: DirectManipulation viewports for `ScrollPanel`, `Grid`, `Tree` and `RichTextEditor` drive the scroll
    layer's offset on the compositor: pan, inertia, rails and overscroll continue while the UI thread is busy. The UI
    thread receives viewport updates and paints content ahead of the scroll into the virtual surface. Keyboard, wheel
    and UI Automation scrolling go through the same viewport. Composition mode only; elsewhere the `W5.7` fling.
  - **Assumes**: `A5`, `A13`.
  - **Gate**: `FX9` fling with the UI thread blocked for 500 ms: presented offset keeps advancing (`W0.8` trace); `G7`
    0 UI-thread frames after the first while panning; `G6` on hardware; touch pan without mouse promotion; UIA
    ScrollPattern and keyboard parity tests. **Kill**: without UIA and keyboard parity the scroller stays opt-in.
  - **Needs**: `W5.8`, `W5.9`, `W5.7`. **Size**: L.
- [ ] **W5.11 Compositor animations.**
  - **Why**: every animated frame today is a UI-thread tick and repaint (`AnimationDispatcher` `SetTimer`,
    `src/Support/AnimationDispatcher.h:182-184`); DirectComposition runs animations of visual properties in the
    composition engine from cubic segments ([animation](https://learn.microsoft.com/en-us/windows/win32/directcomp/animation)).
  - **Change**: for a property on a layer (offset, opacity), the `MotionValue` is sampled once into cubic segments that
    match position and velocity at each knot, refined until the error is below 0.25 device px (offset) or 1/255
    (opacity), and handed to `IDCompositionAnimation`: `PageHost` slide and fade, popup open and close, connected
    transitions (`W5.6` snapshots as layer content), indeterminate progress (repeat). The UI thread draws the first
    frame; a retarget resamples from the analytic value and velocity at the retarget time. The embedded host publishes
    layer-and-curve descriptions (texture region, property, segments, start time) that the application may animate;
    if it does not, the control falls back to the `W3.5` animation request.
  - **Gate**: `G7` on `FX11` in composition mode: 0 UI-thread frames between the first frame and settle; segment error
    within the bound against the closed form at 240 Hz sampling; retarget keeps `|Δx'| = 0`; reduced motion creates 0
    animation objects; embedded: descriptions published and the fallback ticks only while unconsumed.
  - **Needs**: `W5.1`, `W5.6`, `W5.9`, `W3.5`. **Size**: M.
- [ ] **W5.12 Materials.**
  - **Reinforced by the developer** (25 November 2026): this item is required in step 3, not optional. `W2.4` keeps the
    blur of a popup's backdrop as a bitmap, made once from the screen captured when the popup opens, so an open popup
    does not show content that changes behind it. It did not before `W2.4` either (the capture was always taken once
    and blurred again on every paint), but the kept bitmap makes that a stated rule. This item is what makes a
    backdrop follow the content: it removes the capture, and for in-window and embedded overlays it replaces `W2.4`'s
    kept bitmap by a blur of the current surface. Its gate gains two clauses. An in-window or embedded overlay shows
    content that changed behind it in the same frame that shows the change, with no picture kept from the open. A frame
    that repaints only a region under a blurred surface equals the whole frame: the result of Direct2D's blur depends
    on the paint clip (records of `W2.4` and `W4.10`), so a blur made per frame is evaluated over the same rectangle
    whatever is repainted.
  - **Why**: popup backdrops come from a GDI `BitBlt(... CAPTUREBLT)` screen capture that is then blurred
    ([DxUi.cpp](../../../src/Controls/DxUi.cpp) `:278-345`), a privacy and cost problem; `SetSystemBackdrop` applies
    `DWMWA_SYSTEMBACKDROP_TYPE` to the host HWND only (`DxUi.WindowHost.cpp:1873-1885`); `MenuPopup` windows carry a
    custom shadow margin (`DxUi.Menu.cpp:4117-4120`).
  - **Change**: popup windows set `DWMWA_SYSTEMBACKDROP_TYPE = DWMSBT_TRANSIENTWINDOW` unconditionally (`A1`,
    [DWM_SYSTEMBACKDROP_TYPE](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwm_systembackdrop_type))
    and shrink to their tight surface bounds, since the backdrop fills the whole window, so DWM supplies border and
    shadow. In-window and embedded overlays blur DxUi's own retained surface during preparation, never composition: one
    downsampled pyramid per frame shared by disjoint panes in a retained scratch bitmap; a pane that reads the target
    before present requests a full frame (`W4.9`). High Contrast uses the solid themed fill. The GDI capture is removed.
    Tokens for blur radius and tint, the material guideline and gallery captures land with it (`A11`, `A12`).
  - **Assumes**: transparency or extended-frame prerequisites for the transient backdrop are not verified; the item
    confirms them first.
  - **Gate**: 0 GDI captures (`W0.1`) on `FX2` and `FX4`; ≤ 1 pyramid build per frame across disjoint panes; 0
    rectangular backdrop halos around `MenuPopup` in the harness capture; GPU time of the pyramid recorded on WARP and
    hardware; harness gallery captures in Light, Dark and High Contrast.
  - **Needs**: `W2.4`, `W4.3`, `W4.4`. **Size**: M.
- [ ] **W5.13 Crisp geometry in motion.**
  - **Why**: `DrawRoundedRect` snaps edges to integer pixels and then strokes 1 DIP centred on that edge
    (`DxUi.Controls.cpp:554-562`, `648-656`), so a hairline spans two pixels at partial alpha at 100% (inferred), 125%,
    150% and 175%; translating text by fractional pixels each frame makes glyphs shimmer against their box.
  - **Change**: hairline width `max(1, round(1 DIP × scale))` device pixels, centred on pixel centres, in the shared
    stroke helpers; opaque fills inset by half the stroke under opaque borders. An animated translation of a
    text-bearing subtree snaps Y to whole device pixels and X within 1/64 px at rest, for the whole subtree (background
    and text together); scale and rotation are exempt. Stroke tokens and the guideline update (`A11`).
  - **Gate**: harness captures at 100, 125, 150 and 175%: every border is exactly one device pixel at full alpha on
    WARP; a slow `PageHost` slide on `FX11` keeps the text-to-box offset constant in every frame; harness gallery
    recapture of every affected tile.
  - **Needs**: `W5.3`. **Size**: M.
- [ ] **W5.14 Reduced-motion policy.**
  - **Why**: each control tests `theme.reducedMotion` (`include/DxUi/DxUi.h:901`) itself, and `MotionPolicy` has no caller
    (`src/Foundation/FrameRuntime.cpp:152-159`); the only behaviour is "remove", so a page change loses its spatial cue entirely.
  - **Change**: `MotionPolicy` becomes the single policy object read by `MotionValue`, with modes `Full`, `Reduce`
    (spatial motion becomes a `curve.fade` cross-fade; loops rest) and `Remove` (instant). `ThemePalette::reducedMotion`
    maps to `Remove`, keeping today's semantics; an application selects `Reduce` explicitly. The policy, its tokens and
    the guideline land together (`A11`).
  - **Gate**: `FX11` under `Remove`: 0 ticks; under `Reduce`: 0 non-zero transforms or offsets in any frame and ticks
    only for the fade duration; a tooling test finds 0 direct `reducedMotion` reads outside the policy; harness gallery
    capture of a `Reduce` page change at frozen progress 0.5.
  - **Needs**: `W5.1`, `W5.4`. **Size**: S.
- [ ] **W5.15 `Expander` control.**
  - **Why**: the catalog has no collapsible section. An application builds one from a `Button` with the `Disclosure`
    variant (`include/DxUi/DxUi.h:241`, `SetDisclosureExpanded` `:2211-2214`), which animates only its chevron and exposes
    ExpandCollapse; "the application updates the state, content visibility and focus"
    ([controls guide](../../../docs/controls.md)). Every product therefore re-implements the header, the content toggle,
    the focus rule and the layout, and the content appears and disappears without motion.
  - **Change**: a new catalog control `Expander`: a header row (title, optional leading icon, optional trailing
    summary) and one content child, with `SetExpanded`/`IsExpanded`, a changed callback, and the caller-acknowledged
    mode of the disclosure contract in [controls and layout](../../UI/UI_ControlsAndLayout.md). It reuses
    `DrawDisclosureChevron`. On a toggle the layout commits once to the final state; the content is revealed or hidden
    through `W5.3` clip and opacity on `spring.spatial`, and the siblings below glide through `W5.5`, so no layout
    runs during the motion. Collapsed content leaves navigation, input, ticking, painting and the UI Automation tree
    (`W3.4`). The header exposes ExpandCollapse only, named from its title; Enter and Space toggle; focus moves to the
    header when focused content collapses. As a new control it lands with its catalog and factory entry, interaction
    tests, a populated gallery tile, a `docs/controls.md` entry and a design-system guideline and preview. A group that
    keeps only one section open is not part of this item.
  - **Assumes**: `A11`; the one exception to `A14`, at the developer's request.
  - **Gate**: interaction tests for pointer, keyboard and focus, and UI Automation ExpandCollapse state and events
    through the test client; an `Expander` above ten siblings added to `FX11`: one toggle starts one motion per moved
    item, 0 `Measure`/`Arrange` calls during the glide and 0 ticks after settle (`W0.1`); collapsed content shows 0
    ticks, 0 paints and no nodes in the snapshot; reduced motion lands at once; harness gallery captures at frozen
    progress 0, 0.5 and 1 in Light, Dark and High Contrast.
  - **Needs**: `W5.1`, `W5.3`, `W5.5`, `W3.4`. **Size**: M.

## W6 — Text and layout engine

Purpose: make shaping and layout cost proportional to what changed: a width change re-wraps instead of re-shaping, a
measure runs once per key, and a layout pass visits only dirty subtrees and stops where a size did not change. Exit: the
`W6.1`–`W6.4` gates met on `FX10` and `FX12`; `W6.5` entered on its profile or recorded as not entered.

- [ ] **W6.1 Width-change reuse.**
  - **Closed unbuilt** (25 November 2026): on this Windows build DirectWrite redoes a layout's whole analysis after any
    change to its box, so `SetMaxWidth` plus metrics costs 0.98 to 1.03 of re-creating the layout
    (`Measurements/PerformanceAndMotion_2026-11-13/W6.1/`). Semantic boxes and v0 chunks are shared with the publication
    that stays observable during preparation; `Label`'s retained layout alone is eligible and gains nothing.
  - **Why**: `SameLayoutOptions` includes `widthDip` (`DxUi.RichLayoutOptions.h:15`), so v0 reuse fails on any width
    change (`DxUi.RichDocumentLayout.cpp:306-321`) and semantic geometry gets `previous == nullptr`
    (`DxUi.RichSemanticGeometry.cpp:2445-2446`): every resize step re-shapes the whole document, up to 65,536 units
    (`A9`). `Label`'s retained layout is keyed by its size and rebuilt on every width step (`DxUi.Controls.cpp:2985-2987`).
  - **Change**: split `SameShapingOptions` (every option except `widthDip`) from `SameLayoutOptions`. When only the
    width differs, keep the layout, call `IDWriteTextLayout::SetMaxWidth` and re-read its metrics. Eligible: unshared,
    fully shaped, untrimmed layouts only — `Label`'s retained layout, semantic paragraph boxes, and v0 chunks once `W7.3`
    removes their baked origin. `Grid` is excluded: its cell layouts are shared across cells by text and width
    (`DxUi.Grid.cpp:3773-3799`), often prefix-shaped (`:3855-3876`) and trimmed per width; the resized column keeps
    re-creating about R visible layouts per step, inside the retention contract.
  - **Assumes**: whether `SetMaxWidth` avoids re-shaping is not documented; the timing gate decides, and the item closes
    with its receipt if the in-place path is not faster.
  - **Gate**: `FX10` and `FX8`'s 30-step width resize, hardware (`A6`): eligible layouts created per step 0, and median
    preparation CPU per step below the re-create path by more than the `W0.2` noise floor; `W0.5` oracle equal to a
    fresh preparation at every step.
  - **Needs**: `W0.2`, `W0.5`, `W2.1`; the v0-chunk part also `W7.3`. **Size**: M.

- [x] **W6.2 Measure cache in `Control::Measure`.**
  - **Why**: measure results are cached per parent in one slot: `FlexPanel::_records`, keyed by child revision,
    constraints, typography, DPI, flow and density (`DxUi.Layout.cpp:699-710`), and `FormField::_measureCache`
    (`DxUi.Forms.cpp:274-275`); other parents measure again. A `Label` measure creates an `IDWriteTextLayout` and a heap
    `std::vector<DWRITE_LINE_METRICS>` per call (`DxUi.Layout.cpp:99`, `:266`, `:291`).
  - **Change**: one cache inside `Control::Measure` (`DxUi.Layout.cpp:181-231`) keyed by (`_measureRevision`,
    constraints, typography revision, DPI, flow, density), shared by every parent; delete `FlexPanel::_records` and
    `FormField::_measureCache`. The slot count (start at two) follows `W0.1` counts of repeated versus unique probes; its
    footprint is checked by `W9.1` probes against `G13`. Monotonic reuse ("fits unwrapped at a smaller maximum") is
    allowed only for a type declaring `MeasureDependsOnMaximum() == false` (default true). `FormField` returns
    `max(kMinimumEditorWidth, widthDip, editorMinimum)` (`DxUi.Forms.cpp:427`) and `FlexPanel` grows lines to
    `max(line.extent, mainAllocationLimit)` (`DxUi.Layout.cpp:874`); both depend on the maximum and never opt in.
  - **Gate**: `FX10` and the `FX12` 10,000-control form: `MeasureOverride` executions for controls with an unchanged
    key 0 (`W0.1` counter); each opted-in type passes a width sweep equal to an uncached measure at every step; `W0.5`
    bounds oracle clean.
  - **Needs**: `W0.1`, `W0.5`. **Size**: M.

- [x] **W6.3 Layout invalidation scopes.**
  - **Decided by the developer** (2 December 2026): the fix for text assigned during a preparation pass is not
    carried to `maintenance/api4`; it is corrected from API revision 6 on.
  - **Why**: any pending flag makes `PreparePendingPageLayout` visit every control (`DxUi.Controls.cpp:2375-2377`,
    `:2393-2529`), copying `weak_ptr`s and running two `dynamic_cast<PageHost*>` per visit (`:2428`, `:2515`).
    `InvalidateMeasure` bumps every ancestor's revision (`DxUi.cpp:1133-1154`), with no cutoff when a re-measured size is
    unchanged; `Label::SetText` always invalidates measure (`DxUi.Controls.cpp:2850`); `ApplyLayout` re-checks all
    children after each `SetBounds`, O(C²) per panel (`DxUi.Layout.cpp:1053-1059`). `Label::OnBoundsChanged` bumps
    `_typographyInputRevision` on any bounds change (`DxUi.Controls.cpp:2822-2826`), so a pure move rebuilds the layout,
    which [theme and typography](../../UI/UI_ThemeAndTypography.md) forbids ("position-only movement" does not rebuild).
  - **Change**: two bits per control, needs-layout and subtree-needs-layout; the walk prunes clean subtrees and uses a
    kind tag instead of the casts. Cutoff: a re-measured control whose desired size is unchanged under the same
    constraints is re-arranged alone and propagates nothing (`W6.2` supplies the previous size). Layout roots: a control
    with fixed width and height, or one declaring size containment, stops propagation. `ApplyLayout` re-checks once.
    `Label` bumps its typography input only when its size changed.
  - **Gate**: `FX12`: one `Label` text change with unchanged size visits ≤ its ancestor chain and runs 0 ancestor
    `ApplyLayout`; 1,000 position-only moves create 0 text layouts; `FX11` `Tree` expand creates text layouts only for
    newly shown rows; `W0.5` oracle clean.
  - **Needs**: `W0.1`, `W0.5`, `W6.2`. **Size**: M.

- [x] **W6.4 Text rendering parameters.**
  - **Why**: the native host never calls `SetTextAntialiasMode`; the embedded host forces grayscale
    (`src/Rendering/Embedded.cpp:283`). Direct2D already gives ClearType on the `HwndSwapChain` (`DXGI_ALPHA_MODE_IGNORE`)
    and grayscale on the premultiplied composition chain (`DxUi.WindowHost.cpp:4448`, `:4541`)
    ([antialias mode](https://learn.microsoft.com/en-us/windows/win32/api/d2d1/ne-d2d1-d2d1_text_antialias_mode)).
    Forcing ClearType on a premultiplied target gives unpredictable pixels
    ([alpha modes](https://learn.microsoft.com/en-us/windows/win32/direct2d/supported-pixel-formats-and-alpha-modes)).
    Whether the default honors the user's font-smoothing setting is not verified, and no per-monitor parameters are bound.
  - **Change**: keep the antialias defaults. Read `SPI_GETFONTSMOOTHING` and `SPI_GETFONTSMOOTHINGTYPE` explicitly,
    refresh on `WM_SETTINGCHANGE`, and choose grayscale on opaque targets when the user turned ClearType off. `WindowHost`
    binds `CreateMonitorRenderingParams` for its monitor, refreshed on `WM_DPICHANGED` and monitor change. An embedded
    host owns no window: an additive `EmbeddedHost` input lets the application supply the monitor; without it the host
    keeps today's parameters. Bound parameters must match the antialias mode, since a mismatch puts the target in an
    error state ([`SetTextRenderingParams`](https://learn.microsoft.com/en-us/windows/win32/api/d2d1/nf-d2d1-id2d1rendertarget-settextrenderingparams)).
  - **Gate**: `FX5` in both presentation modes and embedded, smoothing toggled ClearType/Standard/off: text draw failures
    0; `SetTextRenderingParams` calls per steady frame 0; harness gallery captures of light-on-dark and dark-on-light text
    at 96/144/192 DPI in each mode.
  - **Needs**: `W0.1`. **Size**: S.

- [ ] **W6.5 Glyph-run tier (conditional).**
  - **Decided by the developer** (2 December 2026): the item moves to step 3 and is entered there on memory grounds: a
    retained string costs about 18 KB as a layout and about 280 B as a glyph run, and `W9.4` has shown the mechanism on
    `Grid` cells. The CPU share of 15% below is no longer the only entry condition. In the developer's words: "we need
    to measure memory and cpu not only on this computer but also in WARP mode"; the item's memory and CPU figures are
    taken on the hardware adapter and on WARP. That this sentence governs this item's measurements, and not every
    measurement of the plan, is a reading.
  - **Why**: after `W2.1` every retained string still pays `DrawTextLayout`'s run walk per paint; that cost is not
    measured and may be small, since `DrawTextLayout` itself ends in per-run glyph draws.
  - **Change**: not scheduled. Entry condition: a hardware profile (`W0.7` method) after `W2.1` and `W4` attributes at
    least 15% of UI-thread frame CPU on `FX12` or `FX5` to the layout run walk below `DrawTextLayout`. If entered:
    capture glyph runs from the retained layout through a private `IDWriteTextRenderer` with the same snapping as the
    draw, and replay them with `DrawGlyphRun` and a solid brush, for single-line, untrimmed text without underline,
    inline objects, mnemonics or color glyphs; everything else keeps `DrawTextLayout`, and the layout stays for
    hit-testing and carets. Two bounded generations, as `DxUi.Internal.h:328-388`.
  - **Assumes**: the 15% entry share is proposed here.
  - **Gate**: exact WARP BGRA equal to `DrawTextLayout` across Latin, RTL, CJK, combining marks and fallback fonts at
    96/144/192 DPI; `FX12` frame CPU lower by more than the `W0.2` noise floor; otherwise closed unbuilt with the receipt.
  - **Needs**: `W0.7`, `W2.1`, `W4.0`. **Size**: M.

## W7 — Rich documents

Purpose: make the work for one keystroke in a 64 Ki-unit document proportional to the edited block: no whole-document
copies, rebuilds, uploads or re-layout of what follows the edit. Exit: `G12` met on `FX8`; the rich-document bounds
in [performance and resources](../../Core/Core_PerformanceAndResources.md) updated for the new reuse rules.

- [x] **W7.1 Block-incremental semantic projection.**
  - **Decided by the developer** (2 December 2026): the lone CR fix and the fix for a block after an empty task item
    are not carried to `maintenance/api4`. That line keeps both defects (a probe of 600 documents ends fatally on 264
    there); they are corrected from API revision 6 on.
  - **Why**: the semantic document and `SourceDisplayMap` are rebuilt from scratch per revision
    (`DxUi.RichSemanticDocument.cpp:2596-2617`, `DxUi.RichSemantic.cpp:146-212`): about 1.4–1.9 MiB written per keystroke
    at the cap. The map holds a duplicate `source_` (`include/DxUi/RichSemantic.h:68`, copied at
    `DxUi.RichSemantic.cpp:147`) and dense `sourceLeading_`/`sourceTrailing_` of 1.00 MiB; 3.875 MiB in all.
    `CloseElement` copies display text 2–3× (`DxUi.RichSemanticDocument.cpp:920`, `:940`); parse and geometry build
    identity multimaps of all old nodes (`DxUi.MarkdownSyntax.cpp:368`, `:417`; `DxUi.RichSemanticGeometry.cpp:1101`,
    `:2500`); `SemanticDisplayInput` copies every paragraph (≤ 256 KiB) before the reuse check (`:1913-1916`, `:1969`).
  - **Change**: `SemanticBuilder` takes the previous document and the edit envelope; top-level blocks outside the dirty
    range reuse their elements, display text, spans and map segments, stored block-relative and shifted by the source
    and display delta. The map becomes sparse and span-based with no `source_` copy and no per-unit vectors. Element
    names refer to display ranges instead of copies. Old-to-new node pairing comes from the block range; no
    per-keystroke identity map of all nodes. Reuse is checked before any input copy. The piece tree is unchanged.
    Constructs with document-wide effect (link reference definitions, footnote numbering, front matter) rebuild fully,
    counted.
  - **Gate**: `FX8` 100 inserts: elements built and display units written per insert ≤ those of the edited block;
    multimap nodes 0; map bytes at the cap ≤ display text plus spans; seeded edit fuzz equal to a fresh build.
  - **Decided by the developer** (30 November 2026): two shapes that exceed the bounds met on `FX8` stay stated limits
    and are not corrected in this item: a document at the editor's cap made of one-character paragraphs (the parser
    copies 69 to 71 KB per keystroke, against 24 KiB), and a keystroke in a long list (up to 222 source units copied,
    against 160). The defects that the reviews of 30 November 2026 proved are corrected and are not covered by this.
  - **Decided by the developer** (1 December 2026): a third shape at the editor's cap stays a stated limit and is not
    corrected in this item. The gate line "map bytes at the cap at most display text plus spans" compared a sum with
    itself until the corrections of that day; measured with the index, the entries and the reserved capacity counted,
    the map holds 247,256 B against 192,666 B (+28.3 %, 54,590 B), and the line is not met as worded.
  - **Needs**: `W0.1`, `W0.5`. **Size**: L.
  - Decided by the developer on 26 November 2026: "for W7.1 is more break now fix and clode": break the public
    Markdown syntax and semantic document types in API revision 6, remove the whole-document copies per keystroke, and
    close `W7.1` in this pull request.

- [x] **W7.2 Incremental parse reuse.**
  - **Why**: each parse builds a new `MarkdownSyntax` owning a full source copy (`DxUi.MarkdownSyntax.cpp:135`) with
    only lexical prefix/suffix reuse (`:392-408`) and revalidates front matter wherever the edit is (YAML `:446-449`,
    TOML `:436-439`). How much block and inline parsing is whole-document beyond that reuse is not verified.
  - **Change**: reparse from the enclosing block's cut to the next stable cut and reuse unchanged block subtrees with
    their identity, which `W7.1` pairs by block range; copy only the reparse window. Skip front-matter validation when
    the edit lies past the fence end and neither creates nor destroys the fence.
  - **Gate**: `FX8` 100 inserts: source units re-lexed per insert ≤ the enclosing block plus the next; YAML/TOML
    validations per prose insert 0; a seeded AST-equality oracle against a full parse passes, covering lazy
    continuations, link reference definitions, fences opened and closed, and front matter created and removed.
  - **Needs**: `W0.1`, `W7.1`. **Size**: M.

- [x] **W7.3 Position-independent chunks and viewport-first preparation.**
  - **Why**: v0 chunks bake their absolute vertical origin into the text through a private `U+FFFC` prefix
    (`DxUi.RichTextLayout.cpp:308-340`), so Enter re-lays every later chunk (up to 64 × 1,024 units), and the contract
    allows it ("height-changing edits may rebuild the entire suffix"). Reuse relies on bit-exact float equality with a
    whole layout (`DxUi.RichDocumentLayout.cpp:21-27`, `:502-503`). With `lineHeightMultiplier > 0` outside Source,
    chunks are skipped and one whole-document layout is built per keystroke (`:338-344`). Phases publish once at the end
    (`:547-555`).
  - **Change**: chunks and semantic boxes are laid out at origin 0; a prefix-height tree places them, and drawing and
    hit-testing add the offset. Chunks also serve the multiplier configuration. Chunks and boxes meeting the viewport and
    its overscan are prepared and published first, the rest after, within the existing per-turn work units and the 127
    chunk plus one whole-layout bound. Oracle redefined: each chunk is bit-exact with a fresh layout of that chunk at
    origin 0, and the incremental result equals a fresh preparation with the same chunking in exact WARP BGRA; line tops
    may differ from a single whole layout by at most 1/64 DIP, recorded in the contract.
  - **Gate**: `FX8`: chunks re-laid per insert ≤ 2 and per Enter (10 presses) ≤ 2; viewport published before any
    off-screen chunk; the oracle passes for fractional fonts, RTL, transformed drawing and large origins.
  - **Needs**: `W0.5`. **Size**: L.

- [x] **W7.4 Text-input sync and flatten sites.**
  - **Why**: text-input sync runs twice per character and per arrow key (`DxUi.WindowHost.cpp:2335`, `:3908`;
    `DxUi.RichTextEditor.cpp:3657` → `DxUi.TextInput.cpp:914`); each pass flattens the document and copies
    `previousState` (`DxUi.NativeTextInput.cpp:1063`, `:1076-1077`), and the overlay rebuild copies the cache again
    (`DxUi.RichTextEditor.cpp:3806-3807`): about 640 KiB copied and 5 allocations of 128 KiB per keystroke at the cap.
    Fourteen editor sites flatten too, among them Ctrl+arrow (`:5608-5609`, `:5621-5623`), Backspace twice (`:6895`, `:5665`),
    Ctrl+Backspace (`:5851-5852`), Enter (`:5920`), double-click (`:7336`), and `TryFindInSource`
    (`DxUi.RichSemantic.cpp:32`).
  - **Change**: export an immutable source snapshot plus a change range instead of a flattened string; sync once per
    input event; keep the previous state as the previous snapshot. Editor sites use bounded slice and visitor reads on
    the existing tree (word boundaries scan a window around the caret; the first line end comes from line summaries).
    Coordinate with `W1.4` (prefix and suffix `TS_TEXTCHANGE`) and `W8.5`, which owns the TSF-side copies.
  - **Gate**: `FX8` and `FX7`: bytes copied per one-character insert and per arrow key ≤ 1 KiB (`W0.1` copy counter);
    whole-document flattens on insert, arrow, Backspace, Ctrl+arrow, Ctrl+Backspace, Enter and double-click 0.
  - **Needs**: `W0.1`. **Size**: M.

- [x] **W7.5 Tables.**
  - **Why**: table measurement runs only in the Subtle presentation (`DxUi.RichSemanticGeometry.cpp:1421`, `:1426`)
    with one layout per cell (`:1561-1562`), and is not carried across edits: about R·C = 1,000 layouts per prose edit
    for 200×5, and 2·R·C − C = 1,995 per resize step (`:2445-2446`). In every presentation, each cell's reuse check
    compares the full table source (`:1986-1993`): O(cells × table length), about 44 MiB compared per keystroke for a
    200×5 table of about 44 KiB (inference).
  - **Change**: compare a table's source once per preparation and record the result on the table, not per cell. Carry
    column intrinsic widths and probe layouts across edits keyed by the table's content, typography, DPI and
    presentation; on a width change keep the width-independent probes and re-lay only final cells (`W6.1` for unshared
    ones).
  - **Gate**: `FX8` table, Subtle: layouts created per insert outside the table 0; units compared for table reuse per
    insert ≤ the table length, in Subtle and Default; probe layouts per resize step 0.
  - **Needs**: `W0.1`, `W7.1`. **Size**: M.

- [x] **W7.6 Code blocks.**
  - **Why**: `Phase::CodeNumbers` builds a `Document`, `Project()` and `PreparedLayout` per numbered line
    (`DxUi.RichSemanticGeometry.cpp:2924-2944`), up to 4,096 per geometry (`:2909`), on every edit, width or option change;
    each language badge gets its own layout (`:2849-2864`); every visible number and badge pushes a clip per paint
    (`:4073-4081`, `:4047-4049`). `PreparedLayout::TryVisibleRange` calls `HitTestTextPosition` per line from line 0
    (`DxUi.RichTextLayout.cpp:768-781`), up to 4 times per Source prepare (`DxUi.RichTextEditor.cpp:4031`, `:7557`,
    `:7579`, `:7584`); semantic visible-range queries scan all boxes (`DxUi.RichSemanticGeometry.cpp:3661`, `:3966`).
  - **Change**: one bounded two-generation cache of number layouts keyed by (number text, gutter format, reading
    direction, DPI), shared across fences and carried across edits; badge layouts keyed by language. Skip the clip when a
    layout fits its gutter. `TryVisibleRange` uses prefix sums of line heights from `PreparedLayoutAccess::LineMetrics`
    and a binary search; semantic queries use `paintBoxes`.
  - **Assumes**: `FX8` includes a numbered fenced code block of at least 2,000 lines.
  - **Gate**: `FX8`: number and badge layouts created per prose insert 0, per insert in a fence ≤ new distinct numbers;
    `HitTestTextPosition` calls per visible-range query 0.
  - **Needs**: `W0.1`, `W2.3`. **Size**: M.

- [x] **W7.7 Math and diagrams.**
  - **Why**: math font data (`GetSystemFontCollection`, `FindFamilyName`, `CreateFontFace`, MATH table copy;
    `DxUi.PreparedMath.h:604-648`) is rebuilt per geometry generation (`:2797-2800`). Each atom run gets one text layout
    (`:2855`) and one `DrawTextLayout` per paint; colored math runs `std::pow` per op per paint (`:3026-3035`), as does
    flowchart edge contrast (`DxUi.PreparedFlowchart.cpp:899`). Edges are separate `DrawLine` segments (`:910-917`), so
    dashes restart at bends and thick edges lack joins (inference). Each SVG placement creates a device context
    (`DxUi.RichSemanticGeometry.cpp:475`), and each strip re-walks the whole DOM (`:508-526`).
  - **Change**: cache `MathFontData` per font face across generations, immutable once built, dropped on a font
    collection change; keep eager parsing and one layout per atom run. Resolve math and edge contrast at preparation per
    palette key. Prepare one `ID2D1PathGeometry` per edge and draw it with `DrawGeometry`. Keep SVG strips (bounded work
    per turn, `:2801-2803`), choose their count from an element and pixel estimate, and use one device context per
    preparation.
  - **Gate**: `FX8`: math font reads per prose insert 0; `pow` per steady paint 0; `DrawLine` per edge per paint 0;
    `CreateDeviceContext` per preparation ≤ 1; harness gallery capture of dashed and 3 px flowchart edges.
  - **Needs**: `W0.1`, `W2.3`. **Size**: M.

- [x] **W7.8 Image decode.**
  - **Why**: `Decode` copies its encoded input into `owned` (`DxUi.RichImage.cpp:251-255`) although every WIC object is
    local and `CopyPixels` finishes before it returns (`:253-293`); `LoadFile` reads into its own buffer first
    (`:506-518`). With the 16 MiB encoded cap (`include/DxUi/RichImage.h:66`) the encoded peak is 32 MiB; a GIF canvas
    (`DxUi.RichImage.cpp:151`) or EXIF orientation (`:192`) adds a decoded-size buffer (up to 16 MiB). Failed sources are already not
    retried while location and binding are unchanged (`DxUi.RichImageResources.h:250`, `:327`).
  - **Change**: initialize the `IWICStream` over the caller's span (`InitializeFromMemory`) instead of copying;
    `LoadFile` moves its buffer into the decode, keeping the `FileCalls` test seam and cancellation granularity.
    Compose the GIF canvas and apply orientation in place where the frame allows.
  - **Gate**: `FX8` images and one 16 MiB encoded image: duplicate encoded buffers 0; peak tracked bytes per decode ≤
    encoded + decoded size, plus one decoded-size buffer only for a GIF canvas or orientation that cannot be done in
    place.
  - **Needs**: `W0.3`. **Size**: S.

- [x] **W7.9 Hover and hit index.**
  - **Why**: `RichTextEditor::HoveredTitle` hit-tests and then scans every semantic element for the smallest titled
    span (`DxUi.RichTextEditor.cpp:7391-7401`). Tooltip revalidation runs it twice per animation tick while a target is
    live (`DxUi.WindowHost.cpp:5901-5902`, called from `:6006` and `src/Rendering/Embedded.cpp:431`), each time after a
    recursive control-tree search (`DxUi.WindowHost.cpp:5827-5834`).
  - **Change**: at preparation, index link, footnote, image and abbreviation spans by display range in the semantic
    geometry generation; a hover does a binary search. The host keeps the last (point, modifiers, geometry generation)
    and its title and re-resolves only when one changes. Coordinate with `W3.3` and the explicit-state-machines tooltip
    machine.
  - **Gate**: `FX14` over an `FX8` link: element scans per pointer move 0; `HoveredTitle` calls per tick with an
    unchanged pointer 0; invalidations per move over plain text 0.
  - **Needs**: `W0.1`. **Size**: S.

## W8 — Accessibility and text-input cost

Purpose: UI Automation costs nothing without a client and work proportional to the change with one; IME input copies
the document at most once per lock. Exit: `G9` met; the `FX6` and `FX7` gates below met with 0 and with 1 client.

- [x] **W8.1 Client gate.**
  - **Why**: native builds run on `providerRequested || UiaClientsAreListening()` (`DxUi.Accessibility.cpp:13785-13794`);
    one `WM_GETOBJECT` latches `providerRequested` for the window's lifetime (`:6377`) and the flag is system-wide, so
    a prober makes every mutation three tree walks plus an index. Embedded: no gate; each application
    `UpdateAccessibility` after a change builds (`:14897-14932`), every frame when animated.
  - **Change**: `IRawElementProviderAdviseEvents` listener counts on the root provider, not the latch or the global
    flag, decide mutation-time builds and raising. Provider entry keeps a freshness-checked build (native
    `:1586-1587, 6378-6384`; added for embedded root queries), and without listeners `UpdateAccessibility` only records
    the revision ([contract](../../UI/UI_InputAndAccessibility.md) updated). The posted `AccessibilityFlush` stays: its
    drain is the only place a `WindowHost` raises focus, property, structure, selection and text events (`DxUi.Accessibility.cpp:14786-14856`).
  - **Assumes**: item-specific — UI Automation reports every subscription, focus-changed included, via
    `AdviseEventAdded`, and query-only clients re-enter through `WM_GETOBJECT`; checked with Narrator and Inspect first.
  - **Gate**: `FX6`, 100 mutations: `g_accessibilitySnapshotBuildCount` (`DxUi.Accessibility.cpp:1441`) +0 with no client, also after a
    released probe and with `UpdateAccessibility` every frame (`G9`); with 1 client the event sequence equals today's.
  - **Needs**: `W1.3`. **Size**: M.

- [x] **W8.2 Incremental publication.**
  - **Why**: each value step is a whole-window build (`ProgressBar::SetValue`, `Slider::PublishRangeState`,
    `DxUi.Controls.cpp:5186-5198, 6467-6474`); a `Splitter` preview builds once per `WM_MOUSEMOVE`
    (`DxUi.EditorControls.cpp:730-750`). Snapshots are `shared_ptr<const>` read by UI Automation worker threads
    (`DxUi.Accessibility.cpp:1187, 8664-8667`): a record cannot change in place, and copying the array costs a rebuild.
  - **Change**: `Control::Assign` (`W2.10`) `Semantic*` affects mark one node dirty; nodes carry generations; a new
    snapshot shares unchanged records (per-record `shared_ptr<const>` or a chunked persistent array), so a value, text
    or caret change clones one record plus the spine, and the event diff compares generations. A `Splitter` preview
    publishes nothing structural and at most one RangeValue property change per frame; one build runs on commit.
  - **Gate**: `FX6`, 1 client: 100 `Slider` steps add 0 structural builds and clone ≤ 1 record plus spine each, with
    events equal to a full rebuild's (`W0.5`); the 200 px `Splitter` drag adds 1 build and ≤ 1 property event per frame.
  - **Needs**: `W8.1`, `W2.10`. **Size**: L.

- [x] **W8.3 Build cost.**
  - **Why**: for every unnamed control `FindAssociatedLabelText` walks from the root with a `dynamic_cast` per node
    (`DxUi.Accessibility.cpp:4092-4121`, fall-through `:4184`): 5×10^5 casts per build for 500 unnamed controls in
    1,000 nodes. Cast chains (`:5205-5323`) cost about 45 casts per `Label`. Each text control is copied twice per build
    (`DxUi.NativeTextInput.cpp:2094`, `DxUi.Accessibility.cpp:2408-2410`), up to 128 KiB each. The record is about
    936 B by hand count, 7 strings and 12 vectors (`:692-798`), and a scroll moves every descendant's bounds.
  - **Change**: a label index built in the existing count pass (`:1456`); a private `GetAccessibilityKind()` tag in
    place of the cast chains; records borrow the shared immutable text (`W8.5`); a hot core record plus typed grid,
    tree, text and range side tables; container-relative bounds with a scroll-scope table.
  - **Gate**: `FX12` 10,000-control form, 1 client: 0 label-lookup walks, 0 `dynamic_cast` and 0 full-text copies per
    build (counted); `FX3` 100 wheel notches, 1 client: 0 structural builds, records touched ≤ scroll scopes.
  - **Needs**: `W8.2`, `W8.5`, `W9.1`. **Size**: L.

- [x] **W8.4 Text provider.**
  - **Why**: `AccessibilityTextRangeProvider::ResolveText` returns the text by value at 16 call sites
    (`DxUi.Accessibility.cpp:8332-8349`), 128 KiB per COM call at 64 Ki units. `GetEnclosingTextRangeWordSpan` steps from
    0 (`:4604-4630`): a word-by-word read is quadratic (≈ 3.3×10^8 unit visits for 10,000 words, inference).
    `RaiseWindowHostTextInputAutomationEvent` copies the whole text-input state per caret move to read `caretIndex`,
    before any client check, for every user (`:13616-13662`).
  - **Change**: `ResolveText` returns a `std::wstring_view` pinned by the captured `shared_ptr<const
    AccessibilitySnapshot>`, also carried by off-thread line requests (`:6781, 7339, 7501`); the word span uses
    `FindPreviousWordBoundary` and `FindNextWordBoundary`; the event checks interest first and reads `caretIndex` alone.
  - **Gate**: `FX6` word walk, 64 Ki units: 0 full-document copies per call, units visited ≤ 2 × document length;
    `FX7` with 0 clients: 0 document copies from automation events.
  - **Needs**: `W8.1`. **Size**: M.

- [x] **W8.5 IME copies.**
  - **Why**: one TSF lock in a native `TextField` copies the whole document 21 times (2+2+2+2+3+1+1+1+2+2+1+2; through
    `DxUi.TextStoreACP.cpp:256-274, 457, 572, 655-707, 751, 1289, 1486, 1557, 1894`, `DxUi.NativeTextInput.cpp:1063,
    1077, 1306-1310, 2094`, `DxUi.TextInput.cpp:3161, 3170`), plus 1 per caret move and 3–5 deferred: about 2.4 MiB per
    syllable at 64 Ki units, for every IME user. An editable `ComboBox` runs `RebuildPopupItems` and
    `EnsurePopupSelectionVisible` on every preview import (`DxUi.ComboBox.cpp:2113-2115`).
  - **Change**: one immutable shared text buffer (`shared_ptr<const std::wstring>` or a rope) held by
    `NativeTextInputState`, `TextInputState`, `TextField` and `ComboBox`; reads, staging, `previousText`, `GetEndACP` and
    bounds checks share it, and only an edit allocates. `ComboBox` rebuilds popup items on committed text only. Commit
    keeps its double import and one undo step (`DxUi.TextStoreACP.cpp:936-1002`); `RichTextEditor` with `W7.4`.
  - **Gate**: `FX7` with the `W0.1` counting allocator hook: ≤ 1 document-sized allocation per lock in `TextField` and
    `RichTextEditor`; `FX2` typed through an IME: 0 popup rebuilds before commit.
  - **Needs**: `W0.1`, `W1.4`. **Size**: L.

- [x] **W8.6 Grapheme stepping.**
  - **Why**: off the ASCII fast path `StepToNextTextElement` segments from 0 (`DxUi.SingleLineTextEditing.cpp:81-95`)
    and `SnapCaretIndexToTextElementBoundary` always does (`:117-144`), so each non-ASCII arrow key and each UI
    Automation character expansion (`DxUi.Accessibility.cpp:4598`) is O(caret offset).
  - **Change**: search backward to the nearest position where UAX #29 always breaks, then segment forward: O(cluster
    span), unbounded only for regional-indicator runs and ZWJ sequences. The ASCII fast path stays.
  - **Gate**: `FX7`'s 64 Ki-unit `TextField` filled with CJK and emoji, 200 arrow keys, and the `FX6` character walk:
    ≤ 64 code units visited per step at any caret offset (counter); boundaries identical on the grapheme corpus.
  - **Needs**: nothing. **Size**: S.

## W9 — Memory

Purpose: budgets that are measured and enforced, aimed at the largest lines first: swap chain and video memory (up to
63.28 MiB per 4K window), text history (up to 16 MiB per field), `Grid` cell layouts (6–15 MB), free-but-committed heap
(5–15 MB), accessibility snapshots (1–2 MB per 1,000 controls), control objects (≈ 21 KB in ComplexUi). Class sizes
are hand counts until the `W9.1` probes exist. Exit: `G13` met.

- [x] **W9.1 Size probes and budgets.**
  - **Why**: no class size is recorded; hand counts: `Control` ≈ 296 B, `Label` ≈ 448 B, `Button` ≈ 816 B, `Toggle`
    ≈ 904 B, `Checkbox` ≈ 912 B, `RadioButton` ≈ 864 B, `ThroughputGraphSample` 408 B,
    `AccessibilityControlNavigationSnapshot` ≈ 936 B. ComplexUi records allocation counts but no live bytes, cache bytes
    or video memory, and same-binary private-bytes drift is 315,392 B, so changes below 0.3 MB are invisible.
  - **Change**: `static_assert(sizeof(T) <= N)` probes for those types at their measured values; live tracked C++ bytes
    after build and warm-up from the counting `operator new`; per-cache resident bytes and entries in
    `EmbeddedStatistics`; each `G13` line an asserted budget on its fixture, private bytes and working set advisory
    paired bands. Builds on `W0.3`.
  - **Gate**: `FX5` and `FX13` receipts report every `G13` line as a counter; probes compile in x64 and ARM64 Release.
  - **Needs**: `W0.3`. **Size**: M.

- [x] **W9.2 Video memory.**
  - **Why**: a `WindowHost` swap chain is 2 × 8,294,400 B at 1080p, 63.28 MiB at 4K (`DxUi.WindowHost.cpp:4439-4447`),
    kept while minimized (`IsIconic`, `:854`, only skips paint). Nothing in `src` calls `SetMaximumTextureMemory`,
    `ClearResources`, `IDXGIDevice3::Trim` or `QueryVideoMemoryInfo`. Hiding a view frees a 3,686,400 B surface while
    private bytes fall 643,072 B
    ([receipt](../../../Measurements/MenuDescriptions/2026-09-21/qualification/retention/candidate-9-raw.txt)).
  - **Change**: native hosts own their device: cap DxUi's Direct2D texture memory; on minimize resize the swap chain to
    1×1 or release it and restore with a full frame; on idle and minimize call `ClearResources` and `Trim`; read
    `QueryVideoMemoryInfo` for receipts and budget changes. The embedded host must not trim the application's device:
    an additive `GraphicsDevice` hint clears DxUi's own Direct2D device resources when the application calls it.
  - **Gate**: hardware `FX13`: minimized native window ≤ 8 MiB local video memory; hiding returns ≥ 90% of
    `surfaceBytes` on an owned device; embedded tests see 0 `Trim`, `ClearState` or `Flush` on the application's device.
  - **Restated** (30 November 2026, by the developer's decision on this item's measurement, after the decision of
    29 November 2026 to keep the device): a Direct3D 11 device that has presented keeps a floor of 8,921,088 B of local
    video memory until it is destroyed, at every window size measured. The first two clauses therefore read: hardware
    `FX13`: a minimized native window holds at most 256 KiB of local video memory above that floor (measured:
    229,376 B); a hide returns everything the window holds above that floor (measured: 9,158,656 B at 1080p, the whole
    swap chain). The third clause is unchanged. Embedded views stay recorded exceptions: the application owns their
    device.
  - **Needs**: `W9.1`, `W3.1`. **Size**: M.

- [x] **W9.3 Text history by bytes.**
  - **Why**: `TextField` and `ComboBox` cap history at 64 entries (`include/DxUi/DxUi.h:4025, 4224`), each a full-text
    `EditHistoryState` (`:3911-3917`; `DxUi.TextInput.cpp:3362-3366`, `DxUi.ComboBox.cpp:2163, 2197`): a 64 Ki-unit
    field holds up to 64 × 131,072 B = 8 MiB of undo plus 8 MiB of redo.
  - **Change**: a byte budget of ≤ 4 MiB per editor across undo and redo, mirroring the rich-document history contract
    in [performance and resources](../../Core/Core_PerformanceAndResources.md), evicting oldest first; entries store the
    replaced span and caret state, not the whole text. One undo step per IME commit is kept.
  - **Gate**: `FX7` `TextField` and an `FX2` editable `ComboBox` at 64 Ki units, 128 edits: tracked history ≤ 4 MiB;
    undo then redo restores identical text, caret and selection at every step.
  - **Needs**: `W9.1`. **Size**: M.

- [x] **W9.4 `Grid` cell footprint.**
  - **Decided by the developer** (26 November 2026): build it as restated below. Exact pixel parity with the current
    drawing is not mandatory if the memory and performance gains are real ("W9.4 parity and built it exact is not
    manadatory is gain and performance are really improve"); the differences and the gains are measured and recorded.
  - **Changed by the `W4.0` no-go** (23 November 2026): rows are not retained parts (`W4.2` is closed unbuilt), so a
    released cell layout has no recorded row to draw from. A single-line cell is drawn from glyph runs captured from
    its layout, the mechanism of `W6.5`, which this item uses on memory grounds whether or not `W6.5`'s own CPU entry
    condition is met; the layout is rebuilt on demand where hit-testing needs it. It needs that capture in place of
    `W4.2`. Proposed by the implementation; the developer may still restate it.
  - **Why**: a painting `Grid` keeps one `IDWriteTextLayout` per cell its last paint drew, about 20 KB each (accepted
    envelope in [performance and resources](../../Core/Core_PerformanceAndResources.md)): about 304 visible cells
    (6.1 MB) at 1080p, 770 (15.4 MB) at 4K. A single-line cell as a glyph run is about 280 B (20 glyphs × ~14 B).
  - **Change**: once rows are retained parts (`W4.2`), release each cell's layout after its row is recorded and keep a
    layout only where hit-testing needs it (editing, caret and selection hit-tests, overflow tooltips), rebuilt on
    demand. The last-paint retention contract still bounds what is kept; its envelope is restated.
  - **Assumes**: item-specific — the recorded command list holds its glyph runs independently of the released layout;
    confirmed by the `W9.1` counters before the release lands.
  - **Gate**: `FX9` 100,000-row `Grid` at 1080p and 4K: ≤ 1 KB resident per visible single-line cell; layouts kept
    ≤ cells needing hit-testing; bytes independent of row count; oracle 0 differences (`W0.5`).
  - **Needs**: `W4.2`, `W9.1`. **Size**: M.

- [x] **W9.5 Heap retention.**
  - **Restated** (2 December 2026, by the developer): the idle line of the gate is at most 10 MB (10,000,000 B) private
    above the device stack at 1080p, judged on the hardware adapter. Three sets of five fresh processes gave 7.10 to
    8.92 MB (30 November), 6.99 to 9.21 MB (1 December, on a busy machine) and 7.99 to 9.38 MB (2 December): 12 of 15
    under the 9,000,000 B of 30 November, the highest 9,379,840 B. The figure moves by about 2.4 MB from run to run, and
    the earlier bound lay inside that spread. On WARP the line stays recorded and not judged.
  - **Why**: the `Grid` heap walk records 10.85 MB live and 14.9 MB free-but-committed
    ([heap attribution](../../../Measurements/GridTextOverflow/2026-09-21/heap-attribution/README.md)); retention of
    5–15 MB is driven by text-layout churn on scroll. A hidden view returns a sixth of its surface bytes.
  - **Change**: remove churn at its source (`W2.1` retained layouts, `W2.8` bounded caches, `W9.4` released cell
    layouts); add the heap walk to the `W0.3` phases (build, warm-up, scroll, hide). DxUi leaves the process heap's
    policy to the application.
  - **Gate**: `FX9` 10 s and `FX3`: free-but-committed growth after warm-up ≤ 2 MB; hardware `FX13`: after hide, private
    bytes within 1 MB of pre-show; idle native window ≤ 8 MB private above process entry at 1080p (`G13`).
  - **Restated** (29 November 2026, by the developer's decision on this item's measurement): the device is kept while a
    window is hidden, as it is while one is minimized (`W9.2`). Creating the Direct3D device alone costs 54.3 to 55.8 MB
    of private bytes on the RTX 5080 and 0.92 MB on WARP, which is the adapter driver's cost and stays for as long as
    the device does. The last two clauses therefore read: hardware `FX13`: after the second hide, private bytes within
    1 MB of after the first hide; idle native window ≤ 8 MB private above its device stack at 1080p (`G13`), the device
    stack's own cost being recorded per adapter and not bounded. The first clause is unchanged.
  - **Restated** (30 November 2026, by the developer's decision on this item's measurement): the gate is judged on the
    hardware adapter, and its last clause reads: idle native window ≤ 9 MB private above its device stack at 1080p
    (`G13`); the highest of the eight runs made before that decision is 8.8 MB. Figures on WARP are recorded and not
    judged: the library allocates the same bytes on both adapters, and the heap grows only on WARP.
  - **Needs**: `W2.1`, `W9.2`, `W9.4`. **Size**: S.

- [x] **W9.6 Control footprint.**
  - **Part 2 closed unbuilt** (24 November 2026, on the developer's instruction to restate the budget): the allocation
    prefix is built. Its receipt gives 899 B per control on the 10,000-control form, of which `Control` alone is 304 B.
    Moving the cold fields out would save about 216 B for a control that sets none of them, cost about 220 B for one
    that sets any (the plan's 80 B was an underestimate), and still not reach 256 B. The per-control line of `G13` is
    restated to 912 B in §1.
  - **Why**: `Control` is about 296 B (hand count); its allocation request adds a 24 B header plus 15 B alignment
    slack, a 336 B block, and calls `HeapSize` every time (`src/Foundation/ControlAllocation.cpp:17-22, 35-45`). The
    whole struct diet is ≈ 21 KB in ComplexUi and ≈ 0.23 MB in a 1,000-control form.
  - **Change**: `HeapAlloc` already returns 16-byte-aligned blocks, so the default-alignment path drops the back-pointer
    and slack, keeps a 16 B `{requested, accounted}` prefix and calls `HeapSize` only when the sink is set (`:48`);
    over-aligned `new` keeps today's header. Only if `W9.1` shows the saving is real, cold fields move to a
    null-means-default block (the `_accessibleFormProperties` pattern, `include/DxUi/DxUi.h:1847-1848`): a control that
    sets any cold field then costs about 80 B more. No public type changes; the toggles stay derived from `Button`.
  - **Gate**: `FX12` 10,000-control form: ≤ 256 B all-in per simple control by live tracked bytes (`G13`), or the
    receipt records the figure for developer advice.
  - **Needs**: `W9.1`. **Size**: M.

- [x] **W9.7 Accessibility snapshot residency.**
  - **Why**: with a client, a snapshot is about 0.9 MiB per 1,000 controls (≈ 936 B records, hand count) plus strings,
    held two or three times (current, event baseline, previous): 1–2 MB per 1,000 controls; a 64 Ki-unit text control
    adds 128–256 KiB of retained copies (`DxUi.Accessibility.cpp:2410, 2423`).
  - **Change**: generations share unchanged records (`W8.2`); records split into a hot core and typed side tables and
    borrow the shared text (`W8.3`); when the last listener leaves, the baseline and previous generations are released
    and only the current snapshot stays for worker-thread reads.
  - **Gate**: `FX12` 10,000-control form, 1 client: ≤ 512 B per non-text control record; after one value change, all
    generations ≤ 1.1 × one generation; 0 retained text copies beyond the shared buffer.
  - **Needs**: `W8.2`, `W8.3`, `W9.1`. **Size**: M.

- [ ] **W9.8 Retained-scene and layer caps.**
  - **Changed by the `W4.0` no-go** (23 November 2026): no retained operation, tile or atlas exists (`W4.3` is closed
    unbuilt) and layers arrive with `W5.9`, so nothing this item caps exists before step 3. It moves to the pull
    request that delivers `W5` ([delivery](#delivery-in-pull-requests)); `W2.4` bounds its own retained popup bitmaps
    in its gate. Proposed by the implementation; the developer may still restate it.
  - **Why**: retention (`W4`), layers (`W5.9`) and in-window blur (`A12`) add lines with no bound: one 4K layer or blur
    scratch is 33,177,600 B. The 64 MiB embedded cap bounds one surface with a 128 MiB replacement peak; it is not a
    per-view budget, and `WindowHost` has no cap.
  - **Change**: add to [performance and resources](../../Core/Core_PerformanceAndResources.md), beside the surface cap,
    a per-view cap on retained operations and on tile and atlas bytes (16 MiB) and a composition-mode layer cap
    (32 MiB on ComplexUi), the figures of `A16`; blur scratch and popup backdrops count against them. Report each in `EmbeddedStatistics`;
    trim at preparation start only; tighten on a `W9.2` budget change.
  - **Gate**: `FX5`, `FX9`, `FX12` at 4K: tile bytes ≤ 16 MiB per view, `FX5` layer bytes ≤ 32 MiB, embedded
    replacement peak ≤ 128 MiB; 0 trims outside preparation start.
  - **Needs**: `W4.3`, `W5.9`, `W9.1`. **Size**: M.

## W10 — Scale, and the conditional GPU backend

Delivered in a later pull request than the other waves ([delivery](#delivery-in-pull-requests)).

Purpose: the same budgets at a thousand times the data, and a hardware-receipt decision on a DxUi-owned GPU backend.
Exit: `G15` met; `W10.4` either meets its go criterion or is closed unbuilt.

- [ ] **W10.1 One virtualizer.**
  - **Why**: `Grid`, `Tree`, menu and `ComboBox` popups each keep their own row arithmetic (`W2.2`, `W2.5`, `W2.6`);
    `G15` asks for 1,000,000 rows with memory independent of row count, measured today at 1,000 rows only.
  - **Change**: one private primitive for all four and future lists: a prefix-sum height tree with sparse custom
    extents, recycled row parts (`W4.2`), overscan, and scroll anchoring when content above the viewport changes.
    Wheel and flick deltas resolve to a position before any row is instantiated. Coordinate `Grid` column drag with
    the explicit-state-machines plan.
  - **Gate**: `FX9` 1,000,000-row `Grid`: `G2` and `G3` on a hover change; resident bytes within 1% of the 100,000-row
    run; `G6` 0 missed frames on hardware; `FX4` menu and `FX9` `Tree` run on the same primitive.
  - **Needs**: `W2.5`, `W2.6`, `W4.2`, `W4.8`. **Size**: L.

- [x] **W10.2 Borrowed scheduler.**
  - **Decided by the developer** (6 December 2026), after the independent review of the first implementation. (1) The
    first slice of a request, the cooperative budget of 4,096 work units, runs on the owner thread as it does without
    a scheduler, and only the work left after it goes to the scheduler: a one-character edit otherwise waits for two
    round trips through the application's pool before it shows, and the whole view withholds its frame and its pointer
    input meanwhile. The `FX8` clause "0 decode and parse calls on the owner thread" is read as "0 parse calls on the
    owner thread after the first slice of a request". (2) The item is accepted with the Markdown parse and the
    semantic build on the scheduler. Text preparation (DirectWrite layout and geometry) stays on the owner thread:
    moving it needs a split of the rich text layout code and is not part of this item. Image decode is the
    application's work (`TakePendingImageRequests`, `CompleteImageRequest`) and the library decodes nothing, so the
    decode clause does not apply. `G12` is measured with this limit.
  - **Why**: decode, Markdown parse and text preparation run on the owner thread in cooperative slices, and DxUi owns no
    worker (`A10`), so large documents spend UI-thread time on every edit (`G12`).
  - **Change**: additive `IWorkScheduler`, supplied by the application exactly as the device is, in both hosts; the
    default stays cooperative owner-thread slicing. When supplied, image decode, Markdown parse and text preparation run
    on it as CPU-only jobs with generation-token cancellation, and immutable results publish at the next preparation
    start; device work stays on the owner thread. The boundary in
    [performance and resources](../../Core/Core_PerformanceAndResources.md) becomes "owns no worker; may borrow an
    application-supplied scheduler".
  - **Gate**: `FX8` with a test scheduler: 0 decode and parse calls on the owner thread; oracle 0 differences against
    cooperative mode (`W0.5`); 0 threads created by DxUi.
  - **Needs**: `W0.5`, `W7.2`, `W7.8`. **Size**: L.

- [ ] **W10.3 Asynchronous models.**
  - **Why**: `IGridModel` and `ITreeModel` (`include/DxUi/DxUi.h:1396, 1440`) answer synchronously, so a model backed by
    I/O or a remote source stalls the owner thread inside paint.
  - **Change**: an additive optional interface lets a model answer "not yet" for a range; the control draws themed
    placeholders and re-requests when the model signals arrival on the owner thread. `IGridModel` and `ITreeModel` do
    not change. Placeholders are a design-system change (`A11`).
  - **Gate**: `FX9` with a model delaying every range: 0 owner-thread waits; ≤ 1 re-request per arrival; harness
    gallery capture of the placeholder state in light, dark and High Contrast.
  - **Needs**: `W10.1`. **Size**: M.

- [ ] **W10.4 DxUi-owned GPU backend (conditional).**
  - **Why**: `W4` removes repeated `Paint` work but not Direct2D's per-primitive CPU submission. Entry condition: after
    `W4`, the `W0.7` hardware receipt still attributes at least half of dirty-frame CPU to `d2d1` and `dwrite`;
    otherwise this item is closed unbuilt.
  - **Change**: controls keep authoring with Direct2D; a translating `ID2D1CommandSink` turns retained command lists
    into instanced D3D11 draws: signed-distance quads for rectangles, rounded rectangles, borders and shadows; text from
    a DirectWrite-rasterized atlas; images as textured quads; anything unrecognized rasterized by Direct2D into an atlas
    tile. Spike, two weeks: rectangles, rounded rectangles and Latin text on `FX5`. Prerequisite: an explicit state
    set-and-restore rule for drawing on a borrowed D3D11 context in
    [embedded rendering](../../Rendering/Rendering_EmbeddedD3D11.md), drafted before the spike.
  - **Assumes**: `A2`, `A4`.
  - **Gate**: go only with ≥ 3× lower hardware CPU per dirty frame on `FX5` and the antialiasing differences accepted in
    a harness gallery review of the `FX5` and `FX12` captures; exact BGRA parity is not claimed.
  - **Needs**: `W0.7`, `W4.1`, `W4.2`. **Size**: L.

## Implementation record

A ticked item has its code, deterministic tests, contract text and changelog fragment on the implementation branch.
This table lists what a ticked item still leaves open and where its implementation differs from its text. An item
with an open row is not accepted for closeout until that row closes.

| Item | Left open or different | Closes with |
| --- | --- | --- |
| `W0.1` | Two commits: the counters, helpers and matcher, then the counting wrappers and the draw-call count. The wrappers cross-check creations on the embedded 83-control fixture only: no test installs them on the native `WindowHost` path, whose shared per-thread resources outlive one test. The pacer wake counter arrives with `W3.6`. A dirty frame reports 54 allocations in Release, which the gate asserts, and 257 in Debug and ASan Debug, where debug iterators allocate; it makes 399 Direct2D draw calls. | Recorded limit; a native cross-check needs a per-test native pool |
| `W0.2` | The calibration ran on 15 November 2026 on an RTX 5080 with the High Performance scheme set by the developer. On `FX5` dirty frames the gate is met: the medians of preparation cycles (floor 0.55%), submission time (0.55%) and GPU frame time (1.24%) are judged; composition cycles (7.69%, one step of the cycle clock) and both p95 metrics are advisory with their floors. On `FX3` the first calibration timed empty frames: the adapter kept stepping past the end of the scroll, so 99.4% of the frames did nothing and the floors read 0.00%. The adapter now times only a fixture's declared steps and rebuilds the scene between passes, a run is refused unless every timed frame prepared work, and a metric is judged only if one step of its clock is at most a tenth of its margin. The `FX3` calibration was rerun the same day with the fixed adapter: preparation cycles (floor 1.85%) and submission time (1.69%) are judged; the GPU frame median (5.64% against a 5% margin), composition cycles (clock too coarse) and both p95 metrics are advisory. Retained receipts hold per-run summaries and the hash of each raw report (about 45 KB, against 2.3 MB and 71 MB with every frame). The machine idled at 8 to 11% busy during these runs, close to the 10% limit of the idle preflight. | — |
| `W0.2` | The item's idle rule, at most 10% of all processors busy, refused or rejected four hardware runs on a 32-thread machine with 28 processors idle. On 15 November 2026 the developer judged that limit too aggressive for such a machine. The runs it rejected showed that whole-machine load between 5.9% and 15.6% does not predict a timing difference, while the measuring thread's own running share does (0.997 to 1.001 when undisturbed, 0.976 to 0.978 on the passes that came out up to 7.9% off). The rule is now `interference-interim-v1`: the measuring thread's running share (median at least 0.99, 5th percentile at least 0.97), its core's sibling at most 10% busy, other work on its processor at most 5%, other processes on the measured GPU's busiest engine at most 15%, and other processes' load at most a quarter of the logical processors; automatic pinning takes a whole quiet core instead of the last hardware thread. The running-share limits rest on evidence; the sibling, own-processor and GPU limits and the quarter-of-processors cap are provisional until the load-sensitivity study runs (0, 2, 4, 8 and 12 busy processors away from the measuring core, and one arm on its sibling). The earlier rule stays selectable, and the two calibrations taken under it stay valid. | One ten-minute load-sensitivity run on the hardware adapter, then the rule's final limits |
| `W0.2` | The first load-sensitivity study (23 November 2026, quiet hardware, `FX5`) stopped at 26 of 30 sessions on a burst of desktop load, and is a partial result, not a receipt. Against the quiet runs of the same sessions: 2 busy processors elsewhere cost 1.6% and stay equivalent; 4 cost 3.2%, 8 cost 4.2% and 12 cost 5.7% to 7.4%, none equivalent; one busy thread on the measuring core's sibling costs 46% to 52%. The running share stayed at 0.991 to 0.995 at every level, so it cannot catch load elsewhere. The same day every 4K `FX12` pass was refused for a busy sibling, which was the measured process's own Direct2D and driver threads. The rule is now `interference-interim-v2`: the process keeps its other threads off the measuring core through CPU sets (no elevation), so the sibling limit stays at 10% and judges only foreign work; other work on the measuring processor may reach 10% (was 5%, provisional: nothing between 6% and 10% has been measured); the four runs of a session must see other-process load within 2 logical processors of each other. A refused preflight waits and retries, the study subtracts its own processes, and it resumes from a checkpoint. The first version of the rule and the 10% rule stay selectable. | A complete study bracketing 0 to 4 busy processors (25 sessions, about nine minutes on the hardware adapter), a before and after `FX12` smoke run for the core isolation, then the rule's final limits |
| `W0.3` | The receipt contradicts one line of `G13`: `sizeof(Label)` is 448 B in Release and a built scene tracks about 640 B per control, against a target of 256 B or less per simple control. On the hardware adapter, hiding a view frees its 3.69 MB surface while local and non-local video memory do not fall, even after a flush. `RichTextEditor` text layouts are not counted in the retained statistics. | `W9.6` recovers the per-control line or the developer restates it under `A7`; `W9.2` for the video memory |
| `W0.4` | All fourteen fixtures are built on one framework, with one definition serving receipts, hardware timing, the determinism gate and item gates, and each has a receipt. Open: every timing field says "not measured"; the pixel oracle cannot replay a fixture yet; the rows below give each fixture's limits. | The quiet measurement window for timing; an oracle adapter as a follow-up to `W0.5` |
| `W0.4` | `FX6`, `FX7` and `FX13` are built on the embedded host only: a `Splitter` drag on a window host takes real mouse capture, and the window runner neither counts C++ allocations nor stops its clock when nothing is armed. In `FX6` "one client" is the system-listener test override, with no UI Automation client thread, so counts do not depend on event timing. `FX7` composes in plain seven-letter words, and its per-lock numbers include the frame after the lock. The `FX13` cold start is a receipt without a verdict (141.5–203.0 ms on WARP, taken under load). The minimized-on-hardware variant and every timing field are declared and not run. | The quiet measurement window on hardware |
| `W0.4` | `FX6` delivers its accessibility notifications by hand at a fixed point, through a test-only seam, because the thread-pool item that normally delivers them made the owner thread's allocation count depend on its progress (118 or 120 for one step). The fixture therefore does not exercise that delivery item and raises nothing to UI Automation; the client-gate tests of `W8.1` remain the proof of delivery. | Recorded difference |
| `W0.4` | Baselines the fixtures recorded, Release on WARP. `FX6`: with a listener every mutation, `Slider` step and `Splitter` pixel is one whole build of 4 records and 3,952 B; a word step visits up to 64,536 units, 2,098,168 over 64 steps. `FX7`: per syllable 3 document-sized allocations in a `TextField` and 38 in a `RichTextEditor`. `FX13`: a focused caret wakes once per simulated second and walks 35 controls each time. | `W8.2`, `W8.4`, `W7.4` and `W3.2` in turn |
| `W0.4` | The private-byte growth first seen in `FX6` and `FX13` with flat tracked bytes (about 85 KB per composited frame) was the embedded fixture runner, which composited without ever presenting or flushing, so WARP kept each frame's queued work; the runner now flushes once per frame and the same runs stay flat, as they do on a hardware adapter and on a native host. The embedded contract now tells an application to present or flush each frame it composites. Not explained by the flush: `FX10` swept to 3840×2160 still peaks at 400 MB to 600 MB, `FX9` at 3840×2160 at about 360 MB and `FX2` at about 400 MB. A 64 Ki-unit single-line `TextField` of CJK and emoji text costs about 6 s per dirty frame on WARP, which is why `FX7` does not use that text. | `W9.5` and `W2.2` for the remaining peaks; `W2.7` and the `W6` text items for the layout cost |
| `W0.4` | `FX9` runs on the embedded host only: the window runner presents every frame, and 2,440 frames twice exceeded the suite deadline on WARP. Its 1,000,000-row, 1920×1080 and 3840×2160 variants, the 3840×2160 variants of `FX10` and `FX12`, and the 10,000-control form are receipt-only: the receipt command runs them and the determinism gate in the suites does not. `G5` and `G6` timing is not measured. | The quiet measurement window on hardware; a native presented-frame run of `FX9` with `W4.9` |
| `W0.4` | Baselines, Release on WARP. `FX9`: each wheel notch repaints the full surface with 3 paints, 317 draw calls and 125 to 130 allocations; tracked bytes are 44,776 at 100,000 rows and 45,192 at 1,000,000. `FX10`: 41 paints and 54 to 60 text layouts per sweep step; on the window host sweep steps alternate between 0 and 2 renders. `FX12`: a hover repaints all 2,001 controls; the form repaints all 10,002 on scroll; with 120 format keys requested on every paint the format cache is trimmed every frame; tracked bytes per control are about 704, 784 and 905. Sweeping `FX10` to 3840×2160 takes private bytes to about 985 MB with 94 KB tracked. | `W4.6` and `W4.8`, `W6.2` and `W6.3`, `W2.8`, `W9.6` and the `G13` decision; the memory investigation; `W3.6` for the alternating renders |
| `W0.4` | `FX4` is declared and not built. A menu session activates and focuses its root popup, takes mouse capture at four sites, is always clamped onto a visible monitor, seeds its first hover from the real cursor and blurs real screen pixels; no existing seam suppresses any of that, and the testing contract ties menu measurement to real foreground interaction. `FX4` is named by the gates of `W2.4`, `W4.2` to `W4.4`, `W5.12` and `W10.1`. | Decided by the developer on 14 November 2026: interactive runs, no non-activating menu mode. `FX4` is built into the interactive menu path; its first run and each later gate check need the developer's agreement to a time |
| `W0.4` | `FX4` runs only under the interactive lease, as a test of the `Menu` suite and through `performance-fixtures.ps1 -Fixture FX4 -Interactive`; every ordinary gate and receipt command skips it and says so. It fails with a named reason, and writes no receipt, when activation is blocked or other input reaches the menu. Its first run, on 14 November 2026 with the developer's agreement, passed the determinism gate and left foreground, focus and pointer unchanged; its popups render on the thread's shared device stack, hardware first. Baselines, Release: each menu session creates 1 Direct3D device, 1 Direct2D device, 1 composition device and 1 swap chain; an open paints the popup twice and creates 4,096 text layouts, one per row; a keyboard step repaints 12 rows with 2 shadow passes, 2 effects and 2 command lists. Retaken on 3 December 2026 on the tree that closes the second delivery, after its runner was made valid under the frame pacing of `W3.6`: a paced popup's `WM_PAINT` that finds no frame-latency credit waits for the popup's paced frame, and in Release a keyboard step is shorter than a display frame, so from the third keyboard step on most steps rendered nothing and a later step rendered their paint (the gate failed with "a keyboard step did not render the popup"; no paint was lost; Debug and ASan Debug passed by their slowness alone). The runner now takes the open popup's credit before each keyboard step, outside the step's counters (`DebugWaitForContextMenuPopupFrameCreditForTest`, a diagnostics seam a `Menu` test covers), and a run in which any step defers a paint fails as unmeasured. Figures of the retaken receipt, Release, popups on the RTX 5080: each menu session creates no Direct3D, Direct2D or composition device, and 1 swap chain and 1 device context; an open paints the popup once, creates 4,108 text layouts and runs 4 shadow passes with 4 effects and 4 command lists created; a keyboard step paints the popup once and repaints 12 rows, with no shadow pass and no effect or command list created, and 89 text layouts over the 100 steps; no step defers a paint; the run creates 13 popup chains. `ContextMenu::ShowAsync` cannot tie a popup to the application's `EmbeddedHost` today, so the scene attaches one for `W2.4` to wire. | `W2.4` (`G10`), `W4.2` to `W4.4`; each later gate check on `FX4` is another interactive run |
| `W0.4` | `FX2` and `FX3` run on the embedded host only (a `ComboBox` popup is a native window on a window host; `FX3` took 172 s there); the 200,000-row grouped `FX3` variant is receipt-only. Baselines, Release on WARP. `FX1`: an editable and a read-only caret both stay armed on every step and each tick walks the tree; the read-only field repaints. `FX2`: opening 500 items creates 9,500 text layouts and each hover move 11,000; a typed character about 265. `FX3`: a wheel notch makes 298 allocations and 4 hit tests; grouped, 35,544 at 1,000 groups and 354,144 at 10,000; select-all 16,225 and 160,225. `FX14`: 4 hit tests per pointer move; while shown, one render per move. | `W3.1` and `W3.2`, `W2.2`, `W2.5`, `W2.9`; the shown-tooltip decision recorded under `W1.6` |
| `W0.4` | Found while building the window runner, inferred from code and not reproduced in an application: the thread's animation dispatcher destroys its message window when thread-locals are destroyed, and that window procedure opens a failure scope; an application that returns from `WinMain` with the dispatcher still armed and its failure host already uninstalled would fail fast at exit. | `W3.1`, which reworks the dispatcher's subscriptions and teardown |
| `W0.4` | `FX8` runs on the embedded host only and counts one action with all of its cooperative preparation turns as one step. Its rendered variants never run the v0 chunk layout, so it has four more variants: Source mode, where chunks are laid, and rendering off with a line-height multiplier, where one whole layout replaces them, each suite-sized and full-sized. Baselines, Release on WARP, full size: a one-character insert takes 895 turns, 3,310 text layouts, 1,712 elements, about 53,860 display units, 36,864 uploaded image bytes, 3 formulas, 1 SVG, 2 diagrams and about 115,500 allocations; with the code fence in view a frame makes about 2,010 draw calls; in Source mode an Enter re-lays 62 to 64 chunks; with the multiplier every insert lays the whole document once. | `W7.1`, `W7.2`, `W2.3`, `W7.6`; `W7.3` measured on the full-size Source and multiplier variants |
| `W0.4` | `FX11` samples eleven transitions at 30, 60, 144 and 240 Hz on both hosts. Today `PageHost`, `Tree` and `Slider` animate; `Toggle`, `Checkbox` and the `ComboBox` popup snap. An animated frame makes 14 allocations, a page slide creates 4 layers per frame, a `Tree` transition 8 to 25 brushes. `PageHost` destroys the page that slid out, so the premise of `W3.4` (a page slid away keeps ticking) is not observed there. Menu popups and hover or focus transitions are not in `FX11`. | `W5.4`, `W2.8`, `W3.4`; menus with the interactive `FX4` |
| `W0.4` | Receipts taken before later runner fixes are stale in places: the `FX12` window receipt shows 2 renders per hover step where the runner now gives 1, and receipts taken before a counter was added lack it. | Every receipt is regenerated on the final commit at closeout |
| `W0.4` | The window-host determinism gate failed intermittently on unrelated fixtures. The cause was other processes on the desktop, not load and not the library: a UI Automation client's `WM_GETOBJECT` arriving in the middle of a step made the host publish its accessibility snapshot early (two builds where one coalesced build was expected), and another process's repaint of the fixture window made the host render an extra frame (creation counts exactly doubled). The window runner now answers messages sent by other threads without the host, paints only what the host itself invalidated, and pins the accessibility gate to a listening client for the run. Before: 15 of 16 Debug runs and 6 of 6 ASan runs failed with a desktop client running; after: 30 of 30 and 15 of 15 pass. Consequence for reading receipts: every window-host fixture receipt is taken with a listening UI Automation client, so its accessibility counters are those of a desktop that has one. The one failure of the gallery two-capture test did not reproduce in 40 runs; it now reports the differing rectangle, the tile and any hovered menu row when it fails (the menu popups it captures are real windows a pointer can hover). | A window-host receipt variant without a listening client, if the developer wants that figure; the gallery test's own diagnostics at its next failure |
| `W0.5` | Found in today's code, exempted by name and not fixed: in a native window `Control::SetBounds` does not refresh the UI Automation snapshot, so a client reads a moved or resized control's old bounding rectangle until something else republishes. | `W8.2` fixes it and removes the exemption |
| `W0.5` | Native partial frames are not covered: the oracle reads full native frames until it is wired to the presented-image reader of `W0.6`. Popup scenes pin the solid overlay material, because two scenes cannot share a screen capture. | The reader is wired before `W4.6` relies on it; the material exemption ends with `W5.12` |
| `W0.6` | Observed on WARP and on the NVIDIA RTX 5080, in both presentation modes: after two partial presents the presented image has 0 BGRA differences from a full render, and a back-buffer read before the present is stale outside the dirty rectangle. The integrated AMD adapter was not exercised: `ControlHost` has no adapter choice. | Recorded result; nothing to run |
| `W0.6` | Whether the `PrintWindow` capture works on a hosted runner is not verified. If it does not, the WARP case reports a skip that is not on the allow list and the hosted native run fails. | The first hosted native run of this branch, before it merges |
| `W0.8` | A real-time trace session can be started in the developer's desktop session without elevation, so the read-back of events through ETW ran and matched the in-process record. Where a session is refused, that test reports a skip that is not on the allow list; whether a hosted runner allows it is not verified. The hardware verdict on input to present (`G8`) belongs to `W3.7`. | The first hosted native run of this branch, before it merges |
| `W1.1` | Embedded dispatch has no right-button action (`PointerAction` carries the primary and middle buttons only), so the embedded chord test holds capture across primary and middle; the native test uses Left and Right as the gate says. | A right button in embedded dispatch belongs to the API revision 6 pointer shape (`W5.8`) |
| `W1.1` | Adds the public, additive virtual `Control::OnMouseMiddleUp` (default declines), because a middle release had no control-level hook. The retry's first step, "one frame", is declared as 16 ms. | Recorded addition; nothing to run |
| `W1.1` | `ScrollPanel` now forwards the middle release to its child, and no longer holds a forwarded capture for a middle press its child handled without capturing. In the embedded chord primary down, middle down, primary up, middle up, the child receives the final middle release only when it happens over that child. | Recorded limit; closing it needs `ScrollPanel` to track the middle button inside its forwarded gesture |
| `W1.2` | `Tree` still takes the Shift branch for `Ctrl+Shift+Click`, replacing the selection; the item names `Grid` only. | Recorded limit; a `Tree` change needs its own item |
| `W1.3` | An unlabelled `TextField` or `ComboBox`, editable or not, now reports an empty Name; one existing test that expected the content as Name was updated. A toggle `Button` reports Toggle and no longer Invoke. | Recorded behaviour change; acceptance with a physical screen reader stays with D-Q1 |
| `W1.4` | The Japanese IME composition check and the `NativeTextInput` suite were not run: both take focus. The display-attribute path from the edit sink to the host is proved only through its pure mapping. | `test.ps1 -Interactive`, with the developer's agreement to the time |
| `W1.4` | Three clauses publish four boundaries (the composition start, the two interior edges and the end), following the existing IMM convention; the gate text says three. | Recorded difference; nothing to run |
| `W1.4` | Adds the public, additive `TextInputScope` with `TextField::SetInputScope` and `GetInputScope`, because no field could declare a numeric or URL scope before. | Recorded addition; nothing to run |
| `W1.5` | Its gallery captures of the `StatusStrip` and multiline `TextField` tiles at 100%, 125% and 150% were taken afterwards, once the gallery harness gained a scale option, and are retained with their receipt. At 100% the item changes neither tile by more than the one level that separates every published tile from a fresh capture. | Closed |
| Gallery | Not a numbered item: the gallery harness gained a scale option, a tile filter, a theme selector, WARP rendering and a before/after pixel-parity mode, with a receipt of every tile at 100%, 125%, 150% and 200% on WARP as the reference. The published `docs/gallery` sheets were generated at an earlier commit and differ from a fresh capture by one to three levels per channel in every tile. | `gallery.ps1 -PublishDocs` at closeout |
| `W1.5` | Adds the public, additive `CaretAffinity` with `Caret` and `TryCaret` overloads; the affinity affects painting, caret reveal and the text-service caret rectangle only. The multiline text and its selection are now painted at the unsnapped width that the caret and hit-testing already used. | Recorded addition; nothing to run |
| `W1.5` | Two other word classifiers still treat every surrogate pair as a word character: whole-word find in rich documents and undo word grouping. | Recorded limit, outside the item |
| `W1.5` | Its `StatusStrip` test exposed a library defect, fixed in a commit of its own: a host that never attached and only measured text created the thread's graphics pool, which was never released and refused a later forced-WARP attachment on that thread. | Recorded fix; nothing to run |
| `W1.6` | No gallery capture was published: the gallery has no `Tree` tooltip tile and no existing tile changes. | Recorded difference; a tile with a synthetic hover would be a gallery addition |
| `W1.6` | A `Tree` row tooltip now stays where the pointer entered the row. A tooltip that is already shown still follows the pointer and repaints on each move; the gate covers the hover delay only. | Recorded behaviour; the shown case is a developer decision if `FX14` should repaint nothing while shown |
| `W8.1` | The item's assumption proved false. UI Automation advises a window's root provider only of subscriptions scoped to that window or its elements: no focus-changed handler, no subscription made at the desktop root, which is how a screen reader subscribes, and nothing at all for an embedded root. So the advise count is not used. Three independent reviews each found a path where a listening client lost an event in a lazier native gate, and that design was withdrawn. What ships is one rule: a host builds on a change only if a client has called its provider during this attachment or `UiaClientsAreListening` is true. Native hosts publish, drain and answer queries exactly as before the item; the saving is for an embedded view that no client has called, which only records its updates. `G9` is restated accordingly. A fourth independent review of the final design found no path where a listening client loses an event it received before the item; its one qualification is closed: an embedded view no longer raises events from inside a provider call, and raises the owed delta once at the next `UpdateAccessibility`. | Closed on 14 November 2026 |
| `W8.1` | Older than the item and unchanged by it: a native window that no client has requested can lose one event when another process listened and then stopped, an unheard change followed, a screen reader then starts and queries, and the value returns to its earlier state. | `W8.2`, which reworks the event baseline |
| `W8.1` | The Narrator and Inspect check was not run. Whether a client that relies only on WinEvent hooks makes `UiaClientsAreListening` true is unmeasured; the latch covers any `WM_GETOBJECT` such a client sends. An embedded view's first request after a bounds change and before the next preparation serves the snapshot built at attachment, which can be older than what the previous code served, and refuses rows it has not cached; the next accepted update repairs it and raises the delta. | Narrator, and NVDA or JAWS, on the developer's desktop |
| `W8.5` | `TextField` meets the gate: at most 1 document-sized allocation per lock, from up to 33, and an editable `ComboBox` rebuilds its popup 0 times before the commit. `RichTextEditor` is measured and not gated: 9 per lock at the commit, from 32, because its remaining copies come from flattening the document for text-input sync. The real IME check and the `NativeTextInput` suite were not run. | `W7.4` closes the `RichTextEditor` part; `test.ps1 -Interactive` with the developer's agreement |
| `W8.5` | Behaviour changed on purpose: while a composition is previewed, an editable `ComboBox` keeps its popup filter and selected index and applies them at the commit, and a preview left by focus loss or a text-services teardown is settled to the shown text. | Recorded behaviour; nothing to run |
| `W8.5` | An independent review found no blocker and four points, fixed in a follow-up. A class derived from `TextField` or `ComboBox` that overrides the text-input state is honoured on every input path: the shared buffer applies to the exact library types, or to a derived class that opts in through the additive protected `KeepsDefaultTextInputState`. A released shared buffer is zeroed through its whole capacity, and growth releases the old block through the same wipe. Text stays readable while a control is destroyed. The teardown branch where a competing text-services session refuses the restore has no automated test. | The interactive run covers the untested branch |
| `W8.6` | The UI Automation character expansion visits up to 63 of the gate's 64 code units, because it reads the same sequence three times. Runs of regional indicators, pictographs joined by ZWJ and Indic linker chains are still read back to their start, as the item says. | `W8.4` gives the expansion headroom; the unbounded runs are by design |
| `W3.1` | Done differently from the item's text. `ForgetControl` scrubs the schedule only: hover, capture and double-click observers stay with the existing stale-state pruning, which releases native capture properly, and "region owners" do not exist yet. A request that names no control, and the first tick of an embedded root, still walk the visible tree once, counted on their own, so controls the library does not own keep animating. The tooltip layer keeps its per-frame request while it waits. A deadline timer is armed one system tick (16 ms) late. A window hidden by other means than minimize or the presentation flag is noticed at its next wake, so it wakes at most once more. | `W3.3` for the tooltip; `W4.6` adds region owners |
| `W3.1` | Measured in real time on a native window on WARP: a focused editable caret wakes the thread 18 times in 10 s, all deadline wakes, none periodic; tree visits per tick are 0 on every fixture. `FX4` ran with this change on 3 December 2026 (it touches the menu slider; see `W0.4`). The thread-exit test was not seen to fail on the old code. The plan's line anchors in `W3.2` to `W3.6` still resolve but point at code this item moved or removed (`AnimationTickThunk` and `OnAnimationTick` are gone): find code by symbol. Two native-focus tests (`TestNativeIncrementalParityInteraction`, `TestNativeAccessibilityFocusCallbackReplacementStopsOriginalAction`) fail when the test executable is run directly and pass under `test.ps1` on the same build, with and without this change. | No longer open: the interactive `FX4` run (3 December 2026, `W0.4`) |
| `W3.1` | An independent review found no lifetime defect and three regressions against the previous behaviour, fixed with a test for each: a native host seen hidden at one wake stayed suspended until resized or shown; a control hidden mid-transition lost its request; an embedded host's request flag stayed set after the schedule emptied. What the fixes cost: a child host hidden only through an ancestor (a minimized top-level, a hidden parent) receives no message when it becomes visible again, so while it holds requests it checks once a second, about one wake per second; a minimized top-level host still wakes 0 times. A hidden control keeps its request without waking the host and is ticked when shown. Requests from another thread are refused. Not individually tested: the `Tree` expander, scrollbar hot transitions and the menu slider, which use the same request path. | `W3.4` for unseen controls; the next interactive run for the menu slider |
| `W8.4` | Done differently from the item's text: the caret event got no interest check, because gating it would drop an event that a client which starts listening later receives today; it reads the caret index alone instead. The clause "`FX7` with 0 clients: 0 document copies" is proven on a native window that is not activated, for a `TextField` and a `RichTextEditor`, because the embedded host never reaches that function. An independent review found that a held composition range pinned a whole snapshot on a native host; it now pins one copy of the field's text. Not asserted on a native host, where composition needs real keyboard focus: that old snapshots are released while such ranges are held. Window-thread line requests still copy live control text. Seen in passing and older than the item: after a composition preview on an embedded view, the field's published text is still the committed text. | The developer's interactive run; `W8.3` for the remaining copies; `W8.2` to confirm or fix the published text during composition |
| `W2.5` | One clause is not met literally: the first arrow key after a select-all makes 2 allocations, the two one-id buffers the selection's give-back contract requires; every later arrow and click makes 0. The item's assumption holds: a model owes `NotifyDataChanged` after it changes, one existing test did not and was corrected, and a Debug verification mode now catches a model that does not. The group prefix and column copies add about 8 B per group. | Recorded difference |
| `W2.9` | The clause "1 hit test per `WM_MOUSEMOVE`" holds on the window host through the real message sequence (`WM_NCHITTEST`, `WM_SETCURSOR`, the mouse message) sent to a window that is not activated; with real pointer input it is unproven until the interactive test `TestPointerHitRealInputReusesTheCursorQuery` runs. An independent review found the cursor query read its point from `GetMessagePos`, which still describes the previous message at that moment; it now comes from the `WM_NCHITTEST` of the same delivery. The review also found an open `ComboBox` popup resizing without moving the hit revision; the revision now moves wherever a recomputed placement differs. Reuse is off for a whole host while it holds any control the library does not know, unless that control's class declares that it reports its hit-shape changes; a host can say why reuse is off. Corrections to the plan: the 4 "hit tests" per move in the `FX14` receipt were 4 tree visits of 2 hit tests, and the separate tooltip-target walk per move remains. Reordering children through the legacy `GetChildren()` span is documented as unsupported and not tracked. Native menu popups are exercised only by the interactive suites. | The interactive real-input run; `W2.10` routes `Affects::Hit` through `ControlHost::AdvanceHitRevision` |
| `W2.2` | The plan and the `FX2` header were wrong on one point: a `ComboBox` popup is painted into the host window as an overlay on both hosts, so no path of this item is covered only by the interactive suites. The first open of a popup still measures each item once (500 layouts for 500 items); a hover frame, a typed character and a second open measure nothing. `FX2`'s peak private bytes fell from about 450 MB to about 166 MB and still grow during hover while this path creates no layout: what remains per frame is the implicit layouts of `DrawCenteredText` and the popup's effects and command lists. | `W2.1` and `W2.4` for the remaining growth |
| `W2.6` | Done differently from the item's text: a collapse keeps a record for every removed row, not only for those that intersect the viewport, because a scroll or resize during the animation can bring any of them into view and the frames must stay identical. Only a model without a lookup of its own gets the id index, at 12 B per visible row; a model that answers lookups itself holds none. The item's assumption is now a contract: a model owes `NotifyDataChanged` for every change of the visible rows, and a Debug mode compares each index answer with the model's. UI Automation lookups and Shift-range selection still ask the model directly and stay proportional to the row count. | `W10.1`, which replaces the visible-row bookkeeping |
| `W7.1` | Ticked on 1 December 2026 after the proof round of the merged tree (every suite in Debug and in Release and 13 suites under ASan on `d7c184a3f`, then `Rendering` and `WindowHost` again in the three configurations on `fa251cf95`, after the last correction of `W9.2`); what follows is the record up to that tick. Built in two parts; the gate is met on `FX8` and is not met at the editor's cap in one shape; ticked only when the full verification of the closing commit has passed and the defects its reviews proved are corrected. Part 2 is reviewed independently in two halves (30 November 2026): the parser half proved one cost defect, corrected on 1 December 2026, and the semantic half a wrong publication in Release and two fatal inputs, corrected on 1 December 2026 too (the end of this cell); one gate line on the map's bytes at the cap is not met as worded and stays a stated limit by the developer's decision of 1 December 2026 (under the item). Part 1 stopped rebuilding unchanged top-level blocks (a seeded fuzz of 48,024 publications in Release and an independent review's own 27,000 equal a fresh build) but still copied them: on full `FX8` a one-character insert built 2 elements and copied 1,710 elements and about 1 MB, so `G12` was not met. Part 2 is API revision 6, by the developer's decision of 26 November 2026, in seven commits: the parser pairs the old and new nodes of its window by index gaps and source start instead of an identity map; the equality oracles compare revision-5 shapes copied out of the public accessors, so the judgement of equality stayed the same code while types and storage changed, and a held publication is read again after the next edit and from two other threads; `MarkdownSyntax` and `SemanticDocument` are read through sequences computed on read (`RecordSequence`, `TextSequence`, a new `SemanticDisplayMap`; records by value, names and titles as views borrowed from the publication, an out-of-range read a fatal contract failure); a semantic publication stores one immutable block per top-level syntax block behind a two-level index and shares every unchanged block and index leaf with the publication it was built from; a parse stores one immutable block per root partition entry, with compact 32-bit records, and the parse after an edit parses only a window of blocks and shares every other block by pointer, which replaces `W7.2`'s copy of unchanged blocks. Gate, asserted at every step of 100 inserts in the prose, in the code fence and next to the table and of 10 Enter presses, on `FX8` default (7,936 units) and full (65,280), in a replay and through the editor (x64 Release; Debug within 48 B): elements built 2 per insert and 3 per Enter, the edited block and the root (1,712 before the item); elements copied 0 (1,710 after part 1); display units written at most the edited block's (134 for a prose insert against 53,880 before; 12,990 in the fence, equal to its bound); display units copied 0 (53,610 after part 1); bytes copied into the semantic publication at most 12,360 (1,112,858 after part 1) and beyond the Markdown blocks parsed again at most 3,624 for an insert and 6,472 for Enter, each against 24 KiB; source units copied at most the enclosing block plus the next (196 for a prose insert, 65,300 before; the block is the one that held the edit in the parse before it, which decides the bound for an Enter that splits a paragraph: 141 against 316); nodes copied 0 (5,408 before); identity map nodes 0; no full semantic build and no whole-text parse. Map bytes at the cap: 192,666 against 192,666, display text plus spans. C++ allocations per prose insert on the full document: 115,529 to 16,277 (the parser alone 8,558 to 105). Each of the 15 asserted lines fails when its bound is lowered below the measured value. Equal to a fresh build: the projection fuzz (2,576 publications per configuration and 16,016 more in Release, its corpus extended with HTML comments and blocks, tab-only lines, a BOM and lone CR line ends) and the parse oracle (22,449 and 11,482 edits). NOT MET, and stated in the receipt and the specifications: a document at the cap made of the smallest blocks rewrites its index root on every edit (the parser's 65,528 blocks: 68,584 B per insert, measured; the semantic index of up to 32,768 blocks: 45 to 180 KB, estimated and not measured); the derived list document copies 201 source units against 160, the price of the rule that bounds retained text at twice the live text plus the last full parse; an edit inside a link reference definition or a footnote label, and the first open, parse and build the whole document, counted. Accepted costs: the first full parse of `FX8` full in Release requests 13.7 % more bytes and peaks 6.3 % higher, with 0.4 % more allocations and 55 % less retained (2,017,884 to 904,867 B); the first full semantic build makes 4.8 % more allocations in Debug and 9 % in Release; a keystroke inside a link reference definition takes 7.6 ms against 4.4 ms (6.3 ms in a later run; shared machine, not judged); a fence insert scans 12,941 lexical units against 26 (bound 13,121). An older crash was fixed in each part: a callout header followed by invalid inline HTML failed the map's overlap check, and a block ending in a lone CR was given a generated LF that split a CR LF pair and failed the semantic build's contract (no release contains the second). Not run: ARM64; a hardware adapter; any judged frame time (the receipts carry no wall time and name the timing comparison for a quiet machine); `FX8` full through the editor in Debug (its replay runs there); a document of 32,768 blocks. Seen once in the last commit's runs and passing alone: "the UI Automation client starts" under ASan `Embedded`. The independent review of the parser half (30 November 2026) found no wrong tree and no lifetime defect, and proved one cost defect, corrected on 1 December 2026 (the last paragraph of this cell). Equal to a fresh parse, every public record compared: 3,589,061 edits in Release (the item's oracle at thirty times its scale, and the review's own generators, tracked and string-only, with edits at block edges, whole-block deletes and pastes, empty documents, undo and redo and mixed line ends) and 50 directed cases; a held publication read again after 6,000 edits and from three threads during them is unchanged; ASan reports nothing; the retained-text rule held in four sessions built against it (at most 1.66 times the live text). The defect: the pairing of old and new nodes searches by bisection only while the old nodes of its gap are in source order, and reads the whole gap for every new node otherwise. One ordinary construct, a link reference definition followed by text in the same paragraph, leaves the old nodes out of order, and from then on every whole-text parse and every parse of a large window is quadratic. In Release, best of three on a shared machine: a keystroke in a definition of a document of 15,000 one-letter paragraphs takes 6,280 ms against 44.8 ms with the nodes in order; 210.8 ms against 14.0 ms on 65,000 units of prose; an ordinary keystroke in the last item of a list of 3,001 items 390 ms against 11.4 ms (Debug: 11.9 s against 0.37 s). No counter sees it: the scan counters are identical in both runs. That the search is the cause is inferred from the code and from the growth with size (5.1, 16.5, 56.9 and 210.8 ms as the text doubles), not profiled. So the accepted price of 7.6 ms for a keystroke in a definition, and the sentence that a keystroke's cost no longer grows with the document, hold only while the old nodes are in source order. The review also showed that three of the asserted gate lines cannot fail: nothing in the library writes the counters `identityMapNodes`, `markdownNodesCopied` and `markdownInlineLeavesCopied` (confirmed by a search), so "identity map nodes 0" and "nodes copied 0" above are true by construction (the projection has no such container; blocks are shared by pointer) and not by measurement, and for them the statement that each of the 15 lines fails when its bound is lowered is a check of the test's own wiring. Three figures or sentences are false: the derived list document's 201 copied source units is the average of 40 inserts, and the maximum is 222 (against 160); the cap document's 68,584 B per insert holds at both ends and is 71,240 B in the middle after an earlier insert at the start (two index leaves rebuilt); an edit of a footnote definition's body is a window parse, and only a label change parses the whole text, where the change fragment says a changed footnote definition does. Its other figures equal the receipt's. Measured for the first time, as an indication: an insert inside one paragraph of 65,530 units copies 65,531 source units (11.5 ms), which the bound of the enclosing block allows; a keystroke in a definition or a footnote label at the cap takes about 14 ms with the nodes in order and 80 to 92 ms otherwise. Not run by the review: ARM64; the whole test lists. The independent review of the semantic half (30 November 2026) proved one wrong publication, two fatal inputs and two more gate lines that cannot fail; all are corrected on 1 December 2026 (the last paragraph of this cell). (1) In Release only, a shared block can keep stale block identities: with a table of one body row followed by a line holding one space, deleting that space leaves a cell with identity 8 where a fresh build gives 9. The builder shares the table's block because Release compares only the identity of the block's top element; Debug compares every element and silently starts a full build, so Debug and ASan never show it. It was introduced by the semantic storage commit (its parent passes); it occurs in 136 of 300,500 Release publications of the review's generator, and the item's own fuzz fails in Release with another seed (that this is the same class is inferred). The same gap in a second shape: one builder fed by a new parser publishes 51 of 202 elements with stale identities. The identity is read, by reading, by the keys of disclosure state, by accessibility's disclosure hints and by the table source check. (2) A fresh build can publish a map that the public admission refuses: in a display math block followed by two lone CR and an HTML block, a CR LF pair is split between two blocks' spans, which the per-block admission does not see; with a footnote in the document the same input ends the build fatally. At the storage commit's parent both inputs were fatal, so the storage turned one of the two into a silently inadmissible publication. (3) An empty task item that holds a table (`- [ ] `, then an indented table) ends a fresh build fatally in Release, Debug and ASan. It is older than the storage commits (fatal at their parent too; whether a release has it is not checked yet), and neither the item's fuzz nor its oracle found it. (4) Nothing writes `semanticElementsCopied` and `semanticDisplayUnitsCopied` since the storage commit, so "elements copied 0" and "display units copied 0" above cannot fail, and the negative controls raised the observed value, not the counter. False or empty statements: the estimate of 45 to 180 KB for the root of a publication of up to 32,768 blocks describes a document that cannot publish (none over about 4,096 top-level blocks does, by the paragraph limit; at 4,080 blocks the root is 5,632 to 5,720 B and at most 12,688 B are copied per edit; a shape without paragraphs was not tried); "map bytes at the cap 192,666 against 192,666" compares a sum with itself and leaves out the index, the entries and reserved capacity; a passage of the guide still says unchanged blocks are copied; the contract's sentence that identities are those a fresh build assigns is false in Release. Measured on request, because the item's fuzz went from 14.5 s to 129 s in Debug during the item and timed out once under ASan: neither the step count nor the corpus is the cause; reads of a publication became slower. Per read on `FX8` full in Release, before the storage commits and now: an element in order 7.5 and 74 ns, a display unit 1.1 and 19 ns, a source-to-display query 11.8 and 352 ns (in Debug 8 to 40 times slower); the mechanism, by reading, is an index search for every read. A keystroke's parse and semantic build, without layout, is not slower (2.75 and 2.76 ms in Release); a keystroke with layout was not measured. Found sound: 300,500 Release publications of a generator aimed at block seams equal a fresh build apart from the 136 identity cases (the two fatal input classes skipped), with every reading surface compared; 3,449,930 reused blocks satisfy the fact the table measurement carry (`W7.5`) rests on; 84,500 rereads of held publications; four threads under ASan; 113,420 windowed erase probes in three configurations; the receipt's figures re-measured identical. Unresolved: one access violation in a Release parse of 32,768 one-character headings, not reproduced by a replay. The corrections of the parser half (1 December 2026, one commit, not reviewed again). (1) The pairing no longer grows with the square of its gap: a gap whose old nodes are out of source order is indexed by source start and old index, built in bounded units and allocated only for such a gap, and searched by bisection; it chooses the same twin as the search it replaces (the old search is kept in a test: 12,656 edits and 320,077 searches in Release, 0 differences). A new counter of old nodes read shows the cause and the cure: 112,597,512 read against 283,639 in order before; now 90,013 for the document of 15,000 one-letter paragraphs, 36,025 for the list of 3,001 items and 17,239 for 65,000 units of prose, and at most 16 in one unit of work. In Release the keystroke in a definition of the paragraph document takes 27.0 ms (6.8 s before in the same run), the keystroke in the last list item 13.7 ms (476 ms), and the prose 9.8 ms (202 ms); a keystroke in a definition of full `FX8` takes about 5 ms in and out of order (28 ms out of order before). A test asserts both read bounds on the three shapes in and out of order and fails on the old pairing. (2) The two counters nothing wrote are removed with their assertions; the tests now check, by pointer, that every block outside a parse's window is the previous parse's own object, with a negative control; the third now counts the entries of the pairing index (0 on `FX8`) and its gate lines can fail. (3) Figures measured again and restated: the list document copies 201 source units on average and 222 at most; the cap document writes 68,584 to 71,288 B per insert; a keystroke's cost grows with its enclosing top-level block. (4) The parse oracle runs as five tests with the same seeds and edits; the longest takes 54.0 s alone under ASan (160 to 177 s as one test before). The gate figures on `FX8` are unchanged; a parse requests 104 more bytes. Proofs on the corrected commit, which was built on the tip before the `W4.9` corrections: the item's ten named tests under ASan with no report; the `Embedded`, `EditorControls`, `Control` and `Rendering` suites in Debug; `Embedded` and `EditorControls` in Release; the parse-reuse gate program in Debug, Release and under ASan. Not run on it: the whole lists; they belong to the one proof round of the tip that holds the corrections of this step. The four identifiers of a test header that still carried a process word were renamed on 1 December 2026. The corrections of the semantic half (1 December 2026, two commits, not reviewed again). (1) A block is shared only when its node is at the same place in the same stored parse block, compared by pointer, by the same code in Debug and Release; Debug's full pairing check now only counts, and both test programs fail the test and the suite on any count (3,138 and 6,871 pairings checked in the `Embedded` and `EditorControls` suites, 0 failed). In Release the two shapes of the review give 0 differing identities (one element, and 51 of 202, before). A parse from another parser now shares nothing. (2) A CR LF pair is no longer split between two blocks: CRs that end a block are shown as line breaks, the rule is in the contract, and the projection oracle runs the public whole-map admission on every publication. (3) An empty task item's text starts after its marker, so a block after it (the indented table of the review) builds, and no semantic build of that class is fatal. Shown on the released lines with a probe of 600 documents, one process each: `origin/main` (`0cf18dfb3`) ends fatally on 360, the table shape included, and `origin/maintenance/api4` (`298c2a4e7`) on 264 (tables publish there; fences, headings, HTML, quotes, rules and nested lists are fatal); the logs and the probe are under the receipt's `released-branches`. (4) The two counters nothing wrote are removed; the `FX8` gate compares every block outside the edit by pointer (39 per step on the default document, 258 on the full one, all shared), with a negative control on the product side that fails 3 of 3 steps. (5) The cost of a read, judged by one keystroke with layout on full `FX8` in Release (60 keystrokes per process, the two binaries alternated 12 times): 28.23 ms against 18.61 ms before the storage commits when the corrections began (+51.7 %), and 17.89 ms against 17.23 ms after them (+3.8 %, inside the 5 % set for this point). The readers that paid were named by read counts per call site and a stack sampler: a task scan over every element on every preparation turn (133,770 element reads per keystroke, now once per publication), a unit-by-unit comparison of the two sources (now a stored piece at a time), style-run searches through the sequence (now one index search), and per-unit readers in the gutter, the quote inset and the input comparison (now one reader per walk). Per read, for information, with the figure before the storage in brackets: an element in order 48 ns (6.6), a display unit 6.0 ns (1.1), a source-to-display query 264 ns (12.8). (6) The projection fuzz runs as 16 tests, each 10.5 to 15.3 s alone under ASan (215 to 228 s as one test before); two other tests exceed 60 s there (96.3 s and 62.4 s). (7) Statements measured: shapes with paragraphs publish up to about 4,080 top-level blocks, but link reference definitions reach 9,362 blocks with a root of 12,936 B, and every edit of that shape is a whole build; the map at the cap holds 247,256 B against 192,666 B of display text and spans (+28.3 %), so the gate line "map bytes at the cap at most display text plus spans" is NOT MET as worded, and the receipt says so. Proofs on the corrected tree: 41 named tests in Debug and under ASan; the `Embedded` and `EditorControls` suites and the fixture program in Release; `validate.ps1`. Not run: mutations of the new assertions, the long run of 300,000 publications (the committed seam fuzz does 4,530 in Release), the whole lists. | The frame time of `FX8` in the hardware slot. Not carried to `maintenance/api4`, by the developer's decision of 2 December 2026: the lone CR fix and the fix for a block after an empty task item |
| `W9.1` | Every `G13` line is a counter on `FX5` and `FX13`, and three are over budget today, each held by a named exception that fails the gate once its line is met: per simple control 640 B on `FX5` and 973 B on `FX13` against 256 B; per grid cell about 21 KB on hardware against 1 KB; video memory while hidden 17 MB to 76 MB on hardware against 8 MiB. The cell line is not measured on software adapters or under ASan, where the heaps make it unreliable, and text history is not measured for a `RichTextEditor`, whose snapshots share storage. Other fixtures exceed the per-control line too (`FX12` 704 B, `FX10` 1,049 B) and are not gated. | `W9.6`, `W9.4`, `W9.2`, `W9.3`; exception rows for the other fixtures when their receipts are regenerated at closeout |
| `W9.1` | The idle line (8 MB private above process entry) measures 56.8 MB on WARP and 89.6 MB on hardware on `FX13` and is advisory by the item's rule. DxUi's own share is about 37 KB of tracked and cached bytes plus its 8.3 MB surface; on hardware 69.5 MB exists before DxUi creates anything. Hiding a `Grid` returns what its cells cost: on `FX5`, measured after a sweep of the resource tracker, 217,472 B against 217,248 B rebuilt with layout cells (7,536 B with glyph-run cells). The "about 3 KB of 250 KB" first recorded here came from a probe that did not sweep the tracker, which kept the released layouts alive; corrected by `W9.5`. `ThroughputGraphSample` is 408 B and a graph holds 180 of them; no item lowers it. | The developer's decision on restating the idle budget in DxUi-owned bytes; `W9.5` for the heaps |
| `W7.4` | Not run: a real IME composition and the focus-taking `NativeTextInput` suite. An independent review found that skipping the host's second synchronization after a key message also skipped the only refresh of the system caret; the skip now refreshes the caret and compares every cached field, with direct tests on a window that is not activated. The IMM start of a composition still copies the whole text twice. | The developer's interactive run; the IMM path is remaining work with no item |
| `W7.4` | The gate on the input event itself (0 bytes copied, no flatten) is proven on the item's own 64 Ki-unit fixture. On `FX8` and `FX7` a step includes the frame that follows, so their assertions allow one flatten of the editor's document per edit step: the Markdown parse of the next preparation (`MarkdownParser::TryBeginSource`) on `FX8`, the projection of the single 64 Ki-unit line on `FX7`. Counters now separate the editor's document from other documents: a numbered code fence of 2,000 lines builds 2,001 small documents and copies 27,584 B on every preparation. Still flattening, none on a gated operation: Find (`TryFindInSource`), paste, wrap-in-block, Alt+Up and Alt+Down line moves in Source mode, and Tab indent. | `W7.2` for the parser's copy; `W7.3` for the single line; `W7.6` for the fence's line numbers |
| `W6.4` | With font smoothing fully off, text is drawn in grayscale, not aliased, as the item says. Whether aliased text is wanted there is the developer's choice. The retained gallery tiles show the native host; the embedded host's parameters are proven by counters and pixels in tests on WARP. | The developer's decision; the gallery republish at closeout |
| `W2.8` | Done differently from the item's text: a hidden host keeps its format and brush maps (it always did; the item said it keeps none). Nothing is evicted while a host paints no frame, and what it drew before hiding is protected for its first two frames after it shows. Dropping the maps on hide is a separate decision. `_forceAllVisualPreparation` also served theme changes and whole-tree cancellation; those now mark every control in the tree. | The developer's decision on hidden hosts; `W9.5` if the maps are to be released on hide |
| `W2.8` | A defect fixed in passing changes pixels: the Selector recolored the keyed brush of its own text color, so its caption was drawn in the chevron gray. 15 `button-selector-hover` gallery tiles differ from the `G1` receipt for that reason only; before and after images are retained under `W2.8/gallery`. | The gallery republish at closeout |
| `W2.8` | A brush key is a color quantized to 8 bits per channel and draws the color it was first asked for. A fresh view drops the map, so 102 Tree-fade frames of `FX11` differ from a fresh render by less than one 8-bit step; the oracle accepts that only on fade phases. A frame draws at most 64 transition brushes; a frame that needs more creates keyed brushes for the rest, as before this item. Brushes kept across frames (retained command lists) must be keyed. | `W4.1` (retained scene decides brush ownership); `W5.2` if exact per-frame colors are required |
| `W3.2` | Not run: the focus-taking `NativeTextInput` suite, the only one that covers the system caret and the real `WM_KILLFOCUS`/`WM_SETFOCUS` stop and restart of a focused native field. The hardware `FX13` minimized receipt still shows the caret of before this item. The two new gallery tiles (`TextField / Focused`, `TextField / Focused read-only`) are retained under `W3.2/gallery-tiles` and are not yet on the published sheets. | An agreed interactive run; the hardware measurement window; the gallery republish at closeout |
| `W3.2` | An embedded application now has one more call to forward: `Controls().RefreshCaretBlinkSettings()` when its own window receives `WM_SETTINGCHANGE`; without it the caret keeps the settings read at its first start. `FX1` now runs with motion on and the Windows defaults pinned (530 ms, 5 s timeout), so `FX1 editable` is 10 flips in 10 s, not 18. `FX13` still runs with reduced motion, so its focused-caret phases now measure a steady caret (0 ticks). Each flip still repaints the whole surface (480,000 px on `FX1`). | `W3.5` (upgrade notes for API revision 6); `W3.7` and `W4.6` (caret-sized invalidation) |
| `W3.2` | An independent review found two regressions, fixed with a test for each: the caret did not restart when a host hidden only through an ancestor was shown again (it now restarts at the next look, at most one second after the ancestor shows, because no message reaches the window), and a focused owner that draws no caret (disabled, without area, or a rich editor navigating elements by keyboard) kept blinking; it now holds no deadline. A focused owner below a disabled ancestor still blinks until the host's next message drops its focus, which matches what is drawn. The rich editor's element-navigation case has no dedicated test. | `W5.4` (motion in every control) for the element-navigation test |
| `W6.2` | A defect older than this item was found and fixed: a control that changed its own geometry in `OnBoundsChanged` while its owner arranged it made the owner return `E_ABORT`, and the host then kept the previous geometry. On `FX10` the `RichTextEditor` after the `Grid` was never arranged, so every `FX10` receipt before this item measured a scene without its editor. Such a change inside the branch being arranged is now accepted; a change outside it still aborts. An `E_ABORT` that reaches the host is still never retried. The `FX10` and `FX12` receipts were not retaken on the final commit. | `W6.3` (retry after an aborted layout); receipts regenerated at closeout |
| `W6.2` | The cache costs memory: 96 B for a control whose size does not depend on the maximum and 160 B otherwise, 106.7 B per control on the 10,000-control form, on top of a per-control line that is already over the `G13` budget. Four slots are needed, not two, because a width that returns to an earlier value is measured with two maximum heights. | `W9.6` (control footprint) and the developer's decision on the `G13` per-control budget |
| `W6.2` | `FX12`'s first variants are absolutely positioned, so the gate was trivially true on them; the variants `form-layout` (200 rows) and `form-layout-10k` (2,000 rows in 100-row sections, because a `FlexPanel` holds at most 1,024 children and a `FormPanel` 256 fields) are laid out by the library. The oracle now replays `FX10` and `FX12` on the native host with 0 differences; the replay adapter covers native window fixtures only, not the embedded host, fixtures that own their host (`FX5`) or fixtures that settle preparation. | `W0.5` adapter for the embedded host with `W4.5`; `W10.1` for the child limits |
| `W6.2` | Not run on the final commit: the oracle replays under ASan (the run stopped earlier, at a window determinism difference on `FX1`, 6 against 2 resources created at one step, on a base without the caret clock) and the ARM64 builds. One Debug run differed on `FX10` (`rich.documentBytesCopied` 3,928 against 1,964 at one step; 40 isolated reruns were identical; cause not established). | The conductor's ASan verification of the integration tip; the closeout matrix |
| `W3.3` | An embedded view still reports `NeedsAnimation()` true while a tooltip deadline is pending, so an application that polls every frame keeps advancing; the gate is met on the tick counts, not on application wakes. An embedded application has a second call to forward on `WM_SETTINGCHANGE`, `Controls().RefreshTooltipHoverTime()`, beside `RefreshCaretBlinkSettings()`. A host hidden while a tooltip waits to show drops that show; a hide that expires while hidden is held and runs at the first wake after show. | `W3.5` (the request carries the deadline; one settings entry point for embedded applications) |
| `W3.3` | The figures for before this item (about 345 to 540 periodic wakes per tooltip) are read from the code, not measured, and the new tests could not be run against the old code because their counters and seams did not exist. The tooltip has no fade today, so every tooltip wake is a waiting wake. The item's Why is partly off: the hover time was read once per scheduled tooltip, not per tick. | `W5.4` if the tooltip gains motion |
| `W3.3` | An independent review found one regression, fixed with tests: with no wake between the two deadlines, a pending or shown tooltip outlived a target that was removed, hidden, disabled or given new text, for up to five seconds. Such a change now marks the tooltip and makes the schedule due at once; it costs nothing when no tooltip is pending or shown. The tooltips that `Grid`, `Tree` and `TabControl` set themselves had the same defect when their rows or tabs changed (for `Grid` and `Tree` it is older than this item) and take the same mark. Still noticed only at the next deadline or pointer move: a target that moves without a data or geometry change of its owner (a plain `SetBounds`, a scroll offset), because marking those would wake once per animation frame. | `W5.7` (scrolling feel) if a tooltip must follow a scrolled target |
| `W3.5` | Done differently from `A8`, which declares the whole revision-6 surface in this item: only what this item implements is declared (the animation request and one settings call). `W5.8` (pointer identity in `DispatchPointer`) and `W4.1` (`PaintRetention`) add their surface in their own commits. Consumers still meet one compile break, because the whole plan ships as one pull request and revision 6 is marked unreleased until then; no public surface without behaviour sits in the tree, and `PaintRetention` depends on a go/no-go not yet taken. `NeedsAnimation()` and the boolean result of `AdvanceAnimation` are removed, not deprecated; what the two consumers call today is not recorded in this repository. `RefreshUserSettings()` replaces the two per-setting calls added by `W3.2` and `W3.3`, which never shipped; a native host on a child window does not receive `WM_SETTINGCHANGE`, so its application forwards it or calls the method, as an embedded application does. | `W5.8`, `W4.1` and `W7.1` part 2 extend revision 6; each consumer's adoption is its own work |
| `W3.5` | A deadline held while an embedded view is hidden keeps its remaining time, because the embedded timeline does not count hidden time; a native host fires an expired deadline once when shown. When the schedule needs the application sooner than the request it last reported, the view raises the existing preparation callback, which also marks the view dirty: a busy application may prepare more often, though no fixture counter moved. Not run: the ARM64 builds and the Debug suites after the last rebase, which merged test registrations only. | The developer's judgement if the two hosts should agree; the conductor's verification of the tip |
| `W3.5` | An independent review found four defects in the request contract, fixed with a test for each. A stamp taken between advances (input, a setter, a caret restart, a tooltip delay) used the time of the last advance, so after a long sleep a tooltip showed early and a caret flipped late: `EmbeddedCallbacks::nowTickMs`, the application's clock, is now required at `Attach` (`E_INVALIDARG` without it, macro `DXUI_HAS_EMBEDDED_APPLICATION_CLOCK`), which is a second source break inside revision 6. The view now records the request the application last read, so a sooner need always raises `requestPreparation`. A deadline beyond the end of the application's clock is reported as `None`, so a documented loop cannot spin. The fixture's simulated application no longer polls. Known costs: after a pause the first advance still only takes the baseline, and paint-time progress follows the application's clock, which can move it by up to a frame. | Recorded; consumer adoption of revision 6 is not closed here |
| `W2.1` | A retained layout costs about 18 KB of DirectWrite heap (about 27 KB of private bytes), which the item did not foresee: the dense form went from 40.0 to 67.7 MB. On 15 November 2026 the developer asked for a bound between 1,024 and 2,048 entries, about 50 MB being acceptable, chosen from the balance of memory and speed. Measured: 2,048 is the smallest bound at which every fixture that fits a real screen creates no layout on an unchanged frame (at 1,024 the dense form still re-creates 67 of its 1,014 strings per frame); worst case about 37 MB of heap, about 55 MB private, per host. The table holds only what the last paint drew (0.65 MB on `FX5`) and is released on hide, minimize and device loss, not yet when a host goes idle. A screen above the bound lays out its overflow each frame (374 of 9,000 strings on the 10,000-control form). The registry row reports the table and its keys only, not DirectWrite's storage. | `W9.2` (release when idle); `W6.5` for the memory itself |
| `W2.1` | Done differently from the item's text: the key holds the exact width and height, not sizes rounded to 1/64 DIP, because only exact sizes draw the same pixels as before; a label is not painted with its measured layout, whose box, format, alignment and clipping differ, so each label shapes once for paint. Essentially every retained string on `FX12`, `FX5`, `FX9` and `FX13` would qualify for the glyph-run tier (one line, no trimming), at about 280 B against about 18 KB: memory, not only the CPU share the item names, is a reason to open `W6.5`. Not redone on the final rebase: the gallery comparison (1,245 of 1,290 tiles identical on the previous base; 30 are new since `G1` and 15 differ through `W2.8`'s selector fix). | `W6.1` (reuse across a width change); the developer's decision on `W6.5`'s entry condition; the gallery republish at closeout |
| `W2.1` | An independent review found no wrong pixel, no use after release and nothing on the embedded composition path, and four points that are now closed. A native host on a child window, hidden or minimized through an ancestor or resized to zero, kept its whole table although the contract said it released it; it now releases at the schedule wake that sees it hidden and when its size reaches zero. The pixel oracle could not detect a key that ignored the width alone or the height alone; it now can (dropping either from the key fails it with about 10,000 differing pixels). A host text format is now stated to be immutable once created, with a Debug check on every hit. The single-line field's fallback no longer copies its text, which may be a revealed password, into the host table. Not isolated by a test: the release for a top-level window minimized over a child host, which would need a real window minimized on the desktop; and a host with nothing scheduled keeps its table until a message or a paint reaches it. A parent's redraw block releases the table, so the next paint lays every string out again. | `W9.2` (release when idle, which also covers a host with nothing scheduled) |
| `W2.10` | The item counted about 30 setters that route on an equal value; 48 did real work on one (repaint, relayout, a hit-revision move, a republish or a re-sync of parts). Of 262 public control setters, 153 now assign, 43 register callbacks and 66 are allowed with a reason each: state the host tracks through the interaction revision, model and delegate rebinding, selection and focus that reveal or notify on every call, editing state a programmatic set resets, forwards to parts that assign, transitions and deadlines, and 24 `RichTextEditor` setters. Applications that relied on a side effect of setting an equal value lose it: `ComboBox::SetItems` with the same list no longer rebuilds the popup or resets its scroll, and `ColorPicker`, `TagPicker` and `NumericStepper` no longer re-sync their parts. For a changed value some effects widened (for example `TextField` placeholder and caret colour now repaint, `StackPanel` gap and padding now invalidate the measure) and some narrowed (accessible name, help text and role no longer repaint). | Each consumer's adoption notes for revision 6 |
| `W2.10` | On an embedded host a change that is only semantic invalidates the view, because an embedded view republishes accessibility only after a preparation; setters that never invalidated before (`SetFocusable`, the automation id, a mnemonic target) now do there. The effects each setter declares were derived by reading the paint, measure and snapshot code, not by an exhaustive audit of the accessibility builder; the least certain are `TextField::SetFontRole` as a semantic value and `Tree::SetAppearance`, `Tree::SetTypographyOverride` and the `StatusStrip` setters as paint only. The gate runs on both hosts, the `FX5` embedded host and a WARP window host; "nothing undeclared" is not checked for 10 composite setters whose parts route their own changes. The gallery comparison (420 of 420 tiles at each scale) was taken one rebase earlier. | `W8.2` (per-record marks replace the whole refresh); the gallery republish at closeout |
| `W2.10` | An independent review and an ASan run found defects, fixed with tests. A heap use after free: `NumericStepper::SetUnit` arranged its parts from inside the stored-value callback after the control could have been retired; every one of the 153 setters was then audited, and six more got a lifetime check or had their last step moved after the assignment (`NumericStepper::SetLabel`, three `TextField` setters, two `TagPicker` setters). `ScrollPanel` did not re-clamp its offset when its bounds changed, which the equal-value shortcut of `SetContentHeight` had exposed; it now re-clamps in `OnBoundsChanged`. `TabControl::SetTabClosable` now declares the semantic state it changes. The setter tooling now rejects a raw member store beside an assignment, a macro-declared setter, and a stored-value callback that runs application code and continues without a lifetime check. Decided and recorded in the changelog: `ComboBox::SetSelectedIndex` and `ColorPicker::SetColor` with the same value stay no-ops. Left open: setters that move geometry the accessibility snapshot reads (scroll offset and content height, `Slider` orientation, `TextField` padding, `Tree` appearance, an open `ComboBox` popup's sizing) publish stale bounds on a window host; a `ThroughputGraph` transition when reduced motion changes in the middle of it was read as low risk and not tested. | `W8.2` for the stale bounds |
| `W2.7` | Done differently from the item's text: the wheel's zero-step check was not moved ahead of the layout, because the cached layout makes that read free and moving the check would change behaviour (a sub-notch wheel resets an imported top line on a field that fits its viewport). A masked multiline field still lays its plaintext out uncached for the navigation keys (1 layout per key), because the cache holds the dots. One or two allocations per `FX1` multiline phase remain, not attributed and not gated. | `W9.1` allocation attribution if those are to be removed |
| `W2.7` | Not compared: the 30 focused `TextField` gallery tiles, which did not exist at the `G1` receipt; their states are `FX1`'s editable and read-only phases, whose frame hashes are identical before and after. A masked field's plaintext can be in DirectWrite's own copy inside a layout object, which DxUi cannot wipe. Not run: the focus-taking `NativeTextInput` suite and the ARM64 builds. | The gallery republish at closeout; an agreed interactive run; the closeout matrix |
| `W2.7` | An independent review found no defect in layout reuse, geometry, composition or lifetimes, and four points that are now closed: a field moved without resizing keeps its layout; a concealed or re-masked field releases its plaintext layouts at once; the contract no longer claims the single-line key is the only copy of a field's text; and a test on the real in-place undo and redo of `W9.3` shows the layout stays fresh (it fails when the invalidation is removed). Left open, and older than this item: the text-input state copies are not wiped. `TryReadNativeTextInputState`, `TryReadTextInputState` and `ExportTextInputState` copy the whole text into a plain string freed without a wipe, and the embedded `ApplyTextInput` preview does not refuse a masked field, so a masked field that composes or is read by an embedded application leaves plaintext copies in freed memory. | The developer's decision whether masked fields must refuse text-input reads and previews on the embedded host; `W7.4`'s owner for a wiping state type |
| `W2.3` | Done differently from the item's text: a diagram carries by its exact source only, not by revision or DPI. The model's revision is the syntax revision, which `W7.1` copies into every carried model, so it is not content; flowchart preparation reads no DPI. An independent review found no defect; it established that a formula's and a diagram's preparation read nothing outside their keys, and that a document holds at most 128 prepared objects, so the claim scans stay small. A deliberately wrong carry is caught by the oracle (33 pixels) on both hosts. | — |
| `W2.3` | What one typed character still costs on `FX8` after this item: 11,419 C++ allocations on the default document and 87,111 on the full one (11,501 and 87,193 before). The prepared objects are no longer the cost; the copies of unchanged blocks are. Not run: the whole suites in Release and ASan (the gate tests ran in all three), peak private bytes over three runs, the ARM64 builds. | `W7.1` part 2, `W7.2`, `W7.3`; the closeout matrix |
| `W9.3` | The item's Why was out of date: since `W8.4` and `W8.5` an entry shared its text, so a 64 Ki-unit field held about 7.2 MB of history after 128 edits (measured), not 8 MiB of undo plus 8 MiB of redo. It now holds about 132 KB. The 64-step count cap stays, so undo granularity is unchanged: a 700-operation script recorded on the old code is replayed on the new code with 831 identical observations per control. Two cases can exceed 4 MiB by design: a single text larger than the budget, which stays as the newest step while every older step is dropped, and the step an undo or redo has just pushed when it alone is larger. | — |
| `W9.3` | Undo and redo now change the text in place, where each step used to install another buffer. `W2.7`'s multiline layout cache is keyed by the buffer's identity and length, so after this item its invalidation flag, not its key, is what keeps a same-length undo from reusing a stale layout. The receipts record a source commit that differs from the final one only in the eviction limit. One Debug run of the Embedded suite failed outside this item ("the UI Automation client starts") and passed alone. | `W2.7` follow-up (a test for an in-place undo of equal length); the conductor's verification of the tip |
| `W7.2` | The item's Why was wrong: reuse of closed top-level blocks already existed. What was whole-document per edit was inline parsing (48,420 units scanned per insert on the full document, now 134), the identity map (1,465 nodes, now 2), front-matter validation, two full source copies and the line count. The oracle (22,452 edits in Release, each compared field by field with a fresh parse) found two defects in the reuse that existed before, both fixed: a block before the edit was reused although its blank line was the document's last line without a line break, and a code or HTML block still open at the end of the document lost the full parse's decision about the final line. | — |
| `W7.2` | Done differently from the item's text: "copy only the reparse window" is met for the read from the piece tree (1 unit per typed character), not for the source, because the public `Source()` is one contiguous string per revision: one full copy per edit remains (128 KiB at 64 Ki units, two before). Imported records are shifted by a walk (about 5,400 nodes per insert on the full document), because the public node, inline and lexeme vectors hold absolute ranges. The reuse state travels in the publication's deleter, because the public header was left untouched. A typed character still makes 8,515 allocations on the full document (13,651 before). A character typed in a table cell reparses the inlines of the whole table. `FX8` has no list or front matter, so those two kinds are measured on its text with both added. | `W7.1` part 2 with API revision 6 (block-relative storage, the reuse state as a member); `W7.5` (tables) |
| `W7.2` | An independent review, with its own generator and about 1.73 million compared edits, confirmed one remaining class of wrong trees: a block after the edit was reused although, in the previous parse, it had begun in the middle of a paragraph (a lone `-` after a link reference definition; a table whose header row was a paragraph's last line). It was older than this item on the editor's path and newly reached callers that pass strings. The fix states the rule's real precondition instead of the shapes: a block is reused only if it began with no document-level leaf or table row open, and only if the line after it also began that way; the author's own 200,000-edit run then found a third shape the narrower rule would have missed (a paragraph still open when the next line became a table header). The oracle now also runs the reviewer's generator: 474,584 compared edits in Release without a difference. Whole-document work that remains per edit and is now counted instead of claimed away: reference definitions are read again on every edit (a block holding one is never reused); a document without definitions, as `FX8`, reads none. That a line starting a top-level block behaves as a fresh start whatever containers were open is argued from the code and supported by the runs, not proved. | `W7.5` or a later item if documents with many reference definitions matter |
| `W7.2` | Changed again by `W7.1`'s parser block storage (30 November 2026), which removes what the two rows above record as remaining. The parse after an edit no longer imports and copies unchanged blocks: it parses a window of blocks, from the edited block back to one the parser began with nothing open and on until it again has nothing open where an old block began so, and shares every other block with the parse before it. Gone with it: the full source copy per edit (source units copied per prose insert on the full document 65,300 to at most 196), the walk that shifted imported records (nodes copied 5,408 to 0), and most allocations of a typed character in the parser (8,558 to 105; a table cell 11,995 to 7,304). Reference definitions are no longer read on every edit: an edit that leaves the link reference and footnote definitions of its window unchanged parses only the window (on documents with footnotes, 10,302 of 11,556 edits), and one that changes a definition or the spelling of a footnote reference parses the whole text, counted. The item's gate was proven again on the new parser: the re-lex bound holds and the oracle equals a full parse on 22,449 and 11,482 edits (19,997 window parses). One counter rose within its bound: a fence insert scans 12,941 lexical units against 26 (bound 13,121). Four expectations of the item's tests changed. Accepted price: an insert inside a link reference definition takes 7.6 ms against 4.4 ms on a shared machine, not judged. | — |
| `W4.0` | Closed as a no-go by the developer on 23 November 2026: three go criteria were met and the third failed, replay costing 0.85 to 1.07 of painting on hardware against at most half. No library code landed. `W4.1` to `W4.5` close unbuilt; `W4.6` and `W4.8` close as written and `W4.10` builds their paint-based form; `W4.7` and `W4.9` stay open on the region of `W4.10`. `FX5` has no `Button`, and `CardPanel` has no shadow, so the item's three kinds were not the effect-heavy ones: the effect cost is the popup and transient-surface elevation. | `W4.10`, then `W4.7` and `W4.9` |
| `W4.0` | The prototype is kept on a local branch of the implementation worktree, `pm/w4-0-spike-code`, with its oracle scripts, its per-control benchmark and a same-binary comparison switch for `performance-timing.ps1`. Tested on WARP only, not on hardware: that a command list keeps brushes by value, and that `DrawImage` of a list draws ClearType text grayscale on the opaque window target. The mask that retains every leaf kind never ran on the window host. The memory of a list (about 2.4 to 2.7 KB) was measured once. | `W4.10` takes the benchmark and the switch as test infrastructure; the branch is deleted at closeout |
| `W4.0` | The spike's window-host interaction script hovers where the embedded one presses. Its author saw `TestNativeIncrementalParityInteraction` fail at step 2 with a focus-state difference when the test program was started outside the suite runner, with the spike off as well. Inside the `Rendering` suite under `test.ps1` the test passes on the same commit. The cause is not established; it looks like a dependency on which hidden window holds Win32 focus. | `W4.10`, which needs the native interaction oracle after every partial frame |
| `W4.0` | Follow-up from the design review of `W4.10` (23 November 2026). No raster tile is built: every shadow or blur effect in the library belongs to the `ComboBox` popup, the `Menu` popups or the public `PaintTransientSurface` helper, which no library control calls. So the 16 MiB tile cap of `A16` is not introduced. Budget `G2` cannot be met as written by a design that paints: one hover change on `FX5` repaints the two changed toggles, the card under each and the root, 5 or 6 `Paint` executions against 83 today, because the pixels under a changed control must be painted again by its ancestors. | The developer restates `G2` or accepts it as not met; `W4.10` gates the exact count |
| `W1.4` | The `NativeTextInput` suite ran on 23 November 2026 under the interactive lease, with automatic start on the developer's agreement: its 175 tests pass in x64 Release, Debug and ASan Debug. Its first run stopped at an assertion that still expected the whole-document range for an external change; three such assertions now expect the changed middle. The same runs pass the `Menu` suite (131 tests, `TestPerformanceFixtureFx4IsDeterministic` among them) and the two menu resource fixtures in the three configurations, which is the first run of these suites for `W2.7`, `W3.1`, `W3.2`, `W7.4` and `W8.5` too. These suites fail when a person uses the desktop while they run: one Debug run stopped where the pointer did not reach its point, and one ASan Debug run lost the foreground. Not run: a Japanese IME composition. | A real IME composition, with the developer's agreement |
| `W2.9` | The interactive test ran with real pointer input in x64 Release, Debug and ASan Debug on 23 November 2026: every real move is one `WM_NCHITTEST`, one `WM_SETCURSOR`, one `WM_MOUSEMOVE`, one hit test and one reuse. One placement of the pointer delivers no move, one move or two, so the test counts the `WM_MOUSEMOVE` messages its window receives and requires one walk and one reuse per move; as first written it assumed one move per placement and failed on a placement that delivered two. | — |
| `W0.7` | The receipt was taken on 23 November 2026 on the integration tip (`8f3b34ee3`; NVIDIA GeForce RTX 5080, High performance active, other work paused), with every pass of every case admitted. `FX12` at 4K, full frame: 9.47 ms of UI-thread CPU, 11.61 ms of GPU busy time, 94.4% of the frame inside Direct2D calls. The 10,000-control form at 4K: 38.72 ms of CPU, 4.38 ms of GPU busy time, 78.3% inside Direct2D. `G5` (at most 4 ms of CPU, GPU time below CPU time) is now measured and is not met. The receipt reads its rule on both cases as "the entry condition of `W10.4` is evaluated"; the decision is the developer's. A window-host `Present` takes 0.06 ms median. The receipt was stamped afterwards with its library identity and the hashes of its 31 input sources, computed from its recorded commit; no measured figure changed. The README tables are generated from it. | The developer's decision on `W10.4`; `G5` is the target of the later waves |
| `W0.2` | Hardware slot of 23 November 2026 on `8f3b34ee3`: the `FX12` 4K smoke passes admission with core isolation off and on (GPU frame noise floor 1.34% shared, 0.12% isolated). The load-sensitivity study did not run: `performance-timing.ps1` takes no GPU engine snapshot for `-Purpose LoadSensitivity`, and the admission rule then rejects the quiet runs of every session because the other-process GPU load is not recorded. | A fix of that defect, then the 25-session study in the next hardware slot |
| `W9.6` | Only the allocation prefix is built: 16 B per control in place of a 24 B header plus up to 15 B of slack, and `HeapSize` read only for an allocation sink. On the `FX12` 10,000-control form (WARP, x64 Release) a control costs 899 B all-in, from 922 B. The item's README splits that figure: a `Label` is 528 B all-in, a `Button` 864 B, a `Toggle` 952 B, a `Checkbox` 960 B and a `TextField` about 1,120 B. The second half (cold fields in a null-means-default block) is closed unbuilt and the per-control line of `G13` is restated from 256 B to 912 B, on the developer's instruction of 24 November 2026: one added pointer per control fits under it, a second does not. The "before" receipt was measured with the old source file restored in a working tree, and says so. The window-host `form-10k` receipt of `FX12` still shows the old figure, and the fixture framework still judges the line at 256 B with exceptions for `FX5` and `FX13`. | A follow-up that applies 912 B in the fixture framework and revisits those two exceptions; the window-host receipt at closeout |
| `W8.2` | Built with rules the item does not name, each added after an independent review (four rounds). Geometry-only publications are coalesced: at most one per 100 ms, plus one when layout settles (a window host that presents frames at its next wake; an embedded view at the application's next `UpdateAccessibility`). A window host that presents no frame (hidden, minimized, presentation off, hidden through an ancestor) never holds a deferral: with a listening client it publishes every move, about 11 ms each at 2,000 controls. A client query on the owner thread publishes first; a query from another thread, which is how UI Automation calls the native provider, reads the last published bounds (at most 100 ms behind a moving layout) and posts the window's flush, so the next read is current. A geometry mark re-reads only the records that follow bounds; a control whose value or range follows its bounds declares that itself (`Splitter` does). Marks cost no refresh while no client listens. When the 32 mark slots are full, an incoming geometry or scroll mark can collapse the existing movable marks onto their deepest common ancestor. Name and value marks keep their slots. Geometry and scroll aspects join an existing mark on that ancestor when possible. A collapse counts only when it frees a slot, and overflow requests a whole build. The Debug test programs verify every incremental publication against a whole build. Measured on the `FX12` form shape (Release, WARP, one client, 2,000 controls): an incremental layout frame takes about 11 ms against 31 ms for a whole build, a deferred frame 0.002 ms; an incremental frame still allocates about as much as a whole build, because it re-reads every text record and rebuilds the rectangle table. Corrected on 28 November 2026, after the coalescing test had failed in about 5 of 12 runs: (1) on a host whose animation runs on the dispatcher's periodic timer the clock reads the earlier tick's time between two ticks, so a deferral made between them was dated too early and a tick 32 ms or more later published a layout that still moved (13 to 17 publications in a second where 12 are allowed); such a deferral is now dated at the host's next wake, so a settle can come up to one wake later than 32 ms after the last move. (2) A publication made for a client's request (a root provider request, a query on the owner thread, a query from another thread that asks the owner to publish) did not record that it carried geometry, so the next move after it was published at once; it is now the host's last geometry publication and the 100 ms run from it. (2) was found because a UI Automation client running on the development machine asks test windows for their provider at arbitrary moments; the counter `accessibility.queryPublications` counts such publications and the test judges them apart from the ones the rule governs. With both corrections the judged test passed 50 of 50 in Debug and 250 of 250 in Release; a deterministic test with injected requests failed 20 of 20 before the second correction and passes now, and another covers the three request paths. Which process on the machine sends the requests was not identified. Not run: Narrator, NVDA, an out-of-process UI Automation client and the focus-taking suites. | `W8.3` for the allocations and the build cost above 2,000 controls; a screen-reader pass with the developer |
| `W7.3` | Built in three rounds, each after an independent review. Viewport-first preparation holds in the order of work and in the counters (one `rich.viewportPublications` per first load and per width step; `rich.offscreenChunksLaidFirst` stays 0 and counts against the viewport window itself), but no host frame shows the partial publication. Both hosts withhold the frame while a visible control's content is pending (`ControlHost::PreparePendingPageLayout`; the embedded contract composes no partial surface), as they did before this item, so a window or an embedded surface keeps its previous pixels until the whole preparation completes. What a user gains today comes from the chunks: on `FX8` at full size an Enter in Source mode re-lays 1 chunk (62 to 64 before), and an insert or Enter with a line-height multiplier lays 1 chunk in place of one whole layout. Rules the item does not name: a first load scrolled away from the top lays one sample layout first (`rich.estimateSampleLayouts`) to estimate line height and wrapping, so the viewport's chunks are found before any is laid; a partial publication is made only when a chunk meeting the window was laid since the last one; a partial publication keeps the last complete publication alive, and a preparation back to its inputs (a width step and back during a live resize) restores it and lays nothing. A layout can therefore hold up to 4 graphs: at most 3 x 127 distinct chunk layouts and 2 whole layouts (the Core contract states the bound; 4 graphs and 192 chunk layouts were observed over three live-resize steps of a 90-chunk document). Different from the item: an edited chunk grows to 2,048 units up to the next unchanged chunk instead of splitting; pixels differ from the previous release where one whole layout's single-precision drift had moved a baseline across a device-pixel boundary (6 of 36 viewport pairs of the raster profiles). More expensive than before: a width step with the multiplier lays 61 chunks at full size (about 5,400 allocations and 17 owner turns) where it built one whole layout (176 allocations, 1 turn). Each preparation still walks every block's style runs once for the document's largest run size and script flag, and the sampled estimate reads every character of the document once. The private members `VerticalOrigin()` and `PositionedExactly()` are removed from `include/DxUi/RichTextLayout.h` (allowed by the developer on 24 November 2026). The `FX8` receipts were measured on the item's own branch (`3800356ba`), before `W4.10` and `W3.6` landed beside it. Not explained: `TestRichTextAccessibilityWindowReadOnlyParsedSnapshotAdoption` failed its source-coloring check once in a full Debug run and then ran into the 300 s watchdog; it passed alone 4 of 4 times and in the final run. | A developer decision on a host rule that presents a control whose viewport is published while the rest is pending (native: a flag per control; embedded: a change to the "no partial surface" contract); `W6.1` for the width step; the closeout matrix and receipts |
| `W4.10` | The mechanism of the wave after the `W4.0` no-go, built in three rounds; the third fixed eight findings of an independent review and two more found on the way, each with a test that fails without its fix. `G2` as first written (at most 2 `Paint` executions for one hover change) is not met and cannot be by a design that paints: repainting a rectangle clears it, so every ancestor under it paints again. A hover change on `FX5` paints 8 (two rectangles; in each the root, the toggle's card, the toggle and the slider its 3 DIP reach meets), from 83; `G2` is restated in §1. `G3` is not met either: a hover frame on `FX5` makes 2 C++ allocations with regions (25 without, 54 in the plan's baseline). Only an embedded view repaints a region. A window host culls, but every invalidation there still marks the whole window (`RequestRegionFrame` and `InvalidateFor` call `InvalidateRect` with no rectangle) and a whole frame is painted and presented: the region is only tracked on a window until `W4.9`. No raster tile is built. Additive in API revision 6: `PaintOverhang`, `Control::GetPaintOverhang` and `Control::DeclarePaintOverhang`. A consumer control that declares nothing repaints the whole view, and nothing below an undeclared control is culled, in the paint pass and in the overlay pass, so existing consumer controls paint as before and gain nothing until they declare. The library's reach is 3 DIP, except `PageIndicator`, `Slider` and `ColorPicker`, which declare what they draw past their bounds instead of being clamped (today's pixels), and a Selector `Button` (4.5 DIP). One pixel change against the frame before the item: the focus ring of a `TabControl`'s selected tab that lies outside the control is clipped to the control's bounds plus 3 DIP, snapped outward to whole pixels, instead of declaring a reach of hundreds of DIP. Correctness is defined as the whole frame painted with regions and culling off. A frame verifier in the Debug and ASan Debug test programs paints that reference for every embedded frame that painted a region, culled a child or skipped a clip and compares exactly (12,753 frames in one run of the embedded suite, 0 differences, 36 % more suite time; `DXUI_FRAME_VERIFY=report` or `0` changes it). It found one defect the scripts had not: a control whose content or visual preparation completed added nothing to the region. The verifier does not see a window host: culling there is checked only by the incremental-versus-fresh oracle, whose fresh scene now paints with culling off on both hosts. The reach verifier covers every library class in every state, with motion sampled mid-flight, right-to-left and high contrast, every `Button` variant and appearance and every `TabControl` selection with focus; it does not cover `TooltipLayer` (never in a tree) or a `PageHost` while its transition runs (unbounded by declaration; the oracle covers it). Known costs: text that escapes its control repaints the whole view on every change (a `ColorPicker` in a box smaller than its parts does); a change that covers more than half the view repaints it whole (the `FX5` and ComplexUi dirty frames); a panel that holds overlay content is mapped to the view without the clips of the viewports above it, so its region can be larger than what it shows; `Panel` grows by 24 B and `ControlHost` by 184 B. The repository builds no configuration without diagnostics (`DXUI_ENABLE_DIAGNOSTICS` is 1 unconditionally, and three source files do not compile with 0), so the verifier ships dormant in every build; its flag and its scope are compiled out for a build with the macro at 0, should one exist. One oracle failure seen under load (`Tree` hover, seed `0x5EED00B1`, step 28) is explained as a race of the test harness, not of the product: the mouse-leave message Windows queues for the off-screen test window was dispatched in one scene and not yet in the other. The harness now dispatches it within the pointer step; the failure itself was not reproduced in 50 replays without the fix. Found by `W2.4`: under region painting Direct2D's per-paint backdrop blur and a `Solid` `ComboBox`'s shadow depend on the paint clip, so a region frame over them differed from the whole frame by one level in a few pixels; no popup test produced such a frame. The blur is fixed by `W2.4`'s bitmap; the `Solid` `ComboBox` shadow is open. Not run: `G4` on hardware. No public switch turns region painting off; `DXUI_PAINT_REGIONS=0` is a test environment variable. Found on 29 November 2026 by the window frame verifier of `W4.9`: a disclosure chevron in mid-rotation changed pixels outside its control's declared reach. `DrawDisclosureChevron` drew the glyph clipped to the whole box it was given under a rotation, and a text draw with the clip option under a rotation changes pixels the glyph does not ink, by one level, anywhere in the rotated box (shown with Direct2D alone on WARP and on the RTX 5080 on an opaque target; a premultiplied target showed no change, which is why the embedded verifier never saw it; why Direct2D does it is not shown). A `Button` passes its whole bounds, so a 180×32 box reached 91 DIP from its centre against a declared reach of 3 DIP, and a region frame that culled the `Button` differed from the whole frame by one pixel of one level. The rotated glyph is now drawn without the clip option; a first correction, a smaller centred box, was rejected because it cut the glyph's ink in the `Tree`'s 12 DIP expander lane. The chevron is the only draw in the library under a rotated transform. | The next hardware slot for `G4` (a same-binary Release comparison with `DXUI_PAINT_REGIONS=0`); `W4.7` and `W4.9` for partial preparation and presentation, and `W4.9` for a frame verifier on the window host once it paints regions; `W2.9`'s remaining allocations for `G3`; a developer decision on a public switch; a region rule for the `Solid` `ComboBox` shadow |
| `W3.6` | Built in two rounds, the second after an independent review, on a spike of the waitable object's behaviour. The spike corrected the item's text in one place: `ResizeBuffers` neither adds nor removes a unit, so the host keeps its credit across a resize instead of clearing it (the item said a resize clears it). Otherwise as written: a latency-1 waitable chain, a thread-pool wait that posts one frame message with an identity that is never reused, `WM_PAINT` validated and deferred to the next credit, and animation time sampled at the compositor's target time (`COMPOSITION_FRAME_ID_CONFIRMED`). Rules the item does not name, from the review: only a present that returns `S_OK` spends the credit; a failure or a success status such as `DXGI_STATUS_OCCLUDED` keeps it, and a unit found while the credit is held is dropped before the next present (`frame.pacerExcessUnits`), so the queue is back within its bound one frame later at most. A compositor target more than three refresh periods ahead, or a period over 100 ms, is not used: the frame samples the current time (`frame.pacerTargetsOutOfRange`). A deferred paint always has a wake (checked in Debug, `frame.pacerInvariantViolations`). A render that presented nothing publishes nothing to text services and UI Automation; under a stalled compositor the first 250 ms wait timeout publishes the deferred content before its pixels, which the Win32 host contract states. A host animating through paced frames keeps `W8.2`'s 100 ms coalescing (before the fix it published 126 times a second, against 12 allowed). Behaviour a test or a consumer may notice: `UpdateWindow` and a capture no longer always present (a capture neither takes nor needs a credit); six existing tests and three harness helpers that encoded the old rule were changed, and a test's wait for a credit has no wall-time bound (under load a credit came after 1,172 ms). `ControlHost` gains data members, so its object layout differs from revision 5's (the upgrade guide says so). On hardware at 120 Hz (RTX 5080, Debug, under load) 607 of 607 paced frames sampled their target within 1 ms; DXGI reports the frame displayed two refresh periods after that target in 483 of 595 presents (537 of 599 in an earlier run). The phase is not tuned: the offset is constant and motion needs evenly spaced samples. Found on the way: the test-only `ResourceLifetimeTracker` held the back-buffer bitmap, so every tracked `ResizeBuffers` failed and the chain was recreated at each resize, before this item too; the two `FX10` window receipts are regenerated (1 chain), and `FX4`'s interactive receipt is retaken (3 December 2026: 13 popup chains, as before; `W0.4` says what its runner needed under pacing). The hardware test judges only when `DXUI_W36_HARDWARE_GATE=1` is set and records evidence otherwise. The skipped-present test allows one wake more than the periods elapsed. Two checks are looser than first written: the failed-present test no longer requires zero wait timeouts, and the out-of-range test requires the timeline to advance a quarter of real time, not half. Not verified: whether a present that returns `DXGI_STATUS_OCCLUDED` queues a frame (never observed here; the rule holds either way); a second display (the pacer follows the compositor's one clock and reads no per-output statistics, as the contract now says); the drain's process-exit guard (not reachable in-process). Not fixed, and older than this item: a host whose controls invalidate every tick without declaring the change for UI Automation gets a whole accessibility build per frame, because the 100 ms rule holds back only incremental, geometry-only successors (121 whole builds a second on a paced test host). Not run: 60 and 144 Hz on a quiet machine. The focus-taking suites ran at closeout (the menu modal loop changed): on 3 December 2026 `Menu` and `NativeTextInput` pass in x64 Release, ASan Debug and Debug under the interactive lease, each on its first attempt; on the way they found a held pointer move that lost its hit result (`W3.7`, corrected) and the `FX4` runner's rule from before pacing (`W0.4`, corrected). Not explained: one 300 s suite timeout after a failing accessibility window test; it also occurs on a base without this item. | The next hardware slot (60 and 144 Hz, judged); `W8.3` for the timeout after a failing accessibility window test; a follow-up that names the product controls whose animation invalidates without declaring its change |
| `W6.1` | Closed unbuilt on its own measurement (25 November 2026). On this Windows build DirectWrite redoes a layout's whole analysis after any change to its box (creating a layout is nearly free; the first metrics read does the work), so `SetMaxWidth` plus metrics costs 0.98 to 1.03 of creating the layout again at 200, 4,096 and 65,536 units, Latin and mixed script, in two runs taken while other builds ran. Independently of that, two of the three families the item names cannot be changed in place: semantic paragraph boxes and v0 chunks are shared with the publication that stays observable during a cooperative preparation. `Label`'s own retained layout is the only eligible one and gains nothing. A width step therefore costs what it did: the whole document is analysed again, and with a line-height multiplier `W7.3` lays 61 chunks at full size (about 5,400 allocations and 17 owner turns). Not measured: DxUi's own cost of applying style runs on the re-create path; the receipt's program is bare DirectWrite. Not planned: keeping a paragraph's analysis across widths (itemization, bidi and shaping through `IDWriteTextAnalyzer`) and redoing only line breaking, which would replace `IDWriteTextLayout` for rich text; and laying fewer, larger chunks when a width step leaves nothing to reuse. | The quiet-machine run of the receipt's program in the next hardware slot (for the record; it cannot reverse a difference of 0%); a developer decision if the width-step cost matters enough for a new item |
| `W7.7` | Built in two rounds, the second after a review of the first. The gate holds on `FX8`: a formula insert reads 0 math fonts (1 per step before), a steady paint evaluates no relative luminance (1,440 on a prose insert before), each edge's connector is one draw call (600 `DrawLine` for 120 edges before), and a preparation creates at most one SVG device context (2 with two pictures before). Two of the item's claims were wrong: a prose insert already read no math font (`W2.3` carries formulas), and `FX8` held no authored colour and one SVG, so it showed neither the luminance work nor the second context. The fixture's document therefore changed (a coloured first formula, a styled first diagram, a second SVG, two phases), and its receipts are regenerated at closeout. Different from the item: the contrast decisions are made at the first paint on a pair of page colours, not at preparation, because colours are bound at paint; their storage is made at preparation, two pairs are kept, and a paint allocates nothing. The font cache owns nothing: it holds weak references to the data that prepared formulas hold, so data is shared across geometry generations while a formula uses it and the thread keeps no DirectWrite factory, collection or face alive; a family with no usable MATH table is read again at each preparation, as before the item. An SVG's strips are planned at every turn from that turn's whole upload budget, so a caller that lowers `maximumUploadBytes` between turns still completes (the first round stalled). Pixels change on purpose: a connector is one path with bevel joins and flat caps, and a dash pattern runs on across the bends; 723 to 755 of 226,720 pixels of the edges tile at 100%, none outside connector pixels in 60 tile rows, and the ink stays inside what the separate segments covered (a miter join would not). Kept in diagnostics builds for the pixel evidence: a switch that draws connectors one segment at a time as before, which the test gallery reads from `DXUI_GALLERY_EDGE_CONNECTORS`. Seen on 2 December 2026: the three tiles this item added to the gallery sheet re-flow every tile placed after them to another fractional position, which changes pixels of ten later tiles (`ComboBox`, a menu, `StatusStrip`, `TextField`) without any change to those controls; the item's sentence that no pixel moves spoke of its own tiles (the row of `W2.4` has the figures). | The closeout receipts of `FX8`; a decision whether the per-segment evidence switch stays after the release |
| `W7.6` | Built in two rounds, the second after a review of the first. Of the item's four parts, two are delivered as written, one differently and one not at all. Delivered: the line numbers and language badges of numbered code fences are layouts shared through one bounded cache per editor (4,096 numbers, 256 badges, `RichTextEditor.codeLayoutCache`), so on `FX8` a prose insert, Enter, an arrow key or a character typed in the fence builds no number or badge layout (2,000 number layouts per insert on the full document before) and a width step builds one badge per language; and the semantic geometry's visible-range queries visit the boxes the paint index returns, not every box. Different: the gate clause of 0 `HitTestTextPosition` calls per visible-range query is NOT MET and cannot be met with this data. DirectWrite's caret tops are not the sums of the line heights (231 of 1,201 lines differ without a line-height multiplier; with one the caret box is the glyph box inside the line), so the sums are only a hint and the query searches the real caret boxes: at most 6 reads on 482 lines, 16 on 65,538 and 26 on 131,074, against one read per line before. Only a layout that preparation marks as stacked is searched (one style, no inline object, no script run, and printable ASCII under uniform spacing); any other steps from its first line as before, which includes semantic paragraphs holding bold, links or code runs. The mark rests on an argument, not on a failing case: with the search forced on mixed-size and fallback-font layouts, 7,057 and 5,185 queries each gave the stepping answer. It assumes the code font itself has the printable ASCII glyphs. The document-level query does the same per chunk, which the item did not name (on `FX8`'s full text at most 34 reads against 178). Not delivered: skipping the clip of a line number that fits. With the clips left out, the incremental-versus-fresh oracle finds one row of a fence's frame one level different on the native host (script `richCodeBlocks`, seed `0x5EED0111`, step 0: 592 pixels in row y=142, 217 against 218); the clip push is the only difference, the Direct2D cause is not isolated, every number is still clipped and no skip code ships. Wrong or loose in the item: a number's clip is its fence's frame, not the gutter; a badge layout's width follows the document's, so its key holds the width, not the language alone; the Source-mode callers the item names reach the document-level query, not the per-layout one. A cache hit spends no layout of a turn's budget; the turn stays bounded by its block steps (at most 64 numbers placed in a turn of 64 steps on a 2,000-line fence). The cache holds the one DirectWrite factory its layouts were made by, also after the registry's drop emptied it, until the geometry is cleared. The receipt's before and after tables were measured before `W7.7` changed the `FX8` document; the gate numbers were checked again after it and did not move. Not rerun by the worker after the rebase onto `W3.6` and `W7.7`: Release and ASan Debug (the conductor's verification of the tip runs them). | The closeout receipts of `FX8`; the clip skip only if a later item explains the one-level difference in Direct2D (no item holds it) |
| `W3.7` | Built on a design agreed before any code. On a paced window host a client pointer move is dispatched at once while the host holds its frame credit and owes no frame, so an idle window gains no latency; a move that arrives while a frame is in flight is kept, merged with later ones, and dispatched once at the start of the next paced frame, before any `Tick`; a second move that arrives before the first move's frame has rendered renders that frame first. On WARP 240 moves gave 6 dispatches and 6 presents. Different from the item's wording: the guarantee is at most one frame-owing dispatch per presented frame from moves alone. A move that changes nothing visible owes no frame, so a run of such moves is dispatched one by one (counted apart, one hit test each, no paint). And any other input or scheduled wake that falls between two frames dispatches the pending move early, to keep the order of events, so two dispatches can precede one present; no deterministic test exercises that case. Rules the item does not name: buttons, wheels, keys, IME, capture, focus, activation, modal loops, hiding, pointer and touch messages, every scheduled wake and every synchronous render whose caller reads the result dispatch a pending move first; `WM_SETCURSOR` does not, so the cursor follows the latest point while hover may lag it by less than a frame; reads of hover state and programmatic capture dispatch nothing. The host never renders from inside a handler that pumps messages (it now counts its nested message frames). A pending move always has a wake: the armed wait, the paced frame, or a posted message with an identity that is never reused, used when the swap chain is released under it; under a stalled compositor it is dispatched at the first 250 ms timeout without a present; a detach drops it. Unpaced, hidden and zero-sized hosts dispatch every move at once, and the embedded host is unchanged. A new trace event, `InputDispatched`, carries the arrival of the first move a dispatch absorbed, and the hardware verdict is taken from it, so the wait this item adds is counted. A move that waits loses the hit result its cursor query cached and is hit-tested again at dispatch. Existing tests that sent a move and read hover in the same step now wait for the frame in flight first (five places, none weakened); the window fixture runner takes the credit before each step's input, so the committed fixture receipts lack the new counters until closeout. `ControlHost` gains data members again. Wrong in the item: "input to present is not measured" (`W0.8` measures it; only the dispatch event was missing). Not judged: input to present within one refresh interval at p99 at 60 and 144 Hz (`G8`); at 120 Hz on a loaded machine the p99 from the first absorbed move was 6.62 ms in Release and 8.20 ms in Debug against 8.33 ms. Not met as written: `FX2` on hardware, because `FX2` has no window-host form; the native measurement runs on `FX3`'s grid. Not sent by the tests: pointer, touch, gesture and non-client button messages (a forged one reaches `DefWindowProc` or starts a modal loop). Not run: the focus-taking `Menu` and `NativeTextInput` suites; a menu popup routes pointer moves through the menu controller before the host, and only those suites exercise the rule inside the modal menu loop. The focus-taking run of 2 December 2026, the first since this item landed, found a defect of the item and it is corrected (one commit): a move held while a frame is in flight lost the hit result made for its cursor query, because the pointer event ended when the move was held, so the held move walked the tree again (`TestPointerHitRealInputReusesTheCursorQuery` of `W2.9`, in the `Menu` suite, failing alike in Release, Debug and under ASan: 2 hit tests and 0 reuses for a held move at the same point and revision). A held move now carries its event's hit result and is dispatched in an event of its own with it; merged moves keep the latest move's; the reuse key is unchanged, so a change in between still costs exactly one more walk. After it every step of that test gives 1 hit test and 1 reuse, with 9 of 12 steps held, and a new test without real input shows the held, the merged and the changed case (1 and 1, 2 and 1, 2 and 0). The item's own tests had rendered and retired a frame after every move and so never met a held move. Proofs: the `Menu` suite in Debug, 130 of 130 in 125 s; `Rendering` 156 of 156 and `WindowHost` 291 of 291 in Debug with 0 verifier mismatches; the pointer-hit and pointer-pacing tests under ASan; `NativeTextInput`, `MenuResources` and `MenuResourceScaling` in the three configurations before the correction. With the correction, on 3 December 2026 and on an untouched desktop: `Menu`, `NativeTextInput`, `MenuResources` and `MenuResourceScaling` pass in x64 Release, ASan Debug and Debug under the interactive lease, each on its first attempt. The fixture receipts were taken again on 2 December 2026 (`W9.5`). | The hardware slot at 60 and 144 Hz with `DXUI_W37_HARDWARE_GATE=1`; a decision whether `FX2` gets a window-host form |
| `W8.3` | Built as the item describes, and the gate is met in Debug, Release and ASan Debug: on `FX12`'s 10,000-control form with one client a build makes 0 label-lookup walks, 0 `dynamic_cast` and 0 text copies (the reads before the item, kept behind a test seam, make 6,000 walks, about 6 x 10^7 casts and 4,000 copies), and 100 wheel notches on `FX3` make 0 whole builds and re-read at most 1 record each. Release, WARP, one client: a whole build of 10,000 controls takes 7.1 to 10.0 ms (1,453 ms before) and an incremental frame 3.6 to 4.2 ms (518 ms before); a record's core is 376 B (936 B before) plus one part per kind of content. Rules the item does not name. A scroll is a mark of its own: a `ScrollPanel`'s offset recomputes the scroll scopes and shares every record and rectangle, a `Grid`'s or `Tree`'s wheel scroll re-reads that one record and the rectangles, and either is published at once, never held by the 100 ms coalescing of geometry-only publications. A client's bounding rectangle, hit test and offscreen state are resolved through the scroll scope when they are read. An incremental publication never reads more of the tree than a whole build: a layout that moved every control read 10,154,911 children at 10,000 controls by searching upward and reads 4,031 now (`accessibility.pathChildReads`), which was most of an incremental frame's cost. Each library control class records its kind in a padding byte of `Control` when it is constructed, by a constructor call or by a storage-free tag member declared in the public header; a class derived outside the library carries the kind of the library class it derives from, as the type tests did. Wrong in the item: a build made about 6 x 10^7 casts, not 5 x 10^5. Changed outside the item: the wheel and scroll invalidations of `Grid`, `Tree` and `ScrollPanel` are declared; the `W8.2` coalescing test, which failed once under load, no longer depends on wall time. The suite timeout after a failing accessibility window test is explained and not fixed: `Require` ends the process with `std::exit` while a window host is alive, the failure host's destructor then finds its process hooks busy, reports a contract failure, writes a minidump and raises a fail-fast exception. Which of those steps stalls for 300 s under load is not shown, and every test that fails a `Require` while a host lives takes that path. Not done: a native window host still builds the whole window after a handled wheel message; one undeclared invalidation was found (a `Button`'s hover repaint, which makes `FX12`'s first wheel notch a whole build) and the other animating controls were not surveyed here; the kind is not merged with `W4.10`'s paint kind; no ARM64 build. Not rerun by the worker after its last two rebases: the Debug suites other than `Accessibility` and `Embedded`, and ASan (the conductor's verification of the tip runs them). An independent review found no defect in what UI Automation clients observe and six points, closed in a second round. A whole build no longer reads below a hidden control unless a name needs a label from there (2,001 children read before, 0 when every control is named). Scrollbar gestures of `ScrollPanel`, `Grid` and `Tree` publish as scrolls (1 to 3 whole builds per gesture before, 0 now); `Grid` and `Tree` keyboard navigation moves focus or selection and is left out. Overlay content of a `PopupLayer` inside a `ScrollPanel` is no longer clipped to the panel's viewport for UI Automation, a defect older than the item; an open `ComboBox` popup still is. The snapshot's reported bytes equal what the heap frees (106,475 B exactly in Release; 82,992 reported before). A read of a part a record lacks allocates nothing. Kinds set by tag members run in the consumer's code, so a module built against revision 5 headers makes `ScrollPanel`, `ProgressBar`, `RadioButtons`, `ThroughputGraph` and `RichTextEditor` objects without a kind: the upgrade guide says every module is rebuilt. | `W9.7` for the snapshot's residency; follow-ups: the exit path of a test that fails while a host is alive, the animating controls' undeclared invalidations, the whole build after a native wheel message, an open `ComboBox` popup clipped for UI Automation inside a `ScrollPanel`; a developer decision whether the library sets the kind itself when a control joins a host |
| `W4.7` | `W4.10` had already built the region painting this item describes; what the gate still needed is built here: a caret's blink flip adds only the caret's ink to the paint region, for `TextField`, an editable `ComboBox` and `RichTextEditor`, on both hosts (a window host still paints whole frames until `W4.9`, which will present that rectangle). On embedded `FX1` a flip paints 40 pixels in the editable field (12,388 before: the field's extent) and 17 in the 64 Ki-unit multiline field (480,000 before: the whole view), each within the gate's bound of the caret's ink plus 2 pixels; 400 flips across 25 editor states at 100, 150 and 200 % and at 150.5 DPI stay within it, and the frame verifier finds no difference. NOT MET as the item words it: at most 2 `Paint` executions per hover frame on `FX5` (8 measured, 4 per rectangle, which meets `G2` as restated after `W4.10`). Where the ink is not known (an open `ComboBox` popup, an editor never painted focused, a class derived from a library editor, a rich editor focused on a rendered element) a flip falls back to the control's extent. Everything that moves or resizes the caret repaints as before; selection and focus changes still repaint the whole view. Read by the worker: the gate's "+ 2 px" as 2 pixels added to each dimension of the ink's bounding box. Not explained: the first 530 ms advance of the test clock did not flip the caret, so the tests advance in 100 ms steps, as `FX1` does. The Debug suites were last run in full before the final rebase. | The closeout receipts of `FX1` (pixels painted per flip change); `W4.9` for the window host |
| `W6.3` | Its corrections of 1 December 2026 passed the proof round of the merged tree (every suite in Debug and in Release and 13 suites under ASan on `d7c184a3f`, then `Rendering` and `WindowHost` again in the three configurations on `fa251cf95`, after the last correction of `W9.2`). Built, and every gate clause is met since the follow-up of 30 November 2026; reviewed independently four times (29 and 30 November 2026) and corrected four times; the fourth review proved a use-after-free and three other points in the third correction, corrected on 1 December 2026 (the end of this cell). A preparation pass enters only subtrees that hold pending work (one flag byte in `Control`'s padding; a `PageHost` is recognised by `W4.10`'s paint kind, with no type test in the walk): on `FX12` a same-size `Label` text change visits 1 control per step (1,205 before) and runs no ancestor arrangement (3 arrangements and 107 arranged children before). A layout-affecting property assignment no longer invalidates its ancestors at once: the control waits in a queue of at most 64 per host, resolved before the next preparation and before any measure is read, by re-measuring it under the constraints the current layout consumed from it. If the results are unchanged the propagation stops there; otherwise the parent is checked the same way, level by level, which the item does not ask for (16 measures against 16 on a size change, 4 against 16 on a same-size change). A `FlexPanel` child arranged at a declared size on both axes is a layout root. Direct `InvalidateMeasure`, visibility, attach and reparent, flow, density and DPI stay eager, as do detached controls. `FlexPanel` checks its children once per pass, and a `Label` keeps its prepared layout on a move: 1,000 moves of typed `Label`s create 0 text layouts (1,000 before). The `FX11` clause was NOT MET when the item was built and is met since a follow-up commit of 30 November 2026: a `Tree` expand creates 6 layouts, its 6 new rows and all in its first frame, at 30, 60, 144 and 240 Hz on both hosts, with `W9.5`'s region release on and off (16 to 104 with the old computation, on the same binary through a test seam); a collapse creates at most 7, the rows that slide into view and the chevron's other glyph (6 to 97 before). The cause was not a layout invalidation: `W2.1`'s host layout table keys a layout by its box size, and the `Tree` built a sliding row's text box as the difference of two moved positions, so the same row landed on neighbouring floats (one string at heights 27.9999962, 28 and 28.0000038), each a new key; shown by a trace of every miss of the table on `FX1`, `FX3`, `FX5`, `FX9`, `FX11` and `FX12`, where only `FX11`'s `Tree` phases had such misses (370 of 479 on the embedded host). The `Tree` now draws a row's label, icon, badge and expander glyph at the row's moved place with the box size the row has at rest, through an internal origin-and-size form of the host text draw; the table is unchanged (no rounded key) and no public API was added. Pixels: `FX11`'s 60 Hz expand and collapse, sampled at 25 fixture-clock times each at 100, 125, 150 and 200 % on both hosts, differ from the old box in 0 pixels in all 50 frames (37 to 41 of them move); a `Tree` moved over 60 fractional positions differs in 0 and creates 4 layouts then none (37 more with the old box); the gallery's `Tree` and `Grid` tiles are identical (60 of 60). That an unsampled time cannot differ is inferred, not shown. No other phase of those fixtures changes its layout counts. Not covered: a `Tree` moved sideways to fractional bounds still takes its text width as a difference (no fixture does this). Seen once in that commit's Debug run and passing in every rerun: `TestWindowHostKeyboardMessageKeepsActivationCharactersWithTheirOwner` (`WindowHost`), which touches none of the changed code; that it is desktop input from other runs is inferred. Wrong in the item: plain `Label`s already created no layout on a move since `W2.1`; only typed and mnemonic ones did. No public API was added: a declaration that a control's size never depends on its content is left to the developer. The first review proved four defects in the first build, each with a test that fails on it, and found two more points by reading; all six were corrected. (1) A flip to wrapping after a resize stayed on one line (a `Label` kept 441.9×17.3 where a fresh tree gives 150×69.2): a cache slot filled while the control did not depend on the maximum answers every maximum but stores only the first; such a slot now refuses the cutoff once the control depends on the maximum (`Label`, `Button`, `Checkbox`, `TextField`). (2) A control moved to another host lost its next queued assignment (41.4 DIP against 363.3): an entry now acts only on the host the control is attached to. (3) After an application's own `Measure` of a `FormField`, a label edit stopped below `FormPanel`: the rule is now by class, a control is a cutoff point only when its parent is exactly `FlexPanel`; `FX12`'s figures are the same before and after this narrowing. (4) The check measured every recorded width (40 measures against 10 eager over four widths): each cache slot now records which computation of its parent read it (ids and one byte in the slot's padding, still 32 bytes), the check re-measures only the slots the current layout uses, and a cutoff drops every ancestor slot it did not check. (5) A control whose content preparation failed keeps its mark, so every pass visits it again, as before the item. (6) The Debug verification (`DXUI_LAYOUT_VERIFY`) compares more and fails the test that produced a mismatch. The second review found every path without a failure in it sound (its own randomized test and 46,000 further steps of the item's) and proved two defects on failure paths of the record-keeping that correction (4) added, both corrected under one rule: records are erased before the computation that replaces them, so a computation that ends without its result leaves nothing servable that rested on them, on every exit. A container whose measurement failed (text over the budget) answered a later `Measure` at an earlier width with a size from before a child's edit (44.6 against 84.6): the replaced slot is now dropped on every exit that stores nothing. An owner whose arrangement failed kept its old geometry after a later content change, against the contract ((0, 10, 800, 27.3) against (0, 10, 700, 27.3)): an owner whose latest arrangement did not succeed is marked, nothing below a marked owner is a cutoff point, and a check with nothing to check no longer counts as unchanged. Also from the second review: the verification cancelled a mouse capture that the pass without it keeps (before the item the capture was kept too; the verification's whole layout now runs no input check); it reported 0 mismatches where its own fresh layout had failed (such a pass now counts as "not verified", a total of its own, and restores the host's failure counts); and the sentence that the check measures no more than the eager pass was false (110 against 100 in a chain of four panels): the check now takes each group least recently used first, and chains of 1, 2, 4, 8 and 16 run 10, 30, 100, 360 and 1,360 measures, the same as the eager pass, stated as measured and not as a guarantee. A defect nobody had reported was found while testing re-entrancy and is corrected: a longer text assigned from inside a `MeasureOverride` settled at the old width (800 against 700); which change cures it is inferred. The randomized twin-scene test (pruning on against off) now includes failure steps and, after every step, measures every `FlexPanel` at four constraints in both worlds; it fails on the first corrections for both failure defects and agrees over 16,750 steps in Debug and 8,000 in Release. One divergence it found in Release (stale children in the eager world only, after a failure that only the eager pass met) was removed by changing the test, not the library; that it was an effect of the test's failing control, which is no layout input, is the worker's inference. A queued assignment in a popup host stays with that host (tested; it passed before too). With the verification on, thirteen Debug suites count 0 mismatches (15,099 verified passes in `Embedded`) and 190 not-verified passes, all in the new failure tests. One existing test changed in the first build (`TestFlexCacheInvalidationAndCompositeBounds` counts the resolution's measure). `FX12` gains a last phase, `move`; its receipts predate it, and its gate figures are unchanged by both corrections. Not run after the second corrections: ARM64; ASan `Rendering` to its end (stopped by another item's known timeout); the thirteen-suite verification on that commit's binary. Seen once during the first corrections and not explained: `TestRichTableMeasurementsAreNeverStale` (`W7.5`) failed in one ASan `EditorControls` run and passed in every later run; it is with the `W7.5` review. The third review (30 November 2026), of the second corrections only, proved two defects and rejected two statements; all four are corrected in a third correction of 30 November 2026, which the fourth review examined (the end of this cell). (1) A text assigned from a content-preparation callback during a pass was never laid out: a `Label` stayed 30.8 DIP wide where the eager pass gives 232.8, and the view reported nothing left to prepare. Cause, shown: the end of the walk replaced the request the queued assignment had made with what the walk itself had found pending. The rule now: the host counts the assignments it defers, a pass during which one was deferred ends not prepared and asks for the next pass, and the walk resolves the queue before it decides which child to enter. Compared with the eager pass over four turns, with the assigning control before and after the `Label`'s branch: an assignment from a content preparation, a size callback, an application owner's `PrepareIntrinsicLayout` and a paint reaches the eager bounds after the same turn on both hosts, as does one from an animation tick (embedded host; not tested on the window host) and from a UI Automation Invoke (window host; not tested on the embedded host); one from a `MeasureOverride` is laid out one turn sooner than the eager pass. (2) One owner whose layout failed turned the Debug verification off for the whole tree: 0 verified and 2 not verified where the same scene without that owner gave 2 mismatches. A failed owner now excludes only what it places (its descendants' bounds and slots and its own content size); its own bounds, its ancestors and everything else are compared, a control whose slot cannot be measured again is excluded the same way, and the runners print the excluded owners as a total of their own. A stale `Label` is reported with the failed owner as without it (3 mismatches each). (3) The change made to the randomized test after the second review was too lenient: ending the test control's failure with an assignment laid every owner above it out again, so a failure that ends silently, followed by an edit elsewhere below the failed owner, was no longer tested. The failure ends silently again, and an owner that failed in exactly one world, with the step's edit not below it, is invalidated in both worlds; an owner with the edit below it, or one that failed in both, gets nothing and stays compared. With the owner mark taken out of the library on purpose the test fails 28 steps (the failing operation only) and 9 (all operations) over 5 seeds of 300 steps, as it did before the lenient change; on the correction it agrees over 17,000 steps in Debug and 8,000 in Release. That the Release divergence was an effect of the test is now shown, where the sentence above calls it an inference. (4) The cause stated for the re-entrancy defect was false. With the five changes of the second corrections taken out and one put back at a time, the owner mark alone cures it and so does the rule that a check with nothing to check does not count as unchanged; the dropped slot, the least-recently-used order and the suspension of the consumer's computation do not. Nothing needs the suspension, and it is removed. Also from this round: after an application's own measure of the root at another width the check makes one measurement more than the eager pass (11 against 10 over ten edits), which the contract now states, with a test that holds the bound of one more per such measure. With the verification on, thirteen Debug suites count 0 mismatches on the correction's own binary (`Embedded` 15,101 verified passes, `Rendering` 2,881, `Control` 1,891, `EditorControls` 1,422); the 126 not-verified passes and the 71 excluded owners are all in `Control`. `FX12`'s figures are unchanged. The correction was built and proven on a base older than the follow-up commit of 30 November 2026 (the whole Debug list with the tooling tests, six ASan suites, four Release suites): there the `FX11` expand creates 16, 29, 61 and 104 layouts with the correction and without it, the figures of before the follow-up. On the merged branch the `FX11` figure and the whole lists are owed to the full verification. Inferred, not shown: that excluding a control whose slot cannot be measured again never hides a real difference outside its subtree; why the animation tick does not run on the hidden test window. Not run: ARM64; ASan and Release beyond those suites. The fourth review (30 November 2026), of the third correction on the merged branch, was cut short by a shutdown. It confirmed that the merged branch builds and gives the figures above (`FX11`: 6 layouts per expand at 30, 60, 144 and 240 Hz on both hosts, in Debug and Release; `FX12` as recorded), and it proved four points, all corrected on 1 December 2026 (the last paragraph of this cell). (1) A use-after-free, shown under ASan and introduced by the third correction: a `MeasureOverride` that the check runs inside the walk's queue resolution clears the root, and the walk then reads the freed control before its own lifetime check; with layout scopes off the same scene is clean. (2) One extra preparation turn: with a plain `Panel` root, an assignment from a content preparation into a later, an earlier or a hidden branch takes 2 turns against 1 for the eager pass, with equal bounds. The count of deferred assignments causes it (without its effect the later and the hidden case take 1 turn); it is not an endless loop. (3) The sentence and the test bound "one measurement more per application measure of the root" are false: the extra is one per level of the chain, 11, 32, 74 and 158 measures against 10, 30, 70 and 150 for chains of 1, 2, 4 and 8. (4) The verification's new exclusion hides a stale `Label`: when the owner's whole layout goes over the text budget, a `Label` 30.8 DIP wide where 420.8 is right gives 0 mismatches, and 4 with short texts. False sentences: that the eager invalidation leaves the owner pending and asks for another pass (false with a plain root), and that the next pass lays the assignment out (the walk lays an unreached branch out in the same pass). One mutation is detected by no committed test: with the effect of the deferred-assignment count removed, all 31 tests of the item pass, and the review found no scene that needs the count. Found sound: randomized twin scenes with assigning callbacks, 0 wrong steps of the pruned pass over 10,000 steps in Debug, 8,000 in Release and 2,400 under ASan; assignments from inside the check at depths 1 to 3 equal the eager pass; the cost with n assigning controls is linear and equal to the eager pass. Seen once and not this item's: the eager layout itself left a `Label` stale (one seed, its first step). Not done: the suites under the Debug verification, a nested preparation, a deferral on another host during a pass, the queue's limit reached during a pass. The fourth corrections (1 December 2026, two commits with two formatting commits, not reviewed again; one of the two is a defect fix of its own). (1) The use-after-free is gone: the walk keeps no pointer across a call that can run application code; it checks lifetime, root and host after each resolution, child visit, page-bounds sync and outgoing page, and a measure-revision read resolves only entries at or below its control without running the cutoff checks (that read was a second use-after-free, shown under ASan when the old behaviour is put back). A test of 180 scenes (nine callbacks, ten tree changes, two kinds of root) is clean under ASan and differs from the eager pass in 0. (2) The count of deferred assignments was needed after all (without its effect a `Label` stayed stale under a plain root when a branch followed the assigning one; the 31 tests of the item did not make that width visible) and is replaced by one rule that the pruned and the eager pass share: a measure invalidation raised during a pass is never lost; when the walk ends, a control invalidated during it that the walk did not lay out makes the host take another turn. Turns with scopes on and off: an assignment into an earlier branch 2 and 2, a later branch 1 and 1, a hidden branch 1 and 1, a `FlexPanel` root 2 and 2. Over 17,000 steps of randomized twin scenes with assigning callbacks: 0 wrong, 0 with more turns than the eager pass. (3) That rule is also the fix of a defect of the eager pass, older than this item and landed as its own commit with its own fragment: text assigned during a preparation pass into a branch the pass had already left kept its old width under a plain `Panel` root, because the pass overwrote the request raised during it. The overwriting line exists on `origin/main` (`src/Controls/DxUi.Controls.cpp:2591`) and on `origin/maintenance/api4` (line 2444). A callback that assigns on every turn ends at the limit of 16 turns under a plain and under a `FlexPanel` root alike. (4) The cost sentence and its test bound are corrected to what is measured: one measurement more per level of the chain (11, 32, 74 and 158 against 10, 30, 70 and 150; with wrapping rows 11, 32, 94 and 218 against 10, 30, 90 and 210). (5) The verification's exclusion is narrowed: below an owner that failed, an intrinsic owner that succeeded in both passes and kept its bounds is compared again, so the review's stale `Label` in a row gives 2 mismatches (0 before); a `Label` that the failed owner places directly still gives 0, which the contract states as the limit and the twin comparison catches. (6) The false sentences are rewritten. Eight rules were each removed in turn and each is caught by a committed test (two of them by ASan). Proofs on the corrected commits, whose tree is the landed one apart from this plan (x64): 30 named tests in Debug and under ASan with no report, the longest 59.3 s; the `Control` suite in Debug with the layout verification on: 3,523 passes verified, 0 mismatches, 19 not verified, 210 owners excluded; in Release `FX11`'s expand 6 layouts at every rate and its collapse 7, `FX12`'s value step 1 measure and 1 preparation visit per step (4 measures over 4 steps against 16 with scopes off; 4 visits against 4,820, and against 48,092 on the form of 10,000); `validate.ps1`. Not run: the six-suite run with the layout verification on; the whole lists. | The closeout receipts of `FX12`; the developer's decision on a containment declaration. Not carried to `maintenance/api4`, by the developer's decision of 2 December 2026: the fix for text assigned during a preparation pass |
| `W0.9` | The receipt exists with its four parts on WARP and on the RTX 5080, for `FX5` and for `FX1`'s multiline page as the text-heavy page (`FX8` runs only embedded). What a consumer relying on the default (`HwndSwapChain`, reached through `Attach(HWND)`; a menu popup already names composition) would see change in composition mode: text is grayscale where it is ClearType today (49,242 of 53,548 text pixels are colour-fringed in HWND mode, none in composition; 2.6 % of `FX5`'s pixels and 11.3 % of the text page's differ, nearly all of them text); areas the application does not paint are transparent where they show the window background today (85,636 pixels on `FX5`); during a live resize the old frame keeps its size beside a gap, where HWND mode stretches it; a child window shows its parent through its transparent areas; and the first presented image after a restore from minimized was stale in 2 of 4 runs (0 of 4 in HWND mode). Rounded edges match to one level, every work counter of a full frame is identical, and memory is the same (whichever mode runs first in a process pays the growth). Not judged: all timing, the machine being busy; one command takes it on a quiet machine. Simulated: the DPI change (`WM_DPICHANGED` delivered to the host). Not run: a monitor move that changes DPI and a remote session (manual steps in the receipt). Occlusion was never reported for the off-screen test window, so neither mode exercises it. The receipt's input hashes were taken before its sources were reformatted. `FX5` gained a window-host form that only this comparison uses. Not run by the worker: the full Debug suites. Run in them, the comparison failed in about 1 of 3 `WindowHost` suite runs and never alone (0 of 11): its three reads of the presented image, over black, white and the window background, were single reads and could still show the previous backdrop. Since 27 November 2026 each read can retry for up to 30 compositor frames. The original 85-run replay needed at most two reads and every run passed. The 3 December calibration requires exact premultiplied components over black and white. It accepts both adjacent channel values only where the themed backdrop contributes a fractional value and reports rounding-only pixels separately. Not explained: once in 44 runs before that correction the comparison's guard refused an activation or a focus move; the test now prints which window when it happens. | The hardware slot for the judged timing (`./performance-presentation.ps1 -Adapter Hardware -Judged`); the two manual cases; a look at the stale image after a restore in composition mode (`W9.2`). Decided by the developer on 2 December 2026: the default mode stays `HwndSwapChain` (`A5`) |
| `W2.4` | Its corrections of 1 December 2026 passed the proof round of the merged tree (every suite in Debug and in Release and 13 suites under ASan on `d7c184a3f`, then `Rendering` and `WindowHost` again in the three configurations on `fa251cf95`, after the last correction of `W9.2`). Built with two decisions of the developer (under the item) and one clause not met. Device stack: the item's "borrowed device" was not built; the thread's native device stack stays alive while an `EmbeddedHost` is attached, so across eleven embedded-only menu sessions the second to the eleventh create no device (about 105 ms each on hardware before), and `DxUi::ReleaseRetainedNativeDeviceStack()` gives the memory back (additive). One render per menu open: the frame presented before the show is kept when nothing changed (the show's `WM_SHOWWINDOW` and first `WM_SIZE` invalidated too, not only the `InvalidateRect` the item names). Popup surfaces are retained: shadow masks and effects, clip geometry, gradients and, by the developer's decision, the backdrop blur as a bitmap made once per open (again on a new capture and on a blur-radius, DPI or device change), so a steady frame of a blurred popup creates nothing and runs no blur and no shadow pass. That bitmap differs from the per-paint blur by one level on some pixels (a real `ComboBox` list: 27 to 419 pixels under Mica and 85 to 1,307 under Acrylic at 96 to 192 DPI); `Solid` popups are bit-identical, and no gallery tile changes, every gallery theme being `Solid`. The reason for accepting it is a finding on `W4.10`: Direct2D's per-paint blur depends on the paint clip, so a region frame over a blurred popup did not equal the whole frame (12 pixels under Mica at 96 DPI, 214 under Acrylic at 144 DPI); with the bitmap it does. NOT MET: a `Solid` `ComboBox` list over content still runs its 2 shadow passes per steady frame, from retained objects; no retained form keeps `Solid` pixels exact there, and that shadow too depends on the region clip (6 pixels of one level at 96 DPI in one corner case, older than this item). A popup's backdrop does not follow content that changes behind it, as before; the contract and the documentation now say so. The `G1` receipt is no longer a base for the `ComboBox`, `Menu` and `MenuBar` gallery tiles: 35 of 45 already differed before this item, some by one pixel of width, and which change moved them is not identified; the gallery comparison therefore used a fresh capture of the base (135 of 135 identical). The `FX4` interactive receipt is retaken (3 December 2026, `W0.4`): one render per real menu open, and its ten sessions create no Direct3D, Direct2D or composition device (1 swap chain and 1 device context each); the `Menu` suite passes in x64 Release, ASan Debug and Debug. Not shown by that run: a moved menu's recapture (the receipt counts no backdrop capture). Not run: ARM64. The independent review (1 December 2026) found no stale popup image, no use after release and no growth caused by the item. Stale image: a steady frame drawn from what an open `ComboBox` list retained equals a frame drawn after everything retained was dropped, in 36 of 36 cases (`Solid`, Acrylic and Mica, each with 12 changes made while the list is open: accent and overlay colours, dark to light, high contrast on and off, the keyboard highlight, replaced items, DPI 96 to 144, the target shrunk and grown back, a replaced device), in Debug, Release and under ASan. A theme, text or enabled-state change after the frame made before the show makes that frame not current. Seven mutations of the retention (the open's epoch ignored, gradient colours not keyed, the mask's shape not keyed, a device change ignored, the stack never kept, the pre-show frame never kept, the blur made on every paint) are each caught by a gate; under the first, one test of the item waits without a bound and fails only by the watchdog. Lifetime: 300 popup-like sessions of 8 sizes under an `EmbeddedHost` create 0 devices after the first and keep exactly one stack; a `ComboBox` closed at every session keeps 0 entries and an open one at most 11 (3.4 MB at 192 DPI); destroying or detaching a view with an open list is clean under ASan. What the review proved false: the cost of the kept stack. The contract and the receipt gave 15 to 19 MiB of private memory and about 8 MiB of video memory, from a standalone program that does not use the library; in the library, on the RTX 5080 in x64 Release (three runs), the stack holds 41 to 43 MiB private, 8.7 MiB dedicated and 1.6 to 1.8 MiB non-local while no popup is shown, and `W9.2`'s trim does not lower it; the explicit release and the last `EmbeddedHost`'s detach return all of it. With that figure the developer decided on 1 December 2026 that the kept stack is released after it has been idle (under the item); it is built (the last paragraph of this cell), with the corrections of the cost figures, of the sentence that a kept stack is released on device loss (nothing listens while it is idle), of three comments that describe the design of before the developer's first decision, and of the unbounded wait. A first finding of the review, that popups of many sizes leave 64 MiB behind, was withdrawn by its own second measurement: with one configuration per process the code of before the item grows as much (WARP: +105 to +108 MiB with the retention and +116 to +118 MiB without, after 1,500 sessions that each change the view's size and DPI; RTX 5080: +326 MiB and +325 to +331 MiB, level from session 300 on). Seen outside the item: that growth itself, which a separate investigation of the same day attributes to the graphics driver (a program without the library grows the same, +328 MiB on the RTX 5080; the driver's pool of released textures, emptied by a present or by `IDXGIDevice3::Trim`; local branch `ej/festive-saha-a75602`, not checked here). The live bytes of the process heaps stay within 3 to 9 MiB, so it is outside the heap blocks the process holds; no call of the library returns it (`ID2D1Device::ClearResources`, the registry drop, a replaced device, destroying the view); releasing the application's own Direct3D device returns the video memory and not the private bytes; that it is the driver's or WARP's own pooling per target size is inferred. Not reached, and needing the announced interactive run: a real `MenuPopup` (the receipt's figures for `G10` and for one render per open come from a popup-like window, as stated above); also not reached: blurred and cleared-surface popups under region frames on a window host, device loss while a native popup is open, ARM64. All pixel comparisons of the review are on WARP. The release after idle (1 December 2026, one commit, with the corrections in a second; not reviewed). A kept stack is released 30 seconds after the thread's last native host or popup detached, on a thread that dispatches messages: one one-shot deadline on the thread's animation dispatcher, the existing source of deadlines on a native UI thread, armed when the last native detach leaves a kept stack and cancelled at a native attach, at the explicit release, at the last `EmbeddedHost`'s detach or destruction, at the registry drop and at thread exit; nothing is armed when no stack is kept. No public API is added; the idle time is an internal constant with a test seam. On a thread that does not dispatch messages the deadline never fires and the stack stays as before, which the contract says. Measured on the RTX 5080, x64 Release, three runs: the kept stack holds 60.0 to 60.4 MiB of private memory, 8.7 MiB dedicated and 1.6 MiB non-local above the level of before the session; the idle release returns 40.1 to 40.9 MiB private and all of the video memory (the 19 to 20 MiB that stay are not itemized; that they are other state of a first popup is inferred). Attach to first frame, window creation included: 101.2 to 102.3 ms after an idle release against 4.9 to 6.0 ms on a kept stack. Sessions closer together than the idle time still create no device, so `G10` keeps its meaning for those. Eight tests (released after idle; a reopen before the deadline, 0 devices over eleven sessions; a reopen after it, exactly 1; a native host alive, never released; a pending deadline at the explicit release, the detach, the destruction and the registry drop; a deadline that fires at a native attach; one arming per idle period; the memory on hardware) each fail with the arming removed, and four of them with the cancellations removed. Under ASan the memory test judges video memory only, because the sanitizer's quarantine keeps freed blocks (39.6 of 107.6 MiB of private bytes came back there). Proofs: the new tests, the six existing device-stack tests, the two popup-show tests and four idle tests in Debug and under ASan with no report; the memory test in Release, 3 of 3. Not run: the `WindowHost` suite as a whole; a test of thread exit with a pending deadline (safe by reading). Found on 2 December 2026, by building ten commits and capturing three tiles at each (x64 Release, WARP): what moved the `ComboBox`, menu, `StatusStrip` and `TextField` tiles is not a change of those controls. The commit of `W7.7` that added three tiles to the gallery sheet (`8342715e3`, 24 November 2026) placed them before the later tiles; a tile's width on the sheet is not a whole number of pixels, so every tile after them lands at another fractional position and its edges fall on other pixels (a closed `ComboBox`: 717 pixels at 100%, the tile's size unchanged; `StatusStrip`: 1,081; a focused `TextField`: 38 pixels by one level). Each of the three tiles takes exactly two values over the branch, the old one up to the commit before and the new one from that commit to the tip; that the re-flow is the cause is read from the diff and the sheet's flow code and was not confirmed by building that commit with the old sheet. Against `main`, in the five themes at four scales, the branch changes 13 existing tiles and adds 3; two captures of the branch are byte-identical. | `W5.12` for a backdrop that follows content. No longer open: the focus-taking run with the `FX4` receipt (3 December 2026); which change moved the `G1` tiles (the sheet's re-flow by the three tiles `W7.7` added, see the cell on the left); the region rule for the `Solid` `ComboBox` shadow, since `W4.9` grows the paint region to the shadow (a region frame over it equals the whole frame, 4 frames verified under ASan) |
| `W3.4` | Ticked on 1 December 2026 after the proof round of the merged tree (every suite in Debug and in Release and 13 suites under ASan on `d7c184a3f`, then `Rendering` and `WindowHost` again in the three configurations on `fa251cf95`, after the last correction of `W9.2`); what follows is the record up to that tick. Not ticked since 1 December 2026, when a reading of the corrections proved a stale first frame after a window is shown again (the end of this cell); corrected the same day, and ticked again after the correction passes the proof round. Built on a design agreed before any code, validated by a second worker after a shutdown, then reviewed independently and corrected on 28 November 2026. Neither gate clause could fail as written: on `FX11` the slid-out page is destroyed when its slide ends, and `FX9` runs with reduced motion and a fully expanded `Tree` whose rows are not controls. `FX11` therefore gains a phase (`unseen-60hz`: a loop and a transition scrolled out of a `ScrollPanel`), and the `FX9` clause is proven in `Tree` tests. What is built: library motion is tagged with whether it loops and when it settles; while its control cannot be seen (hidden, or its painted extent outside every viewport and the view by `W4.10`'s mapping, unknown counting as seen) a transition gets one `Tick` at its settle time and a loop none, and the frame that shows it again ticks it before painting, in the native render and in the embedded preparation. "Phase computed from the clock" was false before the item for `ProgressBar`, `ThroughputGraph` and the `Button` disclosure chevron and is true now. The chevron's 100 ms step clamp is removed: on a window the host clock already caps a stall at 50 ms a step; on the embedded host a long gap in the application's clock now moves the chevron by the whole gap, as it already moved `Slider`, `Tree` and `PageHost`. The review proved five defects in the item as first landed, found two more by reading, and a full Release run found an eighth; all are corrected, each with a test that failed first except where noted: (1) a whole-tree walk (an anonymous `RequestAnimation()`, the embedded root's discovery tick) put tagged controls back as plain requests, so a tree built and then installed with `SetRoot` was never held (11 ticks in 11 advances): each tagged class now states its own tag and the walk asks it; (2) the native catch-up depended on a latch that only a wake clears, so a loop scrolled back after an ancestor was hidden and shown stayed frozen: it now reads the window's state at the frame (proven through a test seam; no trigger without the seam was found); (3) a transition that had landed while unseen left a request that swallowed the next transition's deadline (a `Slider` stuck at 80 instead of 20): looping and the settle time are separate facts, and a `Tree`'s removed rows are still released at the settle; (4) a `ProgressBar` paused or disabled while held kept a stale phase: stopping freezes the phase at the clock; (5) re-seeding at a clock earlier than the phase offset lost phase, and an existing test's inputs had been changed to avoid it: the phase is a start and an offset, and `TestProgressBarIndeterminateTickSurvivesClockReset` has its original inputs back; (6) a scrollbar retarget did not advance to the clock first (corrected; its test was not run against the old code); (7) the contract said a lone loop shown again continues from where its timeline stood, while the code follows the application's clock: the code stands and the text is corrected, a reading made during the implementation, not a decision of the developer; (8) a loop started before its bar had a host was seeded by its first tick, so its phase depended on when the first wake came (the intermittent failure of the native oracle, 78 pixels of a `ProgressBar`): its first paint seeds it. With (1) corrected, the embedded negative control of the oracle first differs at step 5, where the first hold is shown again, as expected, and no longer at step 25. Cost with 1,000 held loops at depth 8 under a `ScrollPanel` (Release, the worker's own timing): a wake with nothing moved 28 µs, a wake of a smooth-scroll frame 91 to 110 µs. Not held: `PageHost` (its slide end destroys application controls), carets, middle-button auto-scroll, tooltips, the menu popup. A focused field scrolled out of view still wakes 1.89 times a second; a window host renders and presents each flip, an embedded one prepares 0 pixels. Application controls cannot opt in (no public tag), and a window covered by another counts as seen. An unseen landing still costs one frame. One existing test changed with the correction (`TestProgressBarPausedIndeterminatePreservesPhaseAndState` pins the host's clock to the times it ticks at; its assertions are unchanged). The independent reading of the corrections (1 December 2026, on the tip of that day, x64 Debug) found that every correction it exercised does what this row says, and proved two points that remain, neither caused by the corrections. Sound: all 16 embedded tests and the five native tests of the item pass; the tests of the hidden-ancestor latch and of the pause or disable while held fail when their correction is undone (0 catch-ups and wake kind 0; a paused bar at (8, 46.08) against its twin's (70.56, 179.36)); on the embedded host a transition that ends unseen shows its end value when scrolled in, a control shown in the frame its transition settles shows it, and a loop in a hidden branch or on an unselected `TabControl` page shows its twin's exact segment in the first frame back with 0 ticks while out; controls and hosts destroyed while holding motion leave nothing requested; with only unseen motion a window host has 0 ticks, 0 timer wakes, 0 pacer wakes and 0 presents over 3 s, and an embedded host asks for nothing; 222 region frames on window hosts and 972 embedded frames are verified with 0 mismatches and 0 differences gone after one repaint. Proved, and being corrected: (1) a loop in a native window that was minimized, hidden, had its presentation turned off or had its parent hidden shows, in the first frame presented after the window is shown again, the segment of before the hide, and jumps to its phase at the next wake (a hidden window: (8, 32.39) while the clock's phase is (25.04, 121.84); 0 catch-ups before that present), against the contract's sentence that the first frame after the show catches up; hiding at the level of the host does not hold the motion (the cause is read, not shown); (2) the sentence that a loop stopped while held because motion is switched off keeps its phase is false: reduced motion turned on while a bar is held and off 500 ms later leaves it at (85.79, 194.59) where a twin that ticked all along shows (8, 99.39). Not proved either way: the hidden-ancestor latch still has no trigger without the test seam (a seamless attempt passes with the correction undone); the corrections numbered 1, 3, 5, 6 and 8 were not run with the correction undone. Not reached: ASan for the lifetime probes, the Release cost figures, a hold driven by a smooth scroll inside a wake. The corrections of those two points (1 December 2026, one commit, not reviewed again). (1) A host that cannot present held its whole schedule without marking its motion as held, and the window's own visibility was in no revision of the seen test, so the first frame after a show caught nothing up (shown: 0 catch-ups, the phase of the last tick). Every way a window stops being seen (a wake that finds it hidden, minimized or hidden through an ancestor; presentation turned off; a minimize; a hide by either call) now marks the host, and the first frame after it is seen again collects every due motion once, whatever the revision says: in the four cases the first presented frame equals a twin that ticked all along ((27.7472, 124.547), 1 catch-up; before, the minimized case showed (8, 35.104)), the next wake is in phase, and there are still 0 ticks and 0 presents while unseen. The probe of the reading had counted the twin window's presents too; the committed test counts the scene host's own. (2) When reduced motion changes while any motion is held, the host walks the visible tree once at its next wake, so a held loop stops at the clock's phase where a seen one stops ((8, 87.968) in three cases; (8, 46.08) before). Two limits, stated in the contract: on the embedded host a held bar restarts one 20 ms step ahead of a seen twin when motion returns, and a loop below a hidden control is not walked. Not covered: a frame rendered for a show while the window is still hidden does not catch up (by reading). Proofs: the six native tests of the item and the 17 embedded cases in Debug and under ASan with no report, the new native test in 0.20 s and 0.37 s; the `Animation` suite in Debug, 89 of 89 in 52 s with 60 frames verified, 0 mismatches and 0 differences gone after one repaint; `validate.ps1`. Not run: the `WindowHost` suite, which holds `W9.2`'s tests; Release. Open: a `ProgressBar`'s first paint now writes its phase start, so that paint is not free of side effects; ARM64 not run. | The closeout receipts of `FX11`; follow-ups for the unseen caret's wakes, for the frame an unseen landing costs, and for seeding a loop when its bar gets a host instead of at its first paint |
| `W9.7` | Built; the three gate clauses are met on `FX12` (`form-10k`, one client, x64 Release, WARP; exact byte counts). Clause 1 (at most 512 B per non-text control record): the record's own bytes are 376 B. That the clause is judged on the record's own bytes is a reading made during the implementation, not a decision of the developer: what a non-text control costs in a generation all-in is 574 B (its record with the spine and chunks 392, name strings 7, rectangles and scroll scopes 89, path index 16, address, ordinal and fragment tables 68), and 658 B averaged over the whole form; judged on the all-in figure the clause would not be met. Both figures are printed by the test, the receipt and the contract. Clause 2 (all generations at most 1.1 × one generation after one value change): 1.00097 ×, already met before the item. Clause 3 (no retained text copy beyond the shared buffer) was not met before the item: a whole build kept all its records in one block that lives while any record of it is shared, so a replaced 64 Ki-unit text record kept its old text (131,072 B) until the next whole build. A record that owns heavy storage (a text, grid, tree or tab part, a shared text buffer, a string over 256 units; about 2,000 of the form's 10,000 records, 16 B more each by the test allocator and about 24 B with heap block headers) is now allocated on its own and goes with the last generation that reads it: changing the text frees 137,862 B with the previous generation. The sentence first written here, that a whole build kept a dead build vector of 3.77 MB which the item frees, was false: before the item nothing dead was kept (a generation freed exactly what it reported, 6,555,921 B). The item adds a temporary peak to a whole build instead: on `form-10k` the live peak of a whole build is 10,337,616 B above its start against 6,573,179 B with the sealing of before the item (+3.76 MB), with 6,357 allocations against 4,355, because the build vector and the new vector of light records live side by side while the build is sealed (x64 Release, WARP, median of 21 whole builds, three rounds). An incremental update is unchanged: 8 allocations and 6,767 B. When the desktop reports no listening client, an embedded view drops the events it owed and makes its event baseline the published generation, at its next provider call or `UpdateAccessibility`: a change made while nobody listened is not raised when a listener returns, and a provider or text range a client still holds keeps the generation it was created from. A window host is unchanged (its drain advances the baseline, its providers pin no snapshot). Not run: ARM64; an out-of-process client or a screen reader (the client test uses the in-process UI Automation test client). The independent review (1 December 2026) found nothing a user, or a person using a screen reader, can hit. Against a whole build, 17 kinds of change on a form of 60 rows (edits across 256 units both ways, a label turning light and heavy, long help text, hide and show, a scroll, a DPI change, focus, remove, re-add, reorder, a replaced subtree) give 0 mismatches in Release and under ASan; a held element reads what a freshly found one reads, and the held element of a removed field answers that it is not available and never gives another control's data. Under ASan two reader threads holding an element, a text range and the root made 2,822,321 read loops during 400 owner turns and 46,652 more after the host was destroyed, with no report (ASan does not see a data race; by reading, the baseline changes on the owner thread only). Residency: 10,000 edits of one field with a client attached leave the live bytes flat (6,618,873 B at the start, 6,621,013 B at the end) with one generation held and 0 whole builds; 100 attach and detach cycles end at the same bytes each time with 0 generations held between them. Both release paths have a test that fails when the path is switched off (shown by two mutations). The figures re-measured are the item's: 574.8 B per non-text control all-in (579.3 B with heap block headers), 658.66 B averaged, 994 B more per text record, 137,862 B freed with the previous generation. Corrected in this row after it: the sentence on the build vector and the 16 B. Stated limits, not corrected (the developer's decision of 1 December 2026 on how step 2 closes): the temporary peak and the 2,002 allocations more per whole build, above; no test drives the real check of whether a client listens (every test sets it), and while any assistive tool runs that check stays true, so the release of the baseline does not fire there; that check is now made on every owner-thread provider call of an embedded view, at a cost not measured; the lines of clause 1 and clause 2 cannot fail through this item (the first checks a fixed size; the second was met before and is checked in Release only). Corrected on 1 December 2026: the contract's averaged figures (655 and about 990 B were the parent's; 658 and 994 B are measured), a line the gate printed about a client's last reference, which is not the last, and the receipt, which now carries the cost of a whole build. Seen outside the item: after three wheel notches a scrolled field read an empty rectangle while it reported that it was not off screen; it was a defect of its own, corrected on `main` the same day (pull request 366, "Report IsOffscreen for a control its ScrollPanel scrolls out of view") and here since `main` was merged in. Not reached: the real listener check turning false after a client leaves, an out-of-process client, a window host, ARM64. | The developer's confirmation of the reading of clause 1; the closeout receipts of `FX12` |
| `W7.5` | Built; the three gate clauses are met on `FX8`. Per insert outside the table (prose, Enter, a fence, a table, a formula) in Subtle: measurement layouts 130 → 0 on the default table (25×5, 832 units) and 1,005 → 0 on the full one (200×5, 6,523 units). Units compared for table reuse per insert: 104,000 → 832 and 6,523,000 → 6,523 in Subtle, 108,160 → 832 and 6,555,615 → 6,523 in Default, which is exactly the table length, compared once per preparation. Measurement layouts per width step: 130 → 0 and 1,005 → 0. On a width step the drawn cells are still laid again (125 and 1,000): `W6.1` gives nothing to reuse there. Two figures of the item were wrong: drawn cell layouts per prose edit were already 0 before the item (its "R·C layouts per prose edit" were only the measurements), and the 44 MiB compared per keystroke assumed a 44 KiB table (the fixture's table is 6,523 units, about 12.4 MiB). A table's width-independent measurements are carried from the published geometry when its block, source, typography, DPI and presentation are unchanged; a table that holds an image, a formula or a diagram is never carried. The December closeout found a stale carried measurement after a typography change with the same document. Completed semantic geometry now requires a matching typography generation. The fresh-path test compares metrics and pixels, and it catches a forced incorrect carry in every configuration. One case of the new test tested nothing as first written ("task checked around a table": the table was not inside the task item) and was corrected. Not explained: twice in about 30 runs, each time the first run of a freshly built program, a case in which nothing is carried drew 147 bytes differently from a fresh geometry with identical layout metrics; the test now uses every typography once before it compares (3 of 3 since), which avoids a first-use difference without explaining it; if it is real it concerns any layout drawn for the first time, not tables. `CopiedTable` is the one reader of the builder fact the carry rests on (a block marked as reused from block b of the previous publication has that block's display text, spans, style runs and task states, shifted only); `W7.1` must keep it true. Validated on a base without `W7.1`'s first two commits; that day the full Debug EditorControls suite stopped at an unrelated stack-headroom failure, so the item's tests ran by name. Not covered: a table with an image, a formula or a diagram (no dedicated test). Not run: the gallery, hardware timing, ARM64. Reviewed independently on 30 November 2026: the item holds. No carried table was drawn, hit-tested or reported at a stale geometry across seventeen sequences of block moves (blocks inserted or deleted before the table; the table first, last, alone, in a list item, in a quote; two equal tables; a table split, or turned into a paragraph and back), cell contents that depend on other blocks (a link to a renamed heading, an abbreviation, a renumbered footnote), skipped publications, undo and redo, width steps, and about 1,000 random and structured edits; the `FX8` gate counts hold at 832 and 6,523. Measured again although nothing in the table changed, which is a cost and not a staleness: a table that becomes the first block of the document, a table inside a list when another item of that list is edited, and every table on the step after a publication that was never laid out. The one failure of `TestRichTableMeasurementsAreNeverStale` (seen once under ASan during another item's corrections) is explained and is the test's, not the item's: for some font faces, Arial among them, Windows rasterizes text differently for 0.35 to 0.6 s after a face and size is first used on the machine, then switches once; the carried and the fresh geometry are equal, the same carried object drawn twice differed by the same 114 bytes, and the effect was reproduced on demand with fonts not yet used, while 47 ASan runs of the test itself did not fail. That the delay is the system's font cache warming is inferred. Cost per prose keystroke, by counters: 0 measurements, but the units compared equal the sum of all tables' lengths (24,128 with thirty tables of 25 by 5), a comparison that is redundant once a block is known to be reused, and each carried cell still costs one block step. `CopiedTable` is the only place that grants a carry; `PairedBoxCursor` also reads the reuse fact, as a search hint that it then checks. Not tested: the editor control and its accessibility peer above the geometry; typing that publishes several times between two layouts; real images or diagrams in cells. The test was made independent of the font effect on 30 November 2026: it draws the carried geometry, the fresh one and the carried one again, compares only when the two carried drawings agree, repeats at most five rounds without waiting and fails if the drawings never settle; the geometry comparison is unchanged. The control that forces a wrong carry is now a test of its own and must be reported by that comparison too (820,087 differing bytes). A new test repeats the comparison for 1.5 s from the first use of a face and size no other test uses: the effect occurred in 2 of about 22 runs, and every comparison settled and agreed. The contract and the guide now state the conditions of a carry and the cases measured again. Seen once in that change's Debug run and passing alone five times: `TestAccessibilityIncrementalNativeGeometryCoalescing`, a check that a second move within 100 ms is deferred, which depends on real time on a shared machine. | The closeout receipts of `FX8`; whether to drop the comparison of carried tables' units, a cost on every keystroke |
| `W9.4` | Built; every gate clause is met. A visible single-line `Grid` cell is drawn from the glyph runs captured from its layout, and the layout is released. Retained bytes per visible single-line cell on `FX9` (RTX 5080, x64 Release, the same binary with the feature off and on): 13,091 B → 575 B at 1280×720 (120 visible cells) and 12,363 B → 471 B at 1080p and 4K (185 cells); 575 B at 100,000 rows and 578 B at 1,000,000, so independent of the row count. The steady heap is about 1.47 MB lower, and ten hide-and-show cycles are flat in both modes. Pixels are exact on WARP, the only adapter they were compared on: 0 differing pixels over six scripts (Latin, right-to-left, CJK through fallback, combining marks, Devanagari and Thai) at three scales, ClearType and grayscale, and in the `Grid` scene at 96, 144 and 192 DPI; the gallery's 15 `Grid` tiles are identical; the oracle shows 0 differences on the embedded host (the receipt holds no oracle run on a window host). Frame work over the 1,200-frame scroll: layouts created 10,800 and draw calls 380,400 on both sides; allocations 119,314 → 119,368, the 54 more falling once while a spare pool of at most 64 run objects fills and none in the last quarter. That the one-time 54 are accepted, and that the gate's per-cell figure is measured as steady-state retained bytes (the `Grid`'s own cell entries plus the measured cost of each layout it still keeps, 18,267 B, divided by visible single-line cells), are readings made during the implementation, not decisions of the developer. Other divisions of the same bytes: 821 B per cell that holds a run; a show re-creates 125,146 B (runs and spares, the table, key strings). A cell whose capture is refused keeps its layout and is counted at the full 18,267 B: text with an underline or a strikethrough, an inline object such as a trimming sign, a drawing effect, a colour, bitmap or SVG font (an emoji), sideways text, more than one line; a draw under a transform that is not axis-aligned rebuilds a layout for that draw. The first measurements showed the per-cell figure rising from 17.6 KB to 27.8 KB; the cause was the test harness, not the product: the fixture runner's resource tracker holds a reference to every text layout created since its last sweep, and the probe never swept, so it counted layouts the `Grid` had released (exactly 1,595,927 B more per hide-and-show cycle). The probe now sweeps before every sample; the unswept figures are kept beside the swept ones in the receipt. `W9.1`'s statement that hiding a `Grid` returns about 3 KB of 250 KB rested on that probe and is understated: swept, a hide returns 3,120,437 B with layout cells and 1,645,601 B with runs. A defect of the item's own found on the way: an entry moved during a table resize stayed live and doubled the table to 512 entries. Two existing tests encoded the old behaviour and were updated (`TestHiddenViewReleasesGridLayouts` counts layouts or runs; `TestGridPaintedLayoutsAreThoseOfItsVisibleCells` expects the refusal of cells holding a line break), and `FX5`'s exception for this item is removed (157 B per cell there). Additive public surface: `EmbeddedStatistics::retainedGlyphRunCells`. Not run: ARM64; the hardware frame time is not judged. The hardware receipts were measured before the last rebase; the committed fixture receipts are the default and 1080p variants only. The independent review (1 December 2026, on the tip that holds the `W4.9` corrections) found nothing a user of the library can hit, and confirmed the gain by a second measure. Stale text: after 25 changes of input (cell text, column resize and reorder, alignment, row height, DPI, font role, theme, density, reading direction, selection, hover, a fractional scroll, a data reset, a replaced model, hide and show, a replaced device, the text-rendering monitor, a view resize) a `Grid` drawn from runs equals the same `Grid` drawn from layouts, 0 differing pixels in Debug and under ASan. Shapes the item does not test: 24 (tabs, soft hyphens, colour emoji and flags, supplementary-plane mathematics, Hangul, Mongolian, Tibetan, Arabic and Hebrew with marks and overrides, Devanagari conjuncts, Khmer, Ethiopic, Myanmar, Thai and others) at 96 and 144 DPI, 0 differing pixels, the four colour emoji cells refused as stated. Region frames: 105 verified on the embedded host, 0 mismatches and 0 differences gone after one repaint. Lifetime under ASan with the feature on and off: ten hide-and-show cycles, three device replacements, the table shrunk while holding runs, the `Grid` destroyed while visible, the host detached or destroyed first; no report. The gain, re-measured on the RTX 5080 in x64 Release with a walk of the process heaps as a measure independent of the item's counter: the live heap is 1.47 MB lower at 1280×720 and with 1,000,000 rows and 2.16 MB lower at 1080p and 4K, and the per-cell figures are the item's (575, 578 and 471 B); a show after a hide rebuilds 125,146 B against 1,612,510 B with layouts. Frame CPU over `FX9` is the same with runs and with layouts within the noise of a shared machine (0.42 against 0.44 ms per frame at the default size, 0.55 against 0.54 at 1080p). Two sentences of this row were corrected after it: the pixels were compared on WARP only, and the oracle run in the receipt is the embedded host's. Added after it (1 December 2026): a test with the table limited to 32 entries, which fails with 9,834 differing pixels when the recycling of an entry's runs on a re-key is removed and passes with the code as built; before it no committed test failed without that recycling, which matters only with the table at its ceiling of 16,384 entries. Stated limits, not corrected (the developer's decision of 1 December 2026 on how step 2 closes): `FX5`'s line for cells with layouts uses the fixed 18,267 B and not a measured run; under a transform that is not axis-aligned, and at a scale of 0, every captured cell builds a layout on every draw; the diagnostic switch affects new captures only; the resident bytes count run storage by capacity and leave out heap block headers; `Detail::CellGlyphRuns` and its deleter became names of the public header. Not reached: runs presented by a window host's swap chain beyond the `Rendering` suite, ClearType inside a `Grid`, a pixel comparison on hardware, an exception from an application callback during paint, ARM64. | The judged frame time in the hardware slot; correcting `W9.1`'s record from the swept figure at closeout |
| `W9.2` | Ticked on 1 December 2026 after the proof round of the merged tree (every suite in Debug and in Release and 13 suites under ASan on `d7c184a3f`, then `Rendering` and `WindowHost` again in the three configurations on `fa251cf95`, after the last correction of `W9.2`); what follows is the record up to that tick. Built; the tick of 30 November 2026 is withdrawn since 1 December 2026, when the review of the corrections proved a crash (the end of this cell). It had been ticked after the developer restated the first two gate clauses that day (the item's text): as first worded, two of the gate's three clauses were NOT MET on the hardware measured (RTX 5080, driver 32.0.16.1714; the same figures in Debug, Release and ASan Debug), and as restated all three are met (229,376 B above the device's floor while minimized, against 256 KiB; a hide returns the whole 9,158,656 B the window holds above it). Reviewed independently on 30 November 2026 and corrected; the corrections are not yet reviewed. A native window host now releases its swap chain when its own window is minimized or really hidden, clears its composition visual's content first, flushes its own immediate context so that the chain's destruction is submitted, and trims DxUi's own device stack (Direct2D `ClearResources`, `ClearState` and `Flush`, `IDXGIDevice3::Trim`) once no native host of the thread holds a chain; the restore or show paints one whole frame. Clause 1, a minimized native window holds at most 8 MiB: 9,150,464 B in both presentation modes, NOT MET. A Direct3D 11 device that has presented keeps a floor of 8,921,088 B until it is destroyed, the same at 1280×720, 1920×1080 and 3840×2160; the window adds 229,376 B over it. Decided by the developer on 29 November 2026: "Keep the device" (the alternative put to them was destroying the device at a minimize and paying about 105 ms per restore). Clause 2, hiding returns at least 90% of `surfaceBytes`: NOT MET as worded; the hide returns 9,158,656 B, 55.2% of the 16,588,800 B the clause names, and that is everything the window holds above what its closed window leaves on the device. Clause 3, embedded tests see no `Trim`, `ClearState` or `Flush` on the application's device: met, 0 in every embedded fixture run (DxUi's own calls are counted; what Direct2D does inside `ClearResources` is not observed). What the item returns: 9,158,656 of 18,309,120 B at 1080p, the whole chain. The item's "kept while minimized" was wrong in form: the chain was already released by the zero-size rule, but its destruction was never submitted; what frees it is a flush after the release. A window created and never shown costs 0 B. Restore cost with and without the change: 1 swap chain, 22 device objects, 1 render and 1 present, 445 allocations (Debug); wall time not judged. A show after a hide is a new cost: before the item a hidden window kept its chain and a show cost nothing; now each show costs 1 swap chain, 22 device objects, 1 render and 1 present (3.5 to 5.2 ms against 1.7 to 1.9 ms in Release on a shared machine, not judged), stated in the contract and the hosting guide. Behaviour changes: the minimize release runs only when `IsIconic`; a real hide holds the frame schedule at once, as a minimize does; a show invalidates the window even where the system exposes nothing; a new composition chain becomes its visual's content, committed, only after its first present, and a commit that fails is retried on the recovery backoff (16 ms doubling to 1 s) instead of waiting for the next present; Direct2D's texture caches on the native device are capped at 32 MiB (the default is 128 MiB; the largest use measured above the floor is 1,384,448 B; a 4K whole-surface blur shows no churn under the cap). The review proved one defect, corrected with a test that fails without the correction: a window hidden while another window of its thread stayed shown and idle returned 0 B (about 9 MB at 1080p) until that other window presented, because the trim, rightly skipped while another host holds a chain, carried the only flush that followed the release; a minimize was returned only through its zero-size report. Also corrected: an unseen transition now releases and trims once (a hide of an already minimized window trimmed again: 2 trims, 2 clears, 3 flushes), with the exact counters of every transition asserted, alone and beside another window; the item's test seams stand under the diagnostics guard like the library's others and one takes an enum in place of a bare number (the guard is fixed on, so they remain in a Release library, as all the library's seams do). What the review attacked and found sound: sixteen orders of minimize, hide, show and restore in both modes on WARP and on hardware all end on the whole correct frame, with `W4.9`'s region frames after them; while unseen a host makes 0 renders, 0 presents and no timer wake over 700 ms; 1,000 cycles leave handles, GDI and USER objects and video memory flat; an application's device keeps its state through every transition; device loss while hidden, an owned window whose owner is minimized and a window first shown minimized all recover. The stale first read in composition mode is now bounded: it occurs on the first restore of a fresh window after a minimize, with and without the item, about 1 in 20 over repeated restores of one window, never after a show after a hide and never in `HwndSwapChain`; the stale image is not the empty backdrop, and its cause (the compositor's restore animation) is inferred. Embedded rows stay recorded exceptions, not met: `FX13` 26,906,624 B hidden and 17,997,824 B after the application's own trim; `FX5` 24,940,544 B and 13,082,624 B. Stated limits: a child host minimized only through its top-level window keeps 17,260,544 B; a redraw-blocked 1080p window keeps 18,309,120 B. Non-local video memory while minimized: 1,605,632 B in the corrections' run and 1,736,704 B in the review's; the difference is not explained. Not built: an idle trim of a shown window (measured: it returns 0 B on `FX5` and `FX1`, 49,152 B on `FX13`) and a budget-change notification. Additive public surface: `GraphicsDevice::ClearCachedResources()`, `QueryNativeVideoMemory`, `NativeVideoMemory`, two `ControlHost` data members, four `memory.*` work counters. Not run: ARM64; `FX9` on a native window; the real `MenuPopup` surface cache (a focus-taking suite); hosts on two threads; `ClearCachedResources` during a frame or on a lost device; a real DPI change while unseen. Not checked, because it needs a person watching the screen: what the taskbar thumbnail, Alt+Tab, peek and the restore animation show for a minimized window in composition mode, where the item clears the visual's content at the minimize. The review's thirteen probes were rerun on the corrections and all pass; two are kept as tests, the sixteen message orders and the idle state while unseen. The review of the corrections (1 December 2026) found them sound and proved one crash that came in with the item, so the tick of 30 November 2026 is withdrawn until it is corrected. Sound: each of the three corrections it undid brings its defect back and makes its test fail; on the RTX 5080 (Debug) a minimized or hidden window holds 9,150,464 B in all ten cycles in both presentation modes, the closed-window level and 229,376 B above the device's floor, and the tenth hide holds what the first held; over ten cycles each of minimize and restore and of both ways of hide and show, on WARP and on hardware in both modes, 128 first frames equal those of a window that was never hidden; a resize, a DPI, theme or content change while unseen shows the right frame in 28 of 28 cases; a paint requested while unseen creates no chain and presents nothing; device loss, destruction and detachment while unseen are clean under ASan. Proved, and being corrected: (1) a hide made while a frame is being drawn ends the process: a control whose paint hides its own window lets the release run inside the frame, and the frame then presents through a swap chain that is gone (an access violation at the present, shown under ASan, in both modes and for both ways of hiding; with the release switched off the same scene is clean); a minimize from inside a paint ends the process with and without the release, so that part is older than the item; (2) the restated gate is not met in one sequence: a window hidden beside a shown one keeps 573,440 B (HWND mode) and 704,512 B (composition) above the closed-window level after that shown window is destroyed, with 0 trims, because the trim runs only at a host's own transition; (3) one assertion of the commit-failure test cannot fail, since the test's seam replaces the result after the real commit succeeded, so "the window shows its frame after the third commit" is unproven (the retry-delay assertions are real); (4) the receipt's sentence that the stale first image after the first restore of a fresh composition-mode window is an older frame of the window is not supported: it differs from the current frame in about 106,100 pixels whatever changed while minimized. Stated: that stale first read happens in 6 of 6 fresh composition windows and the second read is right; non-local memory while unseen creeps from 1,605,632 to 1,720,320 B over the first four cycles and is then flat. Not reached: the Release memory run, a real DPI change, and what needs a person. The corrections of those four points (1 December 2026, one commit, not reviewed again). (1) A frame records what arrives while it runs and carries it out at its end: while a frame is in flight a release for an unseen window, a discard of size-dependent or of device resources and a swap-chain resize only leave a mark, the frame presents nothing once teardown is owed, and at its end the release runs if the window is still minimized or hidden, then the discards. A root detached during a frame is kept until the frame ends; a nested render starts no second frame. From inside a control's paint, on WARP in both modes under ASan, before and after: a hide by either call and a minimize (an access violation at the present before; now 0 presents, 1 release, 1 trim, and the next show presents a whole frame), a simulated device loss, a destroy and a presentation-mode change (an access violation in the frame's end before; now clean and the next frame right), a DPI change (no crash before, but the target was let go in mid-draw and that frame presented; now 1 present and the right frame). Stated, not covered: the application deleting the host object itself from inside a paint. (2) A trim that was skipped is now owed, and given once when the last chain of the thread closes: hidden beside a shown window, then that window closed, the hidden one holds 9,150,464 B in HWND mode (0 above the closed-window level; 573,440 before) and 9,281,536 B in composition mode (131,072 above; 704,512 before), on the RTX 5080 in Debug. (3) The test's seam now fails the commit for real (no content set, nothing committed): the window does not show the frame while the commit has failed (40,082 differing pixels), and the last assertion fails when the retry's re-commit is removed. (4) The receipt's sentence is restated: the first read after the first restore of a fresh composition-mode window differs in about 106,100 pixels whatever changed; saved once, it is the current frame, new text included, over white instead of over what lies behind the window, so it is not an older frame; what draws the white is not identified. Found on the way and not corrected, stated in the receipt: a window that has presented through an HWND swap chain shows nothing of a composition swap chain attached to it afterwards (153,371 of 153,600 pixels differ), outside any frame too; the other direction works. Proofs: the 26 tests of the item in Debug, each once, the slowest 27.9 s and every other under 11 s; the four lifetime tests under ASan; the `WindowHost` suite in Debug in 6 min 44 s with 1,642 region frames verified, 0 mismatches and 0 differences gone after one repaint; `validate.ps1`. Not run: Release. Found by the proof round of the merged tree the same day and corrected in one more commit: those corrections had broken an older test of the `Rendering` suite, which they had not been run against (`TestAttachedHostNestedCaptureAbortsTheActiveInitialBatch`, failing alike in Debug, under ASan and in Release). A render or capture attempted from inside a frame that is drawing an initial root-child batch must abandon that frame (no further batch, no capture published, no present; the next whole frame starts a new sequence); the new refusal of a nested render returned before the code that did so, which had become unreachable. The abandonment now lives in the refusal itself; during any other frame a nested render still only repaints afterwards. Stated, by reading: a control that starts a nested render on every paint causes a repaint after every frame. After it the `Rendering` suite runs to its end in Debug, 155 of 155 with 18,892 region frames verified, 0 mismatches and 0 differences gone after one repaint, and the `WindowHost` suite 291 of 291. | The manual check of the thumbnail, Alt+Tab and the restore animation in composition mode. Embedded views stay recorded exceptions by the developer's decision of 30 November 2026 |
| `W4.9` | Ticked on 1 December 2026 after the proof round of the merged tree (every suite in Debug and in Release and 13 suites under ASan on `d7c184a3f`, then `Rendering` and `WindowHost` again in the three configurations on `fa251cf95`, after the last correction of `W9.2`); what follows is the record up to that tick. Built; the scroll-rectangle clause was moved to a later step by the developer on 30 November 2026, and the item is not ticked before the corrections of 1 December 2026 pass their proof round; reviewed independently on 29 November 2026 and corrected on 30 November 2026; a second review of those corrections proved seven more points, corrected on 1 December 2026 (the end of this cell). A window host paints and presents the paint region of `W4.10`: an attributed invalidation gives the window's update region the region's rectangles, `WM_PAINT` folds in what Windows itself damaged, and the frame clears and repaints each rectangle under an aliased clip, culls the tree against it and passes exactly those rectangles to `Present1`. The next frame is whole after a new, resized or re-created swap chain, a device loss, a DPI change, changed text rendering, a show or a restore, any present that did not return `S_OK`, a render that drew without presenting, an unattributed or over-half invalidation, and a frame in which text newly escaped its control or a rectangle cut a drawing that depends on the clip (shadow passes and a per-paint backdrop blur declare themselves, and a rectangle that meets one grows to it, on both hosts). Each reason has a `frame.wholeFrames` counter, beside `frame.presentsPartial`, `frame.presentDirtyRects` and `frame.presentPixels`. Gate clause 1, met: on native `FX1` every caret flip is one partial present of one rectangle, 60 pixels in the editable field (bound 128) and 26 in the multiline field (bound 84), on WARP and the RTX 5080 in both presentation modes (Release, 12 flips per configuration). Clause 2, met: the presented image read back after every partial present equals the whole frame, 0 differences in every configuration, also over four frames of buffer history and under a clip at 120, 144 and 168 DPI. Clause 3, OPEN: `pScrollRect` is not used; `FX9` at 120 Hz with a scroll rectangle waits for `W0.10`'s judged measurement. A check the item does not ask for: in the Debug and ASan Debug test programs every native region frame is verified before it presents (the scene painted whole, with regions and culling off, equals the back buffer inside the rectangles, and nothing changed outside them). When the item was built, over seven Debug suites it verified 6,179 frames with 0 mismatches (`Rendering` 4,617, `WindowHost` 846, `Control` 664, `Animation` 52); it never ran in `NewControls`, `Tree` and `Grid`, where no window host presents a region frame, so their zero is not coverage. Its cost is within the noise of a busy machine over those suites (492 s against 487 s), and 10.7 s against 4.4 s on the unseen-motion test. It found one product defect, a turning disclosure chevron drawn outside its control's reach, fixed separately as a correction of `W4.10`. It had one defect of its own: its clock hold read the clock at the start of each verified frame, and an `Animation` test failed with it in 3 of 3 runs and passed without it in 3 of 3 (shown; that the early read moved a paced clock past the 50 ms hitch clamp is inferred). The hold now starts at the frame's first reading and is scoped per host; what remains is in the contract: a later clock reading in the same verified frame returns the first one. With `W9.2`: a window minimized and restored, or hidden and shown, gets one whole frame on its new swap chain, counted under the show, and the next change is a region frame again; the old chain's buffer history is never reused. A menu popup's presented image equals its whole frame after its keyboard highlight moves, on WARP and the default adapter. That test fails if the menu's activation and focus requests are not exactly the 2 and 1 it makes, all refused, or if a window of the test process is in front at any sample; a foreground change to another process's window is printed and not failed, a rule set during the implementation after one such change was seen on a desktop in use, not a decision of the developer. For a consumer: an application that drew into the host's swap chain itself is no longer painted over at every frame, only at the next whole frame (in the upgrade notes). Gallery, 560 tiles: 557 identical to the build before the item; the 3 that differ are open-popup tiles at 200 % that show the row under the real pointer, and two renders of the same build differ in the same way, so no tile changes because of this item. Not run: ARM64; the focus-taking Menu suites, which alone cover pointer hover on a popup, region frames on popup hosts, the growth for a blurred backdrop's shadow, a backdrop recapture after a move and a popup's DPI change; hardware timing is not judged. Not tested: a nested host under the verifier's clock hold; what a reference paint does to a `ProgressBar`'s seeding. Not built: a Debug guard for clipped text under rotation. The independent review (29 November 2026) found the DXGI and buffer-history core sound (flip-sequential, two buffers, both presentation modes; its own random cell sequences equal an independent model) and proved two defects; both are corrected, in two commits of 30 November 2026. (1) A control that changes what it shows without an invalidation stayed wrong on the screen: `Tree::RequestSelectVisibleItem` (also reached by a UI Automation Select) left the old highlight, 24,139 pixels, and later region frames did not repair it. The missing invalidation is older than the item, but before it the next frame was whole and hid it, and the verifier compared only inside the rectangles, so it could not see it. (2) With five or more clip-dependent drawings no frame was a region frame again. By reading: a whole-frame requirement raised while a frame paints could be lost, and a frame of k rectangles walks the tree k times. Five sentences were false or missing: the counter a `SetWindowPos` hide and show is counted under, the `DXGI_STATUS_OCCLUDED` example, the overflow comment, the receipt's explanation for `Tree` and `Grid`, and a contract sentence on the duty to invalidate. The corrections. The verifier also checks outside the rectangles: from the swap chain's buffer history it predicts the image the frame will present and compares it with the whole paint, so a visible change without an invalidation fails the test that made it, in the first region frame presented after it; to know the presented image it reads the back buffer of every whole frame, and it starts again after a present that did not return `S_OK`, a chain released or made again, a device discard or an unread frame. Its negative control reports exactly 576 stale pixels for a cell changed silently, and 36 pixels inside the rectangles for a control that paints past the extent it declares. A census of the whole Debug list with that check in report mode found no missed invalidation made by the existing tests. New tests that make one change each, repaint a small marker far from it and read the presented image (WARP, both presentation modes) found the defects below; each test failed before its fix: `Tree` (`RequestSelectVisibleItem`, `RequestAddVisibleItemToSelection`, `RequestRemoveVisibleItemFromSelection`; 7,187 to 24,139 stale pixels), `Grid` (`RequestSelectRow`, `RequestRemoveRowSelection`, `EnsureRowVisible`, `ApplyColumnLayout`, a cell's UI Automation ScrollIntoView; 1,082 to 14,004), `RichTextEditor::SetCodeTokenizer` (no frame at all; 216 to 273) and a `TooltipLayer` placed in a control tree (`SetTooltip` and `Clear`; 2,920 to 8,540; its paint reach is now unbounded while it has text, as an open `ComboBox` popup's). Found clean by the same tests: the other `Tree` and `Grid` setters tested and the UI Automation actions of `Tree` items, `Grid` rows and cells, `Button`, `Checkbox`, `Toggle`, `RadioButton`, `Slider`, `TextField` and tab items. Inferred, not shown: that no other public path of these classes, and no other class, misses an invalidation (the other classes were read, not tested). Clip-dependent drawings: sixteen are recorded (four before), and a further one is merged into the extent whose union with it is the smallest, so more than sixteen shadows no longer make every frame whole (how far that holds: the second review, below). A whole-frame requirement raised during a paint is kept for the next frame. Tests added: transparent and translucent content in composition mode, random cell sequences against a model, two hosts on one thread, each whole frame counted once under its first reason, and the tree walks per rectangle as figures without a rule. Found during the corrections: both verifiers (this one and the embedded one) could report a difference that is no defect, because Windows rasterizes some faces differently for about half a second after a face and size is first used on the machine (met again in `W7.5`'s test). A frame that differs is now painted again and checked once more; a difference gone after the repaint is a transient: printed, counted and not a failure, while a real difference survives (both negative controls still fail). Shown without fonts: a control whose next paint, and only that one, adds a 36-pixel mark gives exactly one transient and no report on the window host in both modes and on the embedded host; the case with a real face did not occur in its runs. A switch of rasterization between an earlier frame and the current one is still reported, so the one test that draws an affected face in verified frames paints it once first. Cost of the corrected verifier (x64 Debug, shared machine, rough): 798 s with it against 796 s without over seven suites; `Control` grows most (72.5 s against 41.7 s), in tests that present many whole frames. Proofs of the two commits, on the branch tip of the morning of 30 November 2026 (two later items landed between; the full verification of the merged tip is owed): Debug 19 of 19 suites with the tooling tests, ASan 13 of 13, eight Release suites and the 47 gate tests on WARP and the RTX 5080 in both modes. The verifiers checked 31,234 region frames over the Debug list and 30,810 over the ASan list, on both hosts together, with 0 mismatches and 3 transients, all three from the test built to make them. Failed once in the first Release run, passing alone twice and in the rerun of their suites: `TestWindowHostSecondaryPressCapturesOnlyWhileItOwnsThePointer` and `TestAccessibilityIncrementalGeometryOnAPacedHost`; that the cause is the load of a shared desktop is inferred. Not reached by the review and still not tested: a hide or a minimize between a paint and its present, a device loss in the middle of a region frame, changes of system settings, and ASan with the review's own probes. The second review (30 November 2026), of the two correction commits on the merged branch, proved seven more points, none corrected yet. What it found sound first: about 300 single changes of the other controls, each in both presentation modes (one change, its frames, a marker frame elsewhere, the presented image against a whole draw), are clean: `Label`, `Button`, `Checkbox`, `Toggle`, `RadioButton`, `Slider`, `ProgressBar`, `ComboBox`, `TabControl`, `TextField`, `RichTextEditor`, `ScrollPanel`, the remaining `Tree` and `Grid` setters and the host theme; a device loss injected into a region frame's present and a resize during a paint both leave a current image; and the outside check is not blind: it was active in 7,230 of the 7,260 window region frames of three Debug suites. The points. (1) to (3), an in-tree `TooltipLayer` driven by `SetTooltipDelayed`: given the same text at a new origin it stays where it was (no present; 5,840 stale pixels); replaced by another text that waits for its delay it stays on the screen (2,920 stale pixels, which a later `Clear` does not repair); and its delayed show never appears, because nothing arms a deadline for a layer in a tree (that cause by reading). (4) The rule for a difference gone after one repaint excuses a real defect and changes what a Debug program presents. The repaint goes into the real back buffer, so a control whose paint shows the value of its previous paint presents the new value with the verifier and the old one without it, with 1 transient and no report; no gate fails on a transient count, and the embedded test program prints none. (5) The outside check reports a legitimate animation as stale: with a `Grid` header spinner running, 9 or 10 of 12 marker frames elsewhere are reported (26 to 39 pixels at the spinner), because the reference paint draws the spinner at the marker frame's time while the screen shows its last tick; a Debug suite test with such a scene would fail depending on timing. (6) A whole-frame requirement raised during the verifier's reference paint is kept, so a Debug program presents a whole frame where Release presents a region frame; the reference paint drops invalidations and schedule requests, but not this. (7) The sentence above that any number of clip-dependent drawings keeps region frames is false, as is the contract's: the image stays right (0 reports), but merged unions grow a region past half the view, and of 40 frames 8 are whole with 17 drawings, 4 with 24, 36 with 48 and all 40 with 100 or 200. Cost only, shown: a request that changes nothing still presents a frame (`Tree::RequestSelectVisibleItem` of the selected item, `Grid::RequestSelectRow` of the selected row, `ApplyColumnLayout` with the same layout, and `SetCodeTokenizer` with the same tokenizer, which also prepares the colouring again). A window holding a `Tree`, a `Grid`, a `RichTextEditor` and an in-tree `TooltipLayer` at rest presents nothing in 1 s, and a tooltip's unbounded reach does not change region frames elsewhere (6 partial presents and 78,249 pixels with and without text). Sentences found false or unproven: that the reference paint changes nothing a test reads (points 4 and 6); that transients are counted in each program's line (not in the embedded program); that some faces rasterize differently for about half a second after first use, which these commits do not show (0 transients with a real face in every run); the tooltip sentences of the fragment, the guide and the contract (`SetTooltipDelayed` is not covered, and `Clear` invalidates only before the change). The five sentences of the first review are now right. On the merged branch of that moment the review built x64 Debug with 0 warnings and passed `WindowHost`, `Rendering`, `EditorControls` and `Control`. Not reached: ASan and Release with the review's probes; a hardware adapter; the embedded verifier's repaint by a run (read only); a hide or a minimize between a paint and its present; a nested host; `MenuBar`, `TagPicker`, `ColorPicker`, `PageHost`, `FormPanel`; `ComboBox` setters under a region frame while its popup is open. The corrections of the second review (1 December 2026, two commits, not reviewed again). (1) Every method of a `TooltipLayer` placed in a control tree that changes what it draws invalidates where the tooltip was, taken before the change, and where it is after it: `SetTooltipDelayed` of the shown text at a new origin left 5,840 stale pixels before, and a delayed text replacing a shown one left 2,920 that a later `Clear` did not remove. (2) A layer in a tree asks its host for its show and hide deadlines itself and stays visible, painting nothing, while its show waits; before, a delayed show never appeared. (3) Requesting the selected Tree item or Grid row and applying the Grid's existing column layout presents zero frames, down from one each. Clearing an absent tokenizer is also a no-op. Registering any tokenizer again prepares its colouring so owners can refresh changed rules. (4) A verifier never changes what a frame presents: its second paint goes into a scratch copy on both hosts, and a difference gone after one repaint is a failure with its own report and count; both test programs print the count and fail on a count above zero, and there is no tolerance scope. (5) The outside check skips, and counts, the extent of a control whose paint reads the animation clock while it holds a request on its host's frame schedule (a `Grid` busy spinner was reported stale in 8 or 9 of 12 frames before); the limit, stated in the contract: a missed invalidation inside animating content is not seen. (6) A whole-frame requirement raised during the reference paint is dropped and counted. (7) The sentences that merged clip-dependent drawings never make a frame whole are replaced by the measured table (of 40 steps, 8 whole frames with 17 scattered shadows, 4 with 24, 36 with 48, and 40 with 100 or 200; the image is right in every case); no code changed. The sentences the second review found false are corrected. Proofs on the corrected commits, whose tree is the landed one apart from this plan: the whole x64 Debug list, 19 suites, with the tooling tests, and `validate.ps1`. Not run on these commits: ASan, Release, and the Release gate tests on WARP and on hardware; they belong to the one proof round of the tip that holds this fix together with the other corrections of this step. | The Menu suites at closeout; the gallery's open-popup tiles made independent of the real pointer. Moved to a later step by the developer: the scroll rectangle, with `W0.10`'s judged run |
| `W9.5` | Ticked on 1 December 2026 after the proof round of the merged tree (every suite in Debug and in Release and 13 suites under ASan on `d7c184a3f`, then `Rendering` and `WindowHost` again in the three configurations on `fa251cf95`, after the last correction of `W9.2`); what follows is the record up to that tick. Built and not ticked yet: reviewed independently on 30 November 2026 and corrected that day; a narrow review of the corrections then proved a leak under fractional scrolling, corrected on 1 December 2026 (the end of this cell). As the developer restated the gate on 30 November 2026 (judged on the hardware adapter; idle window at most 9 MB above its device stack) every clause is met in the five runs of the corrections of 30 November 2026; in the five runs of the corrections of 1 December 2026, taken while other builds ran on the machine, the idle line is met in 3 (worst 9,207,808 B) and the other lines in 5. Against the earlier 8 MB the idle line was met in 3 of the 5 runs made when the item was built, in none of the 3 of the review and in 2 of the corrections' 5. On WARP, recorded and not judged, clause 1 and the idle line are not met. The heap walk is in the fixture phases: a probe walks every process heap under its lock into fixed storage and reports live, listed-free and free-but-committed bytes, validated exactly on a test-owned heap (4,000 blocks of 64 B move live bytes by 256,000; 2,000 freed blocks of 1,000 B stay committed; three 2 MiB blocks decommit to 0); under ASan it reads 0 and no ASan figure is judged. All figures are x64 Release, RTX 5080, five fresh processes. Clause 1, free-but-committed growth after warm-up at most 2 MB on `FX9` (10 s) and `FX3`: first measured NOT MET on `FX9` (12.0 to 17.4 MB). Cause, by experiment: a region paint (`W4.10`, and on a window `W4.9`) started no generation of the host's text layout table (`W2.1`), so a long scroll filled it to its ceiling of 2,048 entries and nothing was released until the next whole paint. Corrected in this item: each entry records where its ink was drawn, and an entry that two region paints in a row painted over without drawing it is released; an entry elsewhere on screen stays, a region paint that does not cover an entry's place neither counts nor resets, any draw resets, and a whole paint behaves as before. With it clause 1 is met in 5 of 5 on both fixtures (`FX9` about −118,000 B, `FX3` 164,784 to 1,528,944 B), and the `Tree` scroll's layout work falls from 16,288 (3,220 created and 13,068 laid out again per draw) to 4,800. Its cost, not judged in time: 24 B per entry (88 to 112 B), one transform read per draw, one pass over the table per completed region frame. A table limited to 64 entries also meets the clause but more than doubles the re-layouts (29,608 against 13,068) and was not taken. On WARP clause 1 is NOT MET (`FX9` 8.2 to 11.5 MB, down from 37.7 to 45.6; `FX3` 4.9 to 5.9 MB): the bytes the library and the test allocate are identical on both adapters (90,850 to 92,322 B over the `Tree` phase) while the heap grows 52.5 MB only on WARP, so the growth is not the library's; that it is WARP's rasterizer is inferred. The other two clauses were restated by the developer on 29 November 2026, who decided that the device is kept while a window is hidden: creating the Direct3D device alone costs 54.3 to 55.8 MB of private bytes on the RTX 5080 (0.92 MB on WARP), and the whole device stack 57.6 to 58.2 MB (2.1 to 2.4 MB on WARP). `FX13`, after the second hide within 1 MB of after the first: met in 5 of 5 on hardware (at most 643,072 B), 4 of 5 on WARP. Idle native window at most 8 MB private above its device stack at 1080p: 7.2 to 8.8 MB on hardware, MET IN 3 OF 5, all of it added by the first frame; 10.7 to 11.6 MB on WARP, 0 of 5. Against the original wording both lines are 0 of 5 everywhere (about 65 MB). Measured and not built, beside that decision: on the RTX 5080 releasing the device returns about 43 MB, 52.7 to 53.7% of what creating it and drawing a first frame cost; what is not returned grows from one cycle to the next (41.5 MB after the first release, 52.6 MB after the second in the first run); creating the stack again to a first frame takes 101 to 164 ms on a shared machine, not judged. A side effect of the correction, removed since by a follow-up commit of 30 November 2026 (recorded under `W6.3`): `Tree` expand and collapse on `FX11` created more layouts than before (for example 101 against 38 at 240 Hz in the embedded host), about half of what a release at the first absence gave. Cause shown by a trace of the table's misses: a sliding row's layout box landed on neighbouring float heights (one string at 27.9999962, 28 and 28.0000038; only 131 of 479 misses at exactly 28), each a separate key, which the table used to hide by keeping every variant. The `Tree` now gives a sliding row the box it has at rest, and with the release on an expand creates 6 layouts at every rate on both hosts (6 against 101 at 240 Hz in the embedded host), with 0 differing pixels in the sampled frames. `FX12`'s value phase is unchanged (2 against 2). Found on the way: the test runner's entry function reserved 21,600 B of stack under every test, and the 64-level stack-headroom test of `EditorControls` had −76 to +1,604 B of margin over ten processes of one binary (it failed 1 run in 10); the runner now reserves 392 B there and the margin is about 22 KB, in a commit of its own that changes no test and no product code. `W9.1`'s hide figure is corrected from this item's swept probe. The receipts carry the hashes of the sources their binaries were really built from, which for two of them differ from the commit in two files, named in the receipt. Not run: ARM64; the gallery; the Release and ASan lists beyond `Embedded`, `WindowHost`, `Grid`, `Tree`, `Rendering`, `Control`, `NewControls` and `EditorControls`; ASan `Rendering` to its end (stopped by another item's timeout, since corrected). The committed `FX5` fixture receipts still carry the unswept hide figure and are regenerated at closeout. The independent review (30 November 2026, of this item's two commits and of the stable text box commit) proved a repeating cost of the release rule and showed three statements false; all of it is corrected (the end of this cell). (1) A label that a clipping control cuts at its own edge (shown on a `Tree`; inferred for `Grid`, `TextField`, `ComboBox`, `RichTextEditor` and `TabControl`) records its uncut ink as its place, so a region paint of a neighbour meets that place although the control is not painted, and the entry is released while its text is on screen: over 100 cycles of two neighbour repaints and one selection change, 500 releases and 500 layouts created again where a correct rule gives 0; pixels are unchanged. So "an entry elsewhere on screen stays" is false for such a label. (2) The probe's statement that a heap created without serialization is skipped is false: locking it succeeds and excludes nobody, so it is walked while its owner may use it; by reading, a heap destroyed during the walk is not guarded either. (3) The receipt stamps are not true: six hashes of the two receipts of the correction match no commit, and the two files named as differing for two other receipts are not the ones that differ. The review's own runs, three fresh processes each, agree on clause 1 (`FX9` −117,984 to 78,272 B, `FX3` 196,496 to 459,600 B) and on the second-hide line (at most 663,552 B on hardware; 3 of 3 on WARP) and do NOT agree on the idle line: 8.32 to 8.46 MB, 0 of 3 against 8,000,000 B. Found sound: the lifetime of a released layout (ASan reports nothing), the covering test under transforms and scales, a string drawn at several places, and the stable text box (0 of 456 frames differ around 57 baseline-rounding boundaries found by bisection at five scales). The corrections (30 November 2026, two commits). The place an entry records is its ink cut to what can be seen: the host keeps a bound for the text being painted, narrowed by every clip a scroll viewport sets and by the extent of a control that clips its own text, with the mapping the culling uses and rounded inward, and an absence is counted only for a frame whose drawing ended without an error. With it the review's scene and every other scene with clipped text on screen gives 0 releases, with the same pixels. A draw with no visible ink (a row drawn wholly outside its control's clip) takes as its place the visible part of the control that draws it, computed only in that case; where that cannot be computed the place stays empty and no region paint releases the entry, which the contract states as the last resort. This rule replaced two that measurement refuted. Keeping such an entry until a whole paint leaks the rows that leave through an overscan zone: in the new test 31 entries are resident after 20 steps and 91 after 80, against 12 and 12. Releasing it after two paints that do not draw it, the rule first chosen for these corrections, made a steady scene lose and rebuild its layouts: 150 releases and 150 layouts created again over 30 cycles of a scroll panel with a neighbour repainting, 145 with a caret blinking inside it. Under the rule built those scenes give 0 releases and the overscan test 12 entries; `FX11`'s expand creates 6 layouts on both hosts at every rate, and its collapse 7 on the embedded host, as before, and 7 at every rate on the window host (6, 6, 5 and 5 before: the price of the rule; that the seven are the overscan rows and the chevron's other glyph is inferred). Draws with no visible ink are rare: none on `FX9`, `FX3` and `FX12`, 3 to 34 per `Tree` phase of `FX11`. The original measurements walked the process heap and heaps with the low-fragmentation front end. Hosted ARM64 exposed that flag on an unserialized heap. Since 3 December ordinary samples walk only the process heap, and a test may explicitly supply a private serialized heap it owns. The probe lists every skipped heap and excludes its bytes. It bounds each walk and guards access faults through query, lock, walk and unlock. The earlier G13 figures retain their original heap population. A test raises an access fault in the middle of a walk of a heap it owns and shows the heap counted as faulted, its lock released and the process going on. The three heaps now skipped held 19,664 B and 0 B of growth, so no figure above moves because of them. Not guarded, and stated: a heap destroyed during a walk that reads without faulting. The receipts were measured again on binaries built from the committed sources, and their stamps check (132 hashes, 0 problems). Gate figures of the corrected commits, x64 Release, RTX 5080, five fresh processes. Clause 1: `FX9` −494,256 to −117,984 B and `FX3` 394,288 to 1,540,304 B, met 5 of 5; with the region release switched off the same binary gives 16,818,704 B on `FX9`, so the clause still sees the defect it was written for. After the second hide: 647,168 to 917,504 B above the first, met 5 of 5. Idle native window: 7,098,368 to 8,916,992 B above its device stack, 5 of 5 against the 9 MB the developer set on 30 November 2026 and 2 of 5 against 8,000,000 B, the bound the committed test and receipts still print. Recorded and not judged, on WARP: clause 1 7.7 to 14.4 MB on `FX9` and 5.0 to 10.0 MB on `FX3`; idle window 10.5 to 11.9 MB. Over `FX9`'s `Tree` scroll the live bytes of the walked heaps grow 49.7 MB on WARP and stay flat on hardware while the library's own allocations are equal on both, so the growth is not the library's and is not in a skipped heap; that it is WARP's rasterizer stays an inference. An entry of the table is 112 B (88 before): 23 B of fields and 1 B of padding. Proofs on the corrected commits, whose tree is the landed one apart from this plan: the whole Debug list with the tooling tests; nine ASan suites, of which `Embedded` ("the UI Automation client starts") and `WindowHost` (`TestPartialPresentFx1CaretFlipOnWarp`: 3 presents for one caret flip, passing alone twice) failed once and passed in a rerun; Release `Embedded`, `WindowHost`, `Rendering`, `Tree` and `Grid`; the frame verifiers count 0 mismatches, and no scene fails `W4.9`'s check outside the region. Not run: the caret and overscan scenes on a window host (embedded host only); ARM64. Known gap: the trace points between two memory samples carry figures without the counts of walked and skipped heaps. The narrow review of the corrections (30 November 2026) reproduced the gate figures, found the receipts' stamps true and the overscan scene sound on a window host in both modes (12 entries after 100 and after 400 steps), and proved one defect and one gap of the probe; both are corrected on 1 December 2026 (the last paragraph of this cell). Its figures, three fresh processes on the RTX 5080: clause 1 −118,000 B on `FX9` and 216,544 to 396,560 B on `FX3`, and 15,340,752 B with the release off; second hide at most 647,168 B; idle window 7,323,648 to 8,527,872 B, 3 of 3 against 9 MB. (1) A leak. Text whose control has less than one whole pixel visible gets an empty place, and no region paint releases an entry with an empty place. A scroll panel of 4,000 `Label`s scrolled by fractional steps, with region paints only, grows the table in a straight line: 85 to 100 entries after 1,500 steps at 96 and 120 DPI and 59 to 63 at 144 DPI, on both hosts and in both presentation modes, against 12 with whole-pixel steps. Only the table's ceiling of 2,048 entries stops it, which is the retention this item exists to remove. The cause is inferred from the code and from the growth rate, which follows one over the step in pixels, and is not shown by a counter: the last paint of a `Label` leaving the viewport draws no visible ink while a sliver of its extent under one pixel is still visible, and the visible part of the control, rounded inward, is nothing. So the last resort of the rule above is not rare under fractional scrolling, and the sentence that a long scroll no longer fills the table is false for that shape. (2) The probe skips every heap without the low-fragmentation front end. That includes a serialized heap of a fixed size (a 32 MB heap holding 8 MB is in no figure) and, under a debugger, every heap but the process heap; nothing in the gate fails if growth moves into a skipped heap. By reading: the walks taken between two memory samples feed the peak of clause 1 while their outcomes (walked, skipped, faulted, bounded) are dropped; the command that writes the judged receipts asserts nothing; the fault test raises its fault between two calls of the walk, never inside one. Stale or false sentences: a passage of the contract still carries the figures of before the corrections and the idle bound of 8 MB; "a receipt states the heaps skipped beside every figure" is false for the walks between samples. Not reached: a scene per text-clipping control on both hosts (by reading, no path was found where a place is larger than what is seen), long hover and caret runs, failure injection under ASan. The corrections after the narrow review (1 December 2026, two commits, not reviewed again). The rule for an entry's place has three parts: a draw with no visible ink keeps the entry's place; an entry with no place takes the visible part of the control that draws it, rounded outward; and every completed region paint that paints over a place without drawing the string there counts as an absence. Each entry keeps up to two places, each with its own count; a place is dropped at its second absence in a row, and an entry with no place left is released. A string drawn at three or more places joins the place it enlarges least, and that union is released only by one rectangle enclosing it: the one case that still waits for a whole paint, stated in the contract. On a window host a region frame's absences count only after its present succeeded (a frame whose present reported the device removed released one entry before). An entry is 128 B (112 before). Figures, x64 Release: a scroll panel of 4,000 `Label`s scrolled by fractional steps keeps 11 to 12 entries after 100 and after 1,500 steps at 96, 120 and 144 DPI, for steps of 2.6, 7.3 and 13 DIP and of half a pixel and for a session that reverses, on both hosts and in both presentation modes (85 to 100 before, by the review's run); a string at two places is released after 4 region frames (never before); a failed present releases 0 entries. The earlier guarantees hold: the overscan strip stays at 12 entries; 23 embedded and 13 window scenes with clipped text give 0 releases and the layouts created with the release off; a strip with a repainting neighbour, a caret and a repainting control give 0 releases; `FX11`'s expand creates 6 layouts and its collapse 7 on both hosts at every rate; `FX9`'s `Tree` scroll creates 4,800. The probe: nothing can be read safely from a heap it skips (the walk, the compaction and the validation all take the lock such a heap lacks), which the contract now says; every sample and every trace point carries the counts of heaps walked, skipped, faulted, bounded and failed, a debugger flag and the identity of the skipped heaps; and a measurement is invalid, and fails the suite check, the receipt command and the gate tests, when a walk faulted, was bounded or failed, when there are more heaps than the probe lists, when a debugger is attached, or when the set of skipped heaps changed during the run. A test shows 8 MB in a serialized heap of a fixed size skipped and named. The memory figures themselves stay printed verdicts and never fail a test; the test's bound and the receipts' verdict are the developer's 9 MB, and on WARP every line is printed as recorded and not judged. Gate figures, RTX 5080, x64 Release, five fresh processes, every run a valid measurement, taken while other builds ran on the machine: clause 1 −117,984 B on `FX9` and 369,536 to 481,920 B on `FX3`, met 5 of 5, and 20,160,784 B with the region release off; second hide 626,688 to 753,664 B, met 5 of 5; idle window 6,991,872 to 9,207,808 B, met 3 of 5 against 9 MB. Proofs on the corrected commits, built on the tip that held the `W4.9` corrections: every test of the item in Debug and in Release, the table's lifetime tests under ASan, the frame verifiers at 0 mismatches and 0 differences gone after one repaint, `validate.ps1`. Not run: the `Rendering` suite as a whole; the new tests against the uncorrected product code (the figures before are the review's). Not attributed: the scroll steps of the overscan sessions repaint whole on both hosts, and on a window host pointer moves over a `Tree` present whole in 1,600 of 2,000 steps (reason printed: full region), so that session checks the bound only. Not covered, and stated: a fault raised inside one call of the walk. Stale until measured once at closeout: every receipt of this item and every fixture receipt (new counters and fields). Found on the merged tip the same day, by a Debug run of the `Rendering` suite: the two window-host tests of these corrections exceed the 300 s a single test may take (`TestRetainedTextLayoutsWindowScrolledLabelsStayBounded` 371 s alone in Debug and 215 to 230 s in Release by their own logs; `TestRetainedTextLayoutsWindowLongRegionSessionsStayBounded` 145 s and 200 s), so the suite ends in a timeout; they had been run without that limit. Corrected the same day (one commit, tests only): the tests of the item's file that ran over a minute are 37 tests now, each alone at most 21.8 s in Debug and in Release and 57.5 s under ASan (before, alone and without the limit: 337.5, 256.5 and 1,768.3 s for the window labels; 142.6, 217.0 and 717.5 s for the window sessions; 114.5, 116.7 and 198.4 s for the clipped window scenes; 69.4, 15.7 and 114.7 s for the embedded labels). In Release the time was the presented frames, about 8.9 ms each; in Debug and under ASan it was the scene of 4,000 `Label`s (137 ms per verified step against 23.5 ms with 400 in Debug; 677 against 106 ms under ASan; that it is the verifier's whole reference paint and the walk over every `Label` is inferred from those figures). A window labels session is now 600 steps over 500 `Label`s in both presentation modes; the embedded matrix keeps 1,500 steps over 4,000. The power of the shortened sessions is shown by undoing the fix (x64 Release): making an empty place immune, or rounding inward, does not bring the leak back alone, because a draw with no visible ink keeps the entry's place; with that part undone too, a window session holds 47, 50, 42 and 21 entries after 600 steps of 2.6, 7.3, 13 and a third of a DIP against the bound of 13, the embedded sessions 36 to 164 after 1,500 steps, and all 10 labels tests fail; restored, they pass at 11 to 12. The other sessions (`Tree`, `Grid`, `RichTextEditor`, overscan, hover) hold the same counts with the fix undone: they do not have this leak's shape and keep their bounds. The `Rendering` suite then runs to its end in Debug in 581.6 s with 19,144 region frames verified, 0 mismatches and 0 differences gone after one repaint. Not run: the fix undone in Debug or under ASan; the clipped window scenes with a mutation (they are the same 13 scenes, divided). The receipts were measured once more on 2 December 2026, on the tree that closes step 2 (x64 Release, one build, five fresh processes, every run a valid measurement; the developer may have been working at the desktop). On the RTX 5080, judged: clause 1 −117,984 B in four runs and 78,272 B in one on `FX9`, and 370,192 to 464,032 B on `FX3`, met 5 of 5; 14,479,648 B on `FX9` with the region release off; second hide 368,640 to 774,144 B, met 5 of 5; idle window 9,379,840, 8,904,704, 7,991,296, 8,126,464 and 8,118,272 B above its device stack: met in 4 of 5 against 9,000,000 B, the first process over. That first process was the first run of the test program after the build, and all of the idle figure is its first frame, which grew the heap by 3,866,624 B against 2.24 to 3.30 MB in the others; that something warming up causes it is inferred. Over the three sets taken since the bound was set, 12 of 15 runs are under it and the highest is 9,379,840 B. On WARP, recorded and not judged: clause 1 8.10 to 9.43 MB on `FX9` and 5.00 to 5.69 MB on `FX3`; second hide −241,664 to 1,462,272 B; idle window 10.08 to 11.37 MB. The device stack itself costs 56.6 to 58.4 MB on hardware and 2.08 to 2.57 MB on WARP. The 53 fixture receipts of `FX1` to `FX3` and `FX5` to `FX14` are replaced with the same names and adapters (none carried the heap walk before); `FX4`, which takes the keyboard focus, was retaken apart on 3 December 2026 (`W0.4`), and the cold-start receipt of `FX13` is left as it was. A check that is not part of the repository recomputed 686 input hashes of 59 receipts from their commit and found 0 problems; no committed tool verifies a receipt's stamp against a commit (`validate.ps1` checks the form only), which is a gap to close in a later item. Restated by the developer on 2 December 2026, after these runs: the idle line is at most 10 MB (10,000,000 B); judged against it, all 15 runs of the three sets are met. The bound is changed in the test, the contract, the testing specification and the fragment the same day, and the receipts that print it are measured again from that tree (the window receipt and the 53 fixture receipts; the other receipts of this item stay those of the afternoon): idle window 7,970,816, 7,204,864, 7,761,920, 8,245,248 and 7,057,408 B on the RTX 5080, met 5 of 5 against 10,000,000 B; on WARP, recorded, 11.44 to 12.39 MB; second hide 643,072 to 897,024 B on hardware, met 5 of 5. No assertion reads the bound: it feeds the printed verdict and the receipt only. In Debug the same line prints 10.4 to 11.1 MB on hardware; Release is the figure of record. | A committed check of receipt stamps, as a later item |

## Decisions carried into this plan

Decisions taken in the archived documents that still bind, and where each now lives.

| Decision | Taken | Now |
| --- | --- | --- |
| Retained scene through Direct2D command lists, subject to a spike | 12 November 2026 | `A4`, `W4.0`–`W4.9` |
| A per-view cap on retained operations and tile bytes in the performance contract | 12 November 2026 | `W4.3`, `W9.8` |
| Composition presentation by default | Not decided; evidence requested | `A5`, `W0.9` |
| DxUi owns no worker but may borrow a scheduler | 12 November 2026 | `A10`, `W10.2` |
| `WM_POINTER`, pen and DirectManipulation in native hosts; pointer identity in embedded dispatch | 12 November 2026 | `A13`, `W5.8`, `W5.10` |
| API revision 6 content | 12 November 2026; widened 26 November 2026 | `A8`, `W3.5`, `W7.1` |
| A DxUi-owned GPU backend only under an entry condition | 12 November 2026 | `W10.4` |
| A popup keeps publishing every row to UI Automation | 7 November 2026 | `W8.2` keeps it; publication becomes incremental |
| Minimum system Windows 11 version 25H2 | 13 November 2026 | `A1` |

## Not in this plan

New controls other than `Expander` (`W5.15`) and application features are outside the four goals (`A14`): a command
palette, find in UI, an
automation read interface, an inspector with frame capture, a streaming rich view, inline suggestions, spelling,
theme generation from a seed color and gesture behaviors, with the property-binding and command mechanisms they need.
The developer's order for them (inspector, streaming view, command palette, automation interface, then the rest) is
recorded in the archived [frontier plan](../Done/Frontier_2026-11-11.md); they need their own plan before any work
starts.

## Risks

| Risk | Mitigation |
| --- | --- |
| Replaying a retained command list is not cheaper than painting, or text snaps differently after translation | `W4.0` go criteria before any migration; `W4.10` otherwise |
| A control's `Paint` reads state that nothing invalidates, so a retained drawing goes stale | `W4.5` verifier in Debug and ASan Debug; the `W0.5` oracle; consumer controls opt in (`A4`) |
| A command list references a bitmap that is later updated in place | Bitmap content revision is part of the resource epoch (`W4.1`); the verifier covers it |
| Retained scenes and layers grow memory without a number | Caps reported in `EmbeddedStatistics` and trimmed at preparation start only (`W4.3`, `W9.8`); `G13` |
| A partial frame shows stale pixels on some adapter | `W0.6` on WARP and hardware in both presentation modes; the full-present fallback stays (`W4.9`) |
| Code reads the render target before present and sees an older frame outside the dirty rectangle | Such readers request a full frame (`W4.9`, `W5.12`) |
| A latency-1 waitable swap chain blocks or deadlocks | Flag passed to `ResizeBuffers`, wait before every native render, credit tracking and a timer for ticks without a present (`W3.6`); a ten-skip regression test |
| A stale control pointer in pending deadlines, hover state or dirty regions after detach | Central `ForgetControl` scrubbing (`W3.1`); ASan detach and popup-close fuzz steps in `W0.5` |
| DirectManipulation breaks keyboard, wheel or UI Automation scrolling parity | One viewport model for every input; parity gate; opt-in per scroller on failure (`W5.10`) |
| A thread-pool wait races host teardown | Close the wait and drain callbacks before releasing the swap chain; detach fuzz under ASan (`W3.6`) |
| A UI Automation client attaches late and sees an empty tree | Synchronous, freshness-checked build when the provider is first queried (`W8.1`) |
| A published accessibility snapshot is mutated while a UI Automation thread reads it | Structural sharing, never in-place mutation (`W8.2`) |
| Reuse across edits shows stale math, diagrams, images or tables | Exact content keys, never a hash alone; bounded caches; the `W0.5` oracle against a fresh preparation (`W2.3`, `W7.5`) |
| A motion change surprises a consumer | Tokens, guideline and harness gallery captures per item (`A11`); reduced motion and High Contrast unchanged |
| A timing verdict is taken on noise | `W0.2`: hardware only, same-binary noise floor per metric, equivalence testing against a declared margin |
| MSVC Debug iterator debugging allocates inside a `noexcept` move | Construct in place and swap; verify x64 Debug and ASan Debug (`W2.6`) |
| API revision 6 churn across consumers | One declared surface (`A8`); each consumer migrates in its own repository |

## Closeout

1. Every accepted item is ticked with its commit, its receipt under `Measurements/PerformanceAndMotion_2026-11-13/`
   and its tests.
2. Budgets `G1`–`G15` each have a receipt, or §1 records the decision that changed the target.
3. `validate.ps1`, `format.ps1 -Check` and `Tools/Test-Changelog.ps1` are green. `test.ps1` passes in x64 Debug,
   Release and ASan Debug, and all three ARM64 configurations build. Native ARM64 runtime is claimed only after native
   execution.
4. `Menu`, `NativeTextInput` and the menu resource fixtures run through `test.ps1 -Interactive` with the developer's
   agreement to the time.
5. Normative behavior moves into the owning contracts; `docs/performance.md`, `docs/hosting.md`, `docs/upgrade.md`,
   the design system, `docs/controls.md` and the gallery are updated. The plan then moves to `Specs/Plans/Done/`.
   Consumer adoption of API revision 6 is never closed here.

## Appendix: where the archived items went

| Archived item | Now |
| --- | --- |
| `P0.1` | `W0.1` Work counters |
| `P0.2` | `W0.4` Fixtures and baseline receipt |
| `P0.3` | `W0.5` Incremental-versus-fresh oracle |
| `P0.4` | `W0.6` Presented-frame truth test |
| `P1.1` | `W2.2` `ComboBox` popup layout |
| `P1.2` | `W2.4` Popup paint and devices |
| `P1.3` | `W2.7` Text field paint |
| `P1.4` | `W1.5` Text correctness; `W2.7` Text field paint |
| `P1.5` | `W8.2` Incremental publication |
| `P1.6` | `W1.3` UI Automation conformance; `W8.1` Client gate |
| `P1.7` | `W2.5` `Grid` data paths; `W2.6` `Tree` data paths |
| `P1.9` | `W7.6` Code blocks |
| `P1.11` | `W7.6` Code blocks |
| `P1.12` | `W1.1` Host recovery and input |
| `P1.13` | `W7.8` Image decode |
| `P1.14` | `W2.10` One way to assign a property |
| `P1.15` | `W1.4` TSF conformance; `W8.5` IME copies; `W8.6` Grapheme stepping |
| `P2.1` | `W3.1` One frame scheduler per host |
| `P2.2` | `W3.2` Caret clock |
| `P2.3` | `W3.3` Tooltip deadlines |
| `P2.4` | `W3.5` Embedded animation request |
| `P2.6` | `W3.4` Unseen motion |
| `P2.7` | `W3.6` Native pacing |
| `P3.1` | `W4.6` Region invalidation; `W4.10` Fallback if the spike says no |
| `P3.2` | `W4.7` Embedded partial preparation |
| `P3.3` | `W4.9` Native partial present and scrolling |
| `P3.4` | `W4.8` Culling; `W4.10` Fallback if the spike says no |
| `P4.1` | `W2.1` Retained text layouts; `W6.5` Glyph-run tier |
| `P4.2` | `W2.1` Retained text layouts |
| `P4.3` | `W6.1` Width-change reuse |
| `P4.5` | `W2.8` Format and brush caches; `W9.2` Video memory |
| `P4.6` | `W6.4` Text rendering parameters |
| `P5.1` | `W6.2` Measure cache in `Control::Measure` |
| `P5.2` | `W6.3` Layout invalidation scopes |
| `P5.3` | `W6.3` Layout invalidation scopes |
| `P6.1` | `W2.3` Reuse across edits; `W7.3` Position-independent chunks and viewport-first preparation; `W7.4` Text-input sync and flatten sites; `W7.5` Tables |
| `P6.2` | `W7.3` Position-independent chunks and viewport-first preparation |
| `P6.3` | `W7.2` Incremental parse reuse |
| `P6.4` | `W7.9` Hover and hit index |
| `P6.5` | `W7.7` Math and diagrams |
| `P7.1` | `W8.1` Client gate |
| `P7.2` | `W8.3` Build cost |
| `P7.3` | `W8.3` Build cost; `W8.4` Text provider |
| `P8.1` | `W9.1` Size probes and budgets; `W9.6` Control footprint |
| `P8.3` | `W2.5` `Grid` data paths |
| `V1` | `W5.1` Animation core; `W5.4` Motion in every control |
| `V2` | `W5.2` Animated assignment |
| `V3` | `W5.13` Crisp geometry in motion |
| `V5` | `W5.12` Materials |
| `V6` | `W5.7` Scrolling feel |
| `V7` | `W5.6` Connected transitions |
| `V8` | `W5.13` Crisp geometry in motion |
| `F0.1` | `W0.1` Work counters |
| `F0.2` | `W0.4` Fixtures and baseline receipt |
| `F0.3` | `W0.5` Incremental-versus-fresh oracle |
| `F0.4` | `W0.6` Presented-frame truth test |
| `F0.5` | `W0.7` Hardware attribution receipt |
| `F0.6` | `W0.2` Timing that can say yes |
| `F0.7` | `W0.8` Trace provider |
| `F0.8` | `W0.11` Evidence anchors |
| `F0.9` | `W0.9` Presentation-mode comparison |
| `F1.0` | `W4.0` Spike and go/no-go; `W4.10` Fallback if the spike says no |
| `F1.1` | `W4.1` Retention mechanism |
| `F1.2` | `W4.2` Parts for self-painting controls |
| `F1.3` | `W4.3` Raster promotion and retention cap; `W9.8` Retained-scene and layer caps |
| `F1.4` | `W2.4` Popup paint and devices; `W4.4` Nine-slice shadows |
| `F1.5` | `W4.5` Paranoid verifier |
| `F2.1` | `W4.6` Region invalidation |
| `F2.2` | `W4.7` Embedded partial preparation |
| `F2.3` | `W4.9` Native partial present and scrolling |
| `F2.4` | `W4.8` Culling |
| `F3.1` | `W3.1` One frame scheduler per host |
| `F3.3` | `W3.5` Embedded animation request |
| `F3.4` | `W3.6` Native pacing |
| `F3.5` | `W3.7` Input latency |
| `F4.1` | `W5.8` Pointer input |
| `F4.2` | `W5.9` Compositor layers; `W9.8` Retained-scene and layer caps |
| `F4.3` | `W5.10` Independent scrolling |
| `F4.4` | `W5.11` Compositor animations |
| `F4.5` | `W5.12` Materials |
| `F5` | `W5.5` Layout transitions |
| `F5.1` | `W2.10` One way to assign a property |
| `F5.2` | `W5.2` Animated assignment |
| `F7.1` | `W10.1` One virtualizer |
| `F7.2` | `W10.2` Borrowed scheduler |
| `F7.4` | `W10.3` Asynchronous models |
| `F8` | `W10.4` DxUi-owned GPU backend |

The archived documents under `Specs/Plans/Done/` hold the full original text of every item.
