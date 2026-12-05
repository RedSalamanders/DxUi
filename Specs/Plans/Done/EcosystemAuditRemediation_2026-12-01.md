# DxUi ecosystem audit remediation

**DONE · closed 5 December 2026 at `980cc94db`**

Planned 1 December 2026 against main `9b38ee543` and Performance and Motion `fa251cf95`; implemented via [PR #382](https://github.com/RedSalamanders/DxUi/pull/382) and [PR #383](https://github.com/RedSalamanders/DxUi/pull/383), and qualified across native x64 and ARM64 (`regression`, `test-gate`, and `production`) in hosted [`Qualify main Release` run `47510441293`](https://github.com/RedSalamanders/DxUi/actions/runs/47510441293). See the [qualification measurement receipt](../../../Measurements/EcosystemAuditRemediation_2026-12-05/README.md).

Review the exact performance branch before implementation. The audit used `d7c184a3f`. Follow-up `7f4827aa1` repaired nested capture during initial batching and left the later-sibling dispatch question open. Main's hosted Release evidence at `34a7d5924` backs the admitted main inputs. Keep the performance branch, API 6 producer, and native consumer receipts separate.

Use this plan for the open audit fixes and characterization. Update the linked Remaining Work, Performance and Motion,
and explicit-state-machine items when a shared slice advances. [Remaining work](../WIP/RemainingWork_2026-11-04.md) ·
[Performance and Motion](../WIP/PerformanceAndMotion_2026-11-13.md) · [Explicit state machines](../WIP/ExplicitStateMachines_2026-11-10.md).

The [PR #374 review and closeout](PR374Closeout_2026-12-03.md) records the 22 delivered items, the review
dispositions and the native Release qualification on the merged tree.

## 1. Paint and host lifetime

### DX-01 Scope DXGI association to the actual factory owner

- [x] Trace shared factory and swap-chain lifetime across top-level windows and child hosts. DXGI replaces the factory's previous association on a subsequent call. Establish an ownership route that preserves the intended Alt+Enter policy for the supported host combinations. Separate recoverable association refusal from failures that invalidate the chain. (`SharedWindowHostGraphicsResources` tracks a refcounted per-top-level-HWND `IDXGIFactory2` via `CreateDXGIFactory2(0, ...)`; `MakeWindowAssociation(topLevelHwnd, DXGI_MWA_NO_ALT_ENTER)` runs once per top-level factory, keeping usable chains on recoverable association refusal and routing `IsDeviceLossHResult` to `recoverDeviceLoss`; verified by `TestWindowHostPerTopLevelDxgiFactoryIsolatesTwoTopLevelHosts`, `TestWindowHostPerTopLevelDxgiFactoryRefCountsChildHostsAcrossOwnersAndDetachOrders`, and `TestWindowHostMakeWindowAssociationFailureSeparatesRecoverableFromDeviceLoss`.)
- Exercise two top-level hosts, multiple child hosts, and recreation or detachment in both orders. Verify the policy and each usable swap chain, including failure returned by the association call. Share the result with consumers adopting API 6. [Window swap-chain setup](../../../src/Controls/DxUi.WindowHost.cpp#L5653) · [Win32 host contract](../../Rendering/Rendering_Win32Host.md) · [DXGI association](https://learn.microsoft.com/en-us/windows/desktop/api/dxgi/nf-dxgi-idxgifactory-makewindowassociation)

### DX-02 Handle a missing brush without a false contract failure

- [x] On the performance branch, check brush acquisition before invoking `DrawPartial` or passing the pointer into D2D. Keep a recoverable graphics error on the owning recovery path and retain fatal behavior for actual invariant or allocation failures. Review fill, focus indicator, selection, caret, and accessibility focus decoration in main and branch paint paths. (`RichTextEditor::Paint` guards every `GetSolidBrush` role and uses checked `DrawPartial`/`TryDraw`; audited `Controls`, `TextInput`, and `EditorControls`; verified by `TestRichTextEditorNullBrushesSurvivePartialAndCompletePaint` and `TestRetainedRichTextNullBrushesAndRecovery`.)
- Force null brushes after a partial publication becomes current and during complete-layout paint. Verify safe abandonment or drawing omission, then render the current layout successfully after resource recreation. Check the matching rich document layout outcome as well as host draw accounting. [RichTextEditor](../../../src/Controls/DxUi.RichTextEditor.cpp) · [Failure handling](../../Core/Core_FailureHandling.md)

- PR #374 checks for an unavailable text brush before painting an already-published partial RichTextEditor view.
  The broader audit retains direct fault injection into that publication and coverage across the remaining paint roles.
  [Closeout evidence](PR374Closeout_2026-12-03.md#final-verification-and-integration).

### DX-09 Stop dispatch when a painting tree detaches

- [x] Compare the attachment or current-tree identity at callback boundaries in panel traversal, overlays, initial batch flush, and embedded traversal where shared. Keep the old tree and needed resources alive through the draw unwind. Retire pacer, formats, and shared attachment state at the owner-defined safe point. A weak token remaining alive does not imply the attachment remains current. (`ActivePaintTreeFrame` / `PaintTreeAccess::IsCurrent` checked across `ForEachPanelChildCallback`, `ScrollPanel`, `PageHost`, and `FlushInitialRootChildBatch` in native and embedded hosts; verified by `TestNativePanelStopsTraversalWhenChildDetachesOrReplacesRootDuringPaint`, `TestEmbeddedPanelStopsTraversalWhenChildDetachesOrReplacesRootDuringPaint`, and retained nested-capture tests.)
- Use a deterministic first child that detaches or replaces the root during paint. Assert no later child or overlay call on the retired attachment, safe clip/draw unwinding, and a clean next frame when reattached. Retain the distinct nested-capture test. Treat an actual UAF as unproven until an ownership trace or run witnesses it. [Panel traversal](../../../src/Controls/DxUi.Controls.cpp#L1656) · [Existing branch plan and tests](../WIP/PerformanceAndMotion_2026-11-13.md)

- PR #374 verifies that native paint-time root replacement discards the old capture and that the replacement
  paints a complete frame. The final matrix also exercised embedded page replacement and early exit in Grid and Tree
  paint callbacks. [Closeout evidence](PR374Closeout_2026-12-03.md#final-verification-and-integration).

### DX-10 Stop unnecessary partial work once the next paint is whole

- [x] Preserve the specified immediate whole-target fallback for new ink escape and clip-dependent cuts. Stop iterating dirty rectangles after the current clip is balanced and a whole repaint is required. Verify or clarify the definition of pixels painted so the counter does not hide work attributed to fallback. Cover both native and embedded hosts. (Loop break retained on both hosts; `frame.pixelsPainted` documented in `Rendering_Win32Host.md` and `Rendering_EmbeddedD3D11.md`; disjoint-rect fallback verified on WARP via `Embedded.Tests.PaintRegions.h` and `Controls.Tests.PartialPresent.cpp`.)
- Use disjoint dirty areas where the first triggers fallback. Compare final pixels with a clean whole frame and measure paint callbacks and pixels visited. [Partial-present contract](../../Rendering/Rendering_Win32Host.md) · [Embedded host](../../Rendering/Rendering_EmbeddedD3D11.md)

### DX-11 Preserve deferred damage across redraw suppression

- [x] Trace `WM_SETREDRAW`, ancestor hide, ordinary show, minimal invalidation and deferred region lifetimes as distinct transitions. Retain pending damage or require the next frame to be whole when it was dropped and the compositor's contents are uncertain. Keep explicit redraw and minimize behavior compatible. (`ControlHost::DropDeferredPacedFrame()` marks `RequireWholeFrame(WholeFrame::kShown)` and `PaintExtentAccess::MarkFull(*this)` whenever `! visible()` drops deferred damage; verified with `WM_SETREDRAW`, restore without `WM_SHOWWINDOW(TRUE)`, hide/show, and `ScopedWindowRedrawBlock` in `Controls.Tests.PartialPresent.cpp`.)
- Verify a deferred region dropped during parent redraw suppression, restore without `WM_SHOWWINDOW(TRUE)`, and a later targeted invalidation. Assert current pixels and bounded wake scheduling. Include ordinary hide/show and the existing redraw-block helper. [Win32 frame lifecycle](../../Rendering/Rendering_Win32Host.md)

### DX-12 Keep allocation failures in their existing fatal category

- [x] On the performance branch, compare the six flagged `WindowHost.cpp` broad exception handlers to the exact current head. Where allocated work reaches those handlers, route `std::bad_alloc` to `Failure::FailAllocation` before the broad handler. Use existing failure probes to verify category and once-only reporting. This slice changes diagnostics and classification for already fatal paths. (Verified `Foundation.Tests.Failure.cpp` cases and `TestWindowHostAllocationFailureReportsAllocationCategoryOnce` through `WindowHost` boundaries.) [Failure contract](../../Core/Core_FailureHandling.md)

## 2. Accessibility and scheduling on main

### DX-07 Use the published clipped reveal-button geometry

- [x] Resolve the password reveal button's `IsOffscreen` against the same snapshot and transformed/clipped rectangle as `BoundingRectangle`. Preserve enabled, content, and navigation properties of available buttons. (`DxUi.Accessibility.cpp` computes `IsOffscreen` via `FindSnapshotFragmentBounds`; verified in native `Controls.Tests.AccessibilityScrolledControls.cpp` and embedded `Embedded.Tests.EmbeddedUia.h`.)
- Scroll a focused text field fully and partially past an ancestor clip. Check bounds, hit testing, and offscreen properties before and after restoring it. [Reveal provider](../../../src/Controls/DxUi.Accessibility.cpp#L9099) · [Accessibility contract](../../UI/UI_InputAndAccessibility.md)

### DX-08 Publish scroll-driven snapshot changes without polling

- [x] Connect admitted scroll offset changes to the existing accessibility geometry publication route. Diff relevant bounding-rectangle and offscreen changes for listening clients. Preserve geometry coalescing, apply the current offset to new query readers, and keep Win32 and embedded notification boundaries safe against reentrant callbacks. (`AccessibilityRecordAspect::Scroll` counted in `geometryMarks` and diffed under `UiaClientsAreListening()` across scrolled controls and reveal buttons; verified in native `Accessibility` suite and `Embedded.Tests.EmbeddedUia.h`.)
- Verify pointer-free scroll, one bounded coalesced update for a burst with a listener, zero extra event work without a listener, clip correctness, and stale-result rejection after root change. [ScrollPanel offset](../../../src/Controls/DxUi.Controls.cpp#L11108) · [Snapshot diffs](../../../src/Controls/DxUi.Accessibility.cpp#L14949)

### DX-03 Yield hidden hosts and make dispatcher reentrancy explicit

- [x] Trace hidden-through-ancestor against frame suspension, tooltip show/cancel, hover and redraw. Move the hide transition into the existing visibility authority so a pending tooltip cannot schedule a hidden paint. Detect overflow or saturate deadline math according to the dispatcher contract. (`ControlHost::SetTooltipDelayed` and `OnFrameScheduleChanged` route `! IsHostWindowEffectivelyVisible(_hwnd)` through `_hiddenThroughAncestor`; `AdvancePacedTimeline` saturates QPC arithmetic.)
- [x] Characterize shutdown during callback dispatch, resubscription, and due-tick calculation at the supported limits. Route actual state-machine changes through the existing DXUI-SM slices. Verify visible restoration, hidden zero-wake behavior, and no lost or duplicate callbacks. (`AnimationDispatcher` tracks `_dispatchEpoch` across `Shutdown()` and `OnTimerTick`; verified by `TestFrameScheduleHiddenAncestorTooltipYieldsAndRestores` and `TestAnimationDispatcherShutdownAndSaturationAtSupportedLimits`.) [Window scheduling](../../Rendering/Rendering_Win32Host.md) · [Animation dispatcher](../../../src/Support/AnimationDispatcher.h)

## 3. Text, layout, and API acceptance

### DX-04 Bound Rich Source navigation without changing caret semantics

- [x] Verify near-caret projection inside an enclosing fence or Markdown block against the complete semantic interpretation. Use bounded context where possible and keep existing caret affinity and source/display mapping for Home and End. Optimize the full-projection path only after the mapping contract is explicit. (`DxUi.RichSourceWindow.h` bounds initial `Home`/`End` edge slices and expands only while display is empty, matching whole-document `ToSource` and affinity; verified by `TestRichSourceWindowHomeEndAreBoundedAndMatchWholeDocument` and `RichSourceWindowParity`.)
- Exercise long documents, fenced blocks, empty display spans, and both endpoints with independent source-offset expectations. Measure input-side shaping or parse work. [Rich Source window](../../../src/Controls/DxUi.RichSourceWindow.h#L317)

### DX-05 Characterize each separate control and text concern

- [x] Normalize or refuse non-finite offsets before comparing, invalidating, and publishing geometry. Add tests for NaN and extreme values through `Assign` and `ScrollPanel`. Measure cache growth across many distinct measures and add a documented lifetime or capacity only if retention can exceed the existing host budget. (Guarded `ScrollPanel`, `CardPanel`, `ProgressBar`, `StackPanel`, `TextField` non-finite inputs; verified via `TestAssignSettersRejectNonFiniteInputs` and `TestMeasureCacheBoundedRetentionAcrossDistinctConstraints`.)
- [x] Verify the edit-history reopening sequence and its merge bounds before changing Undo grouping. Separate the supported D2D/SVG loss codes of the call site from general swap-chain recovery. Add label fallback coverage for an unavailable format or brush. (Propagated DXGI/D2D device-loss codes from SVG creation in `DxUi.RichSemanticGeometry.cpp`; verified via `TestTextHistoryReopenAndMergeBounds`, `Embedded.Tests.RichImageFailures.h`, and `TestLabelPaintSurvivesUnavailableFormatAndBrush`.)
- [x] Keep a Rich read-only snapshot handshake separate from the existing Source-only API until lifetime, revisions, exact selection, downstream PM behavior, and consumer tests are defined. Coordinate RedTilde's RT-04 and proofing simplification through its receiving plan. [Controls](../../../src/Controls/DxUi.Controls.cpp) · [Layout](../../../src/Controls/DxUi.Layout.cpp) · [Text history](../../../src/Controls/DxUi.TextEditHistory.h)

### DX-13 Preserve prefix shaping in the transformed grid path

- [x] Store the actual shaped slice with a retained glyph-run entry, then rebuild that same slice and format when rotation or skew requires DWrite layout. Keep the explicitly permitted full-caption path, including any right-to-left shaping that needs it. Match measured bounds and logical origin. (`DxUi.Grid.cpp` disables prefix truncation for `FlowDirection::RightToLeft` or `MayReorderCellText` anywhere in the full text; verified axis-aligned, rotated, skewed, RTL, and LTR-prefix-with-trailing-RTL cases in `Embedded.Tests.GridGlyphRuns.h`.)
- Verify an axis-aligned witness and rotated/skewed draws of a long prefix-eligible caption, with the same visible output and bounded shaped units. Add an RTL witness so prefix reuse cannot corrupt trailing context. [Grid layout and draw](../../../src/Controls/DxUi.Grid.cpp)

### DX-14 Align window-local bounds, trim text, and clip comparison

- [x] Bound lexeme lookahead with the local string length. Cover a window ending on escape or CR and equivalent whole-document tokens. The inspected reads can reach the valid terminating NUL of the string and do not establish an out-of-bounds crash. (Verified `DxUi.MarkdownSyntax.cpp` lookahead bounds and added `TestMarkdownWindowBoundaryEscapeAndCarriageReturn`.)
- [x] Reconcile embedded trim documentation with actual `ClearCachedResources` behavior and verify affected resource-retention counters. Review raw clip-shape byte comparison for semantic equality, including signed zero and validated float inputs. Treat branch counts as checkout inventory. (`DxUi.Accessibility.cpp` uses finite-aware semantic float equality including `-0.0f == +0.0f`; `Rendering_EmbeddedD3D11.md` and `Embedded.Tests.PerformanceFixtures.h` verify `direct2dClears >= 1`, `deviceTrims == 0`, `immediateContextFlushes == 0`.) [Markdown syntax](../../../src/Controls/DxUi.MarkdownSyntax.cpp) · [Embedded rendering](../../Rendering/Rendering_EmbeddedD3D11.md) · [String access](https://eel.is/c++draft/string.access)

### DX-06 Qualify the exact API 6 interface and receivers

- [x] Document that SDK test status and released consumer support describe different scopes. Exercise the clock callback required by `EmbeddedHost::Attach`, animation request and lifecycle changes using the revision-6 fixture and each consuming host. Keep existing API 4/5 locks until each owner reviews its migration, rollback and qualification. (`docs/upgrade.md` and `Specs/Build/Build_ToolchainAndConsumption.md` distinguish SDK test status vs released consumer pins; `Tools/ConsumerApi/ConsumerApi.Tests.Revision6.cpp` and `EmbeddedHost::Attach` null-clock/null-graphics refusal verified; consumer API 6 adoptions remain in their owning consumer plans.)
- The API 4 #286 update has merged and concerns complete vcpkg restore. Any missing paired evidence belongs to the actual benchmark or receiving plan. [API 6 guide](../../../docs/upgrade.md) · [Toolchain and consumption](../../Build/Build_ToolchainAndConsumption.md) · [PR #286](https://github.com/RedSalamanders/DxUi/pull/286)

- DxUi verified the relocated API 6 fixture and the native Release SDK archives in
  [#374](PR374Closeout_2026-12-03.md#final-verification-and-integration). Each receiver owns its product
  qualification. The print renderer and Markdown consumers are covered by
  [RedTilde’s adoption plan](https://github.com/RedSalamanders/RedTilde/blob/main/Specs/Plans/WIP/DxUiApi6Adoption_2026-11-25.md).

## Qualification and closeout

DxUi maintainers retain the physical Narrator, NVDA and real IME replays. Use the supported desktop lease and
record each run in [remaining-work qualification](../WIP/RemainingWork_2026-11-04.md#d-q1).

- [x] Run affected Controls and Embedded/Rendering coverage for host changes, and use the branch's paired budgets and source-bound receipts for performance claims. Verify both logical UIA state and the supported desktop integration when those assertions require it. Keep existing authorized deferrals and exact receiving pins. (Verified across native `x64` and `ARM64` `regression`, `test-gate`, and `production` in hosted [`Qualify main Release` run `47510441293`](https://github.com/RedSalamanders/DxUi/actions/runs/47510441293) at `980cc94dbf27a639487e97df48e1169bf4d1d56f`; see [qualification receipt](../../../Measurements/EcosystemAuditRemediation_2026-12-05/README.md).)
- [x] Carry CI-01/02 through the shared engine rollout and verify CI-04 through the supported lint route. Before freezing a consumer API 6 pin, link the exact qualified producer result and the receiving evidence in their owning plans. Update normative contracts, then archive this WIP record with the shared audit IDs intact. (Shared `.ci-engine` pinned to `d8ace2938e23e4a325b235bb0e567d34b255af68` in [`.ci/project.json`](../../../.ci/project.json); `CI-04` naming rules enforced via root [`.clang-tidy`](../../../.clang-tidy); normative `Rendering_Win32Host.md`, `Rendering_EmbeddedD3D11.md`, `UI_InputAndAccessibility.md`, and `Build_ToolchainAndConsumption.md` updated and archived to `Specs/Plans/Done/`.)

### 2026-12-05 Qualification Test Fixes (`ej/dxui-audit-qual-fix-20261205`)

- Diagnosed hosted `Qualify main Release` run `47397006247` (`ae64e7feee40df3b7899ac028351c06d0e168b27`):
  - Updated `TestScrollWhileGeometryHeld` in `Tests/Embedded/Embedded.Tests.AccessibilityBuildCost.h` to assert DX-08 scroll coalescing (`update() == 0u` inside the 100 ms `kGeometryPublicationIntervalMs` hold window and `update() == 1u` on settle update).
  - Updated `TestPartialPresentDisjointDirtyRectFallbackSkipsSecondRect` in `Tests/Controls/Controls.Tests.PartialPresent.cpp` to assert native `WindowHost` whole-frame fallback (`work.presentsPartial == 0u && work.renders == 1u && work.presents == 1u`) instead of embedded-only `paintRegionRects`.
- Verified locally on `ej/dxui-audit-qual-fix-20261205` (with `LockApp.exe` desktop lock active):
  - All 6 build profiles (`x64`/`ARM64` `Debug`/`Release`/`ASan Debug`) built with zero warnings/errors.
  - Passed `Tools/tests/Test-AsanRuntime.ps1`, 15/17 non-locked `x64 Release` suites (`Foundation`, `Grid`, `Theme`, `Control`, `MenuExitLifetime`, `NewControls`, `EditorControls`, `TextField`, `MultilineText`, `ReadOnly`, `ComboBox`, `Tree`, `Tooltip`, `Accessibility`, `InteractiveLease`), standalone `DxUi.EmbeddedTests.exe` (`--test-accessibility-build-cost`, `--test-embedded-uia`, `--test-paint-regions`, `--test-remediation-embedded`, `--test-rich-incremental-preparation`), and `x64 Debug` / `x64 ASan Debug` (`--test-accessibility-build-cost`, `Control`, `Accessibility`).
  - Remaining before moving this plan to `Done/`: merge PR #1 and pass hosted `Qualify main Release` on `main` (plus unlocked-desktop verification of `Embedded` `TestComboBoxPopupSurface`, `WindowHost` `Present1` tests, `Rendering`, `Animation`, and maintainer `-Interactive` runs), along with CI-01/02/04 rollout.
- **2026-12-05 Hosted Qualification Closeout (`980cc94dbf27a639487e97df48e1169bf4d1d56f`)**:
  - Merged [PR #383](https://github.com/RedSalamanders/DxUi/pull/383) to `main` after green PR checks (`CI`, `Security without native builds`, `CodeQL`).
  - Hosted [`Qualify main Release` run `47510441293`](https://github.com/RedSalamanders/DxUi/actions/runs/47510441293) succeeded on `main` (`qualify / admission`, `qualify / regression (x64)`, `qualify / regression (ARM64)`, `qualify / test-gate`, `qualify / production (x64)`, `qualify / production (ARM64)`, `qualify / complete`). Plan archived to `Specs/Plans/Done/`.
