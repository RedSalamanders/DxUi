# Completed work

Completed plans are history: they record sequencing, rationale, and evidence, never current behavior. A plan is
added here, newest first, in the change that moves it to Done, as a bullet that links its title to its file and
ends with an em dash and its outcome.

## Completed scopes — 25 December 2026

- [Performance and motion, part 2: motion and scale](PerformanceAndMotionPart2_2026-12-13.md) — Closed with every row ticked, sections A and C: motion in every control (`W5.4`), rows that glide (`W5.5`), the form of reduced motion (`W5.14`), the `Expander` (`W5.15`), crisp geometry in motion (`W5.13`), the tab drag picture and the checks owed across them; `W10.4` closed unbuilt, `W0.10` and `W10.1` closed as measured. The compositor section went to its own plan, on hold; what the items leave open is in the plans of deferred tests, older faults, the scroll rectangle and the audit simplifications, under WIP; the suites that take the focus were last run on an older code and are owed on the merged one, under their own plan.
- [Red-team audit remediation](RedTeamAuditRemediation_2026-12-21.md) — The sixteen findings of the two audits of 21 December 2026, of `main` and of the part 2 branch: each verified against the code, then corrected with its test, decided by the developer or shown not to hold; the simplifications it proposed are the audit simplifications plan under WIP, next to run.

## Closed scopes — 13 December 2026

- [Performance and motion: speed, frame rate, memory and animation](PerformanceAndMotion_2026-11-13.md) — Closed by the developer with what was built: 69 of 92 items in full (measurement, correctness, quick wins, the frame clock and API revision 6, the region fallback after the `W4.0` no-go, the motion core, text, rich documents, accessibility, memory and the borrowed scheduler), 8 delivered in part and 8 closed unbuilt or as written; everything that remains moved to the part 2 plan (closed on 25 December 2026, above) under the same item numbers.

## Completed scopes — 9 December 2026

- [F02 and dense-join routing](F02AndDenseJoinRouting_2026-12-09.md) — Clear lanes for long horizontal feedback and skip links, straight outer dense joins, measured label clearance, and the F01–F04 native comparison.

## Completed scopes — 5 December 2026

- [Explicit state machines and lifetime safety](ExplicitStateMachines_2026-11-10.md) — Slices `S0`–`S3` (`DXUI-SM-01`–`DXUI-SM-08`, 19-subsystem state-machine refactors with zero public API, ABI, or control `sizeof` breaks), reconciled Option A embedded readiness and TSF/control contracts, PR #388 + PR #390, local 6-profile/`x64 ASan Debug`/paired `ComplexUi` checks, and hosted native `x64` and `ARM64` `Qualify main Release` (`47562591859`) at `eb4272130`.

- [Ecosystem audit remediation](EcosystemAuditRemediation_2026-12-01.md) — `DX-01`–`DX-14` host DXGI factory isolation, paint/detach guards, allocation failure routing, UIA scroll/reveal geometry, hidden-ancestor & dispatcher lifetime guards, Rich Source/Grid/Markdown/trim fixes, API 6 verification, and full hosted native `x64` and `ARM64` `Qualify main Release` (`47510441293`) at `980cc94db`.

## Completed scopes — 4 December 2026

- [PR #374 review and closeout](PR374Closeout_2026-12-03.md) — the 22-item delivery and correctness review, six native builds, the x64 suite and foreground matrix, and native x64 and ARM64 Release SDK qualification after the ARM64 corrections.

## Superseded studies — 13 November 2026

Archived as records when the performance and motion plan (closed scopes, 13 December 2026) replaced them. None was implemented.

- [Runtime efficiency and rendering quality](RuntimeEfficiency_2026-11-07.md) — the 7 November study, re-audited on 11 November and corrected for fact on 12 November: the full 84-row evidence ledger with its re-read verdicts, the external reference studies, and items `P0`–`P8`, `V1`–`V8` and `B1`–`B6` with their `Challenged` notes.

- [Runtime efficiency plan: challenge review](RuntimeEfficiencyReview_2026-11-12.md) — the 12 November adversarial review: every ledger row re-read against source, 123 external citations fetched at their pinned commits, the `Present1` claim checked against Microsoft's documentation, and a proposed disposition for every item.

- [Frontier: retained scene, compositor motion and smart features](Frontier_2026-11-11.md) — the 11 November challenge and architecture moves `F0`–`F8` with decisions `FD1`–`FD10`; the only record of the smart features `K1`–`K12`, which are not scheduled.

## Completed scopes — 8 November 2026

- [Independent format oracles](IndependentFormatOracles_2026-11-08.md) — independent route/CF_HTML/MATH boundaries and fixed-seed adversarial coverage; six zero-warning builds, 66 ordinary x64 suite executions and actual ASan. Earlier regression obligations remain separately owned.

## Completed scopes — 7 November 2026

- [DirectWrite lazy metrics](DirectWriteNativeFormatting_2026-11-07.md) — narrow native formatting allowance and a 65,536-unit source/caret regression; unchanged-object consumer proof, six zero-warning builds, 66 ordinary x64 suite executions and actual ASan.

- [Masked native input policy](MaskedNativeInputPolicy_2026-11-07.md) — metadata-only TSF/password scope, native IMM suppression/restoration, external replacement and sibling isolation; original-object proofs, six zero-warning builds and 66 ordinary x64 suite executions.

- [Native animation window retirement](AnimationWindowRetirement_2026-11-07.md) — reporter-safe native cache ownership, sibling reuse and reentrant detach/timer regressions; retained original-object counterfactuals, six zero-warning builds and 66 ordinary x64 suite executions.

- [Input-state continuity](InputStateContinuity_2026-11-07.md) — typed-edit terminal events, all-collapsed grid keyboard expansion and nested gesture cancellation; retained counterexamples, six zero-warning builds and 66 ordinary x64 suite executions.

- [Native preparation isolation](NativePreparationIsolation_2026-11-07.md) — healthy native siblings remain usable after checked preparation failure; retained same-object counterexamples, six zero-warning builds, 66 ordinary x64 suite executions, actual ASan and original-member verification. Native qualification fixture corrections retain separate hosted acceptance.

- [Long-checkout tooling diagnosis](LongCheckoutTooling_2026-11-07.md) — early bootstrapper-path admission, compact compiler resource staging, retained counterexamples, both 15-case setup entrypoints and 58 evidence checks at a 180-character scratch root.

- [Semantic state events](SemanticStateEvents_2026-11-07.md) — actual native/embedded UIA publication, bounded successor ownership, six retained client counterexamples, six zero-warning builds and 66 ordinary x64 suite executions; fresh hosted native fixture acceptance remains separate.

- [Source spacing and radio group names](SourceSpacingAndRadioNaming_2026-11-07.md) — bounded uniform Source edits with exact line/raster geometry, actual UIA naming events, retained counterexamples, six builds and 66 ordinary x64 suite executions.

- [Semantic and diagram resources](SemanticAndDiagramResources_2026-11-07.md) — image/math reuse, authored direction, container markers, supplementary word boundaries, note collision refusal and bounded caption sharing; six zero-warning builds, 66 ordinary x64 suite executions and reviewed harness gallery.

- [Native device-creation exception boundary](NativeDeviceExceptionBoundary_2026-11-07.md) — original ARM64 diagnosis, audited native D3D11 allowance, controlled retry regression, six zero-warning builds and 66 ordinary x64 suite executions; hosted ARM64 remains separate.

- [Editor input and viewport](EditorInputViewport_2026-11-07.md) — metadata pixels, read-only shortcut propagation, contextual pairing and source-anchor preservation; six builds, 66 x64 suite executions and retained counterfactuals.

## Completed scopes — 6 November 2026

- [Unassessed performance verdicts](PerformanceVerdictPresentation_2026-11-06.md) — accurate empty-admission summaries, preserved refusal reasons and deterministic counterfactual coverage; no performance acceptance.

- [Markdown command ownership](CommandOwnership_2026-11-06.md) — task paragraphs, shared markers, paragraph exchanges and footnote escapes; six zero-warning builds and 66 ordinary x64 suite executions.

- [Descendant timeout fixture](DescendantTimeoutFixture_2026-11-06.md) — explicit startup admission, exact live-holder identity and bounded drain/release counterfactuals; production limits unchanged.

- [ARM64 fatal-origin verification and preflight retention](Arm64FatalUnwind_2026-11-06.md) — PAC-aware saved-context verification, original failure-image retention, 58 evidence fixtures, six builds and 66 x64 suite executions; native ARM64 execution remains separately owned.

- [Script/color preparation and native filter diagnostics](ScriptColorPreparation_2026-11-06.md) — SEM-01/RENDER-05, actual target capability and pixels, unchanged compiled counterexample, diagnostic counts, six builds, 66 suite executions and source-bound tooling replay.

- [Text-first clipboard preference](ClipboardPreference_2026-11-06.md) — SDK D4, explicit native/embedded image-first application policy, private format/ownership and source/history oracles, six builds and 57 suite executions.

- [Explicit failure results and host fatal diagnostics](FailurePolicy_2026-11-02.md) — API 5 and protocol 2, checked allocation/input refusals, original-context fatal diagnostics, six builds, 78 x64 suite executions, clean-pin consumers and SDK; measured safety costs accepted, with native ARM64, formal performance and product adoption separately owned.

- [Independent editor cosmetic preparation](EditorCosmeticPreparation_2026-11-06.md) — D1, bounded viewport colours/guides, immutable source coordinates, coherent-frame continuation, native-tool exception admission, six builds and 57 suite executions.

- [Markdown interruption and scan bounds](MarkdownScanBounds_2026-11-06.md) — MD-03/05/06/07, independent hostile-input work bounds, fourteen MSVC/41 NTFS tooling fixtures, six builds, 57 suite executions and retained original failures.

- [Diagram, math, workspace and Unicode corrections](DiagramMathAndWorkspaceCorrections_2026-11-06.md) — authored class direction, compact BT ranks, ink-aware math, document exchange, D3/D5, packet scalars and MD-01/02/04; six builds and 57 noninteractive suite executions.

## Completed scopes — 5 November 2026

- [Paired attestation module ownership](PairedAttestationModuleOwnership_2026-11-05.md) — exact hosted/local module-collision failure, retained imported dependency, independent hostile-module closure check and complete tooling validation; paired acceptance remains in WIP.

- [Selected blocks and embedded input lifetime](SelectionBlocksAndInputLifetime_2026-11-05.md) — shared selection transformation, deferred input wakes and direct-control retirement guards; six builds, 57 suite executions and original sanitizer counterexamples. Consumer/physical acceptance retains its own scope.

- [SDK data notices and license closure](SdkDataNotices_2026-11-05.md) — full Unicode/WHATWG notices, usable packaged links, independent byte/set/extraction guards, CI dependency closure and actual x64 production/extracted-consumer qualification; broader acceptance remains in WIP.

## Consolidated records — 4 November 2026

- [Diagram label backgrounds and brush retirement](DiagramLabelBackgrounds_2026-11-04.md) — prepared canvas/contrast policy, native raster and retirement counterfactuals, six builds, three x64 profiles and original exact-pin consumer captures; broader acceptance remains in WIP.

- [Quote inner margins and recoverable sequence-label allocation](QuoteMarginsAndSequenceAllocation_2026-11-04.md) — shared geometry, native source-mapping regressions, exact Debug failure diagnosis and explicit consumer adoption; broader qualification stays in WIP.

- [WIP consolidation and complete transfer ledger](WipConsolidation_2026-11-04.md) — one current owner, explicit dispositions and preserved original source identities.

- [ConsumerUiImprovements_S3_S7_2026-10-11](ConsumerUiImprovements_S3_S7_2026-10-11.md) — superseded planning reference; unfinished scope transferred.

- [ConsumerUiQualification_2026-10-11](ConsumerUiQualification_2026-10-11.md) — superseded planning reference; unfinished scope transferred.

- [FrameUpdateAccounting_2026-10-26](FrameUpdateAccounting_2026-10-26.md) — completed scoped record; acceptance remains separately owned.

- [ProductionReview_2026-11-02](ProductionReview_2026-11-02.md) — superseded planning reference; unfinished scope transferred.

## Earlier completed records


- [Diagram spacing and task presentation](DiagramSpacingAndTaskPresentation_2026-11-03.md) — measured label corridors, table/code insets, theme task markers and optional completed-task strike-through. Exact-pin x64 Release library/consumer checks and hidden capture review are complete; broader qualification and publication retain their owners.

- [Mermaid and shared Markdown display corrections](MermaidDisplayCorrections_2026-11-03.md) — styled labels, relationship fans, task/code ink, bounded sequence expansion and readable default diagram structure. Exact-pin Release library/consumer validation and hidden capture review are closed; broader platform, physical/foreground, performance and publication gates retain their owners.

- [CI run scope](CiRunScope_2026-10-04.md) — archived historical implementation; the former hosted native-PR observation is superseded by unified CI, not claimed as passed.

- [Scoped testing](ScopedTesting_2026-10-05.md) — implementation and recorded source-specific qualification; current candidate, native ARM64, manual and consumer gates remain separately owned.

- [Performance control diagnostics](PerformanceControlDiagnostics_2026-10-28.md) — completed 2026-10-28 for the separate v3 scenario/phase extension, six local/hosted native profiles, 57 x64 suite executions, fixed 34-process diagnostics and bounded paired-CI replay. PR122 merges with the qualified tree. Canonical inputs and policy stay unchanged; shared policy/control and consumer R10/hosted ARM64 holds remain open in their owning plans.

- [Acrylic menu visual-capture pointer fixture](MenuAcrylicVisualCapturePointer_2026-10-25.md) — completed 2026-10-26: merged PR #104, local Release Full/Menu and all six hosted profiles; 123 individual Menu cases per profile. The old failure cause, parent ARM64 focus-restoration gate and paired performance remain open.

- [RedTilde visual fidelity](RedTildeVisualFidelity_2026-10-23.md) — shared quiet controls, frameless navigation, semantic spacing and exact-pin consumer verification. Six SDK builds and 57 noninteractive x64 suite passes; actual matched RedTilde captures are retained in the consumer. Unpaired diagnostics remain advice-required; shared paired-performance, physical/platform and release gates stay open.

- [Rich editor presentation](RichEditorPresentation_2026-10-22.md) — completed 2026-10-23 for the scoped implementation and native/gallery qualification. Exact `38ec36be` has six builds, 62 ordinary plus 12 foreground zero-skip x64 executions and three separate expected ASan detector failures. Markdown-only summaries preserve all source-bound evidence, including the failed mixed-JSON publication proposal and prior `2f276caa` results. Parent performance, physical IME/AT/touch, native ARM64, consumer, CI and release gates remain open.

- [RedPrism qualification archive content audit](RedPrismArchiveDedup_2026-10-21.md) — content-hash all 754 distinct archive records, consolidate only verified duplicate payloads, preserve run provenance and metadata, and independently verify retained hashes, references and focused sandbox behavior.

- [Completed batch review and integration](CompletedBatchesReview_2026-10-21.md) — reviewed archive/policy and generated-output batches across five projects, qualified the focused RedSalamander sandbox repair, published reviewed PRs and preserved concurrent work. CI availability and remaining qualification gates are explicit.

- [Verified .Perf archive and cache cleanup](PerfArchiveCleanup_2026-10-21.md) — completed 2026-10-21: inspect 13 roots, remove 679 fully verified redundant cache files in 114 directories, preserve unique archives and prior runs, verify 22 live junctions and fresh ReFS success/NTFS skip, and pass complete repository validation.

- [Changes workflow review fixes across five projects](ChangesWorkflowReviewFixes_2026-10-21.md) — tab-separated release boundaries, bounded owned-child cleanup, 105 passing shared-case executions and preserved concurrent guidance; local tooling scope, publication status in Git/PRs.

- [Consistent Changes workflow across five projects](ChangesWorkflow_2026-10-21.md) — shared instructions, validation, immediate folding and 95 passing behavior-case executions; tooling-only scope validated in isolated feature worktrees, with concurrent guidance preserved before publication.

- [Measurement archive repair](MeasurementArchiveRepair_2026-10-21.md) — completed 2026-10-21: SHA-256-verified private preservation of 396 originals, public inventory of 395 raw files, removal of their redundant copies and 25 empty folders, and passing complete repository validation. Qualification HOLDs remain unchanged.

- [Drive-root artifact cleanup](DriveRootArtifactCleanup_2026-10-21.md) — completed 2026-10-21 for verified evidence preservation, removal of 25 development root entries, 22 junction repairs, Git/pointer repair, explicit project-root authorization guidance and the focused RedSalamander ReFS sandbox repair. Existing whole-repository qualification failures and holds remain explicit.

- [Host and control review fixes](HostControlReviewFixes_2026-10-16.md) — completed 2026-10-17 for approved library repairs, ten behavior regressions, six builds and 69 passing x64 suite executions including all twelve foreground runs with zero skips and verified restoration. Shared performance-policy, native-platform, physical-input/IME/AT and consumer gates remain open; earlier failed/refused attempts remain retained.

- [Tree drag-reorder and multi-select](TreeReorder_2026-09-21.md) — library implementation and original evidence complete; archival reconciliation 2026-10-16 leaves RedPrism adoption and shared current-source qualification open in their owning ledgers.

- [Embedded interaction layout](EmbeddedInteractionLayout_2026-10-06.md) — completed library interaction-only preparation; preserves source-specific validation and separate consumer acceptance.
- [Interactive Menu validation](InteractiveMenuValidation_2026-10-04.md) — completed lease-output isolation and UIA setup repairs with the recorded interactive validation.
- [Menu description memory](MenuDescriptionMemory_2026-09-27.md) — completed row-layout memory work; recorded tradeoffs and consumer qualifications retain their original scope.
- [Merge, toolchain and host-message hygiene](MergeAndHostHygiene_2026-10-01.md) — completed 2026-10-01 for the library scope; consumer follow-ups remain separately owned.
- [Prepared Tree accessibility](PreparedTreeAccessibility_2026-10-06.md) — completed library scope in the current-library-finish record; RedPrism adoption remains a separate handoff.
- [RedSalamander migration](RedSalamanderMigration.md) — Done for accepted local x64 Debug/Release scope on 2026-09-13; publication, consumer merge and deferred platform qualification remain separate.
- [Shared-library readiness](SharedLibraryReadiness_2026-09-09.md) — completed accepted library scope on 2026-09-13, retaining the recorded resource decision and deferred consumer/platform obligations.

- [UI composition S0-S2: intrinsic sizing and stable forms](ConsumerUiImprovements_S0_S2_2026-10-04.md) — completed 2026-10-11 and normally merged in [PR #73](https://github.com/RedSalamanders/DxUi/pull/73) at `67020742` (library implementation, tests, usage contracts, gallery/design-system publication and reviewed current-source evidence; the literal failed policy/ARM foreground qualification remains in the [qualification WIP](./ConsumerUiQualification_2026-10-11.md#historical-record), and [S3-S7 proposals](./ConsumerUiImprovements_S3_S7_2026-10-11.md#historical-record) remain deferred).

- [Review and integration of the remaining branches](BranchIntegration_2026-10-10.md) — completed 2026-10-10 (PR #69 integrated with current snapshot/model guards and first full presentation; two assignment races reproduced and repaired; native and synthetic consumer results archived, with inconclusive performance and refused ARM64 foreground suites explicit; unfinished prepared-tree work retained).

- [WindowHost first full presentation](WindowHostFirstFullPresentation_2026-10-08.md) — completed 2026-10-08 (a new or resized native flip-model swap chain keeps full-frame rendering and presentation pending until EndDraw and Present both succeed; all six DxUi native profiles pass, and the identified x64 consumer cases and their eight lifecycle frames pass separately; broader consumer gates and smaller possible performance costs remain open).
- [Grid UI Automation GridPattern](GridUiaPattern_2026-10-08.md) — completed 2026-10-08 (snapshot-backed counts and bounded offscreen `GetItem` retention with native/embedded thread contracts; all six DxUi native profiles pass, and the identified x64 detached-provider/callback-guard case plus eight lifecycle frames pass across two selected cases; broader consumer gates and smaller possible performance costs remain open).

- [Selection publish lifetime: Tree and Grid stop after event delivery or their selection delegate destroyed them](SelectionPublishLifetime_2026-10-03.md) — completed 2026-10-03 (a review found that a tree's and a grid's selection went on after the accessibility publish whose UI Automation event delivery can replace the controls; both now stop there, Tree's selection requests report the destroyed tree, and a grid stops after a selection delegate that destroyed it during a group collapse, a model change or a checkbox toggle; native-client event-interruption and delegate regressions fail against main, each of the fourteen guards removed alone fails a named test, the noninteractive suites pass in three x64 configurations, ARM64 builds, and a paired Release set is within the noise budget).
- [Announcing the reactivation of a window UI Automation has seen, and focus tests that survive foreground theft](SeenWindowReactivation_2026-09-30.md) — completed 2026-09-30 (the host announces the control a seen window's reactivation restores or focuses when the gain's turn ends, reading before the gain publishes whether UI Automation will ask, and never after a click it announced or for a root that reports its own focus; each turn's message names the turn; the Menu suite's real-client focus fixtures play fresh-window attempts through `RunUntilForegroundHeld`, retrying or skipping on a thief and failing only on a regression).
- [Reliability and follow-ups: single tests, a watchdog, paired verdicts, UI Automation indexes and grid release](ReliabilityAndFollowUps_2026-09-30.md) — completed 2026-09-30 (a NativeTextInput foreground-thief guard, a deterministic described-menu memory check, `--test=` single tests and a per-test watchdog that names a hung test; `performance-paired.ps1` repetitions judged by an exact rank test, and named trees; indexed window-host UI Automation resolution, a click-activation announcement that is never lost, moved controls told what they inherit, and grids that release their layouts when they stop painting; `validate.ps1` and a manual gallery workflow; a six-run paired set against `main` within the noise budget, the Grid layout retention accepted by the developer, and `docs/gallery` and the design system refreshed).
- [PowerShell tooling: one scripting language for every repository tool](PowerShellTooling_2026-09-30.md) — completed 2026-09-30 (comparator, validators and tooling tests ported with parity: all 52 stored paired comparisons reproduced; Python, pip and PyYAML removed from tools and CI; pinned clang-format installed by a PowerShell script; Ubuntu `pwsh` validation and the first real formatter install passed on PR 30).
- [Review follow-ups: grid cache, window-host accessibility, menus and naming](ReviewFollowUps_2026-09-29.md) — completed 2026-09-30 (frame-rate-first set-associative grid layout tables with prefix shaping and retained single-line captions; window-host UIA focus events, lifetime identity and serial runtime ids; menu cursor and closed-menu memory; chevron, alert tones, right-to-left leading text, namespace-free names and consumer-named step buttons; paired sets show equal or fewer allocations and about 0.5 MB more private memory with unstable controls, so the memory decision stays with the developer).
- [Review of the last fifteen days: defects, resources and accessibility](ReviewFixes_2026-09-29.md) — completed 2026-09-29 (capture use-after-free and stale drags, editor-control brushes, device keying and edit protocols, tree reorder and icons, described-menu painting and UIA focus, snapshot retention, paired-control verdicts; every fix fails on `40c6c21` without it).
- [Gallery follow-ups: static progress and high-contrast status](GalleryFollowUps_2026-09-28.md) — completed 2026-09-28 (reduced-motion indeterminate progress rests centered with a clock-wrap fix; unsupplied alert colors fall back to text on the window ground; deterministic gallery and design system republished; six native profiles green; consumer adoption stays separate).
- [Editor-consumer controls for RedPrism](EditorConsumerControls_2026-09-20.md) — completed 2026-09-21 (Splitter, NumericStepper and ColorPicker with preview/commit/cancel, keyboard and RTL contracts; catalog 30; consumer pin adoption remains RedPrism's own step).
- [Localized adaptive layout and interaction readiness](LocalizedAdaptiveLayout_2026-09-19.md) — completed 2026-09-20 (measured actions, wrapped captions, disclosure/input/UIA and resources; six native configurations; qualified main explicitly adopted by RedSalamander, whose Full product and final UI acceptance remain in I26).
- [Embedded surface lifetime, tick-driven dirtying and bounded caches](EmbeddedSurfaceLifetime_2026-09-07.md) — completed 2026-09-07 (hidden/zero-extent views hold no surface, ticks dirty only through invalidation, bounded brush/text-format caches, benchmark allocation ceilings; per-tick delay hints and consumer scheduling remain later work).
- [Bootstrap and RedXe-first adoption](BootstrapAndRedXeAdoption_2026-09-05.md) — completed 2026-09-06 (extraction, pin, synthetic adapters; real IME/AT and matched performance remain on RedXe AV).
- [Embedded text services](EmbeddedTextServices_2026-09-05.md) — completed 2026-09-06 (library APIs and synthetic tests; performance and real IME/AT remain on RedXe AV).
- [Single library, public controls and supplied-device consumption](SingleLibraryPublicControls_2026-09-05.md) — completed 2026-09-06.
- [Independent samples and measurement ownership](IndependentSamples_2026-09-05.md) — completed 2026-09-05.
- [Documentation and performance evidence](DocumentationAndPerformance_2026-09-05.md) — completed 2026-09-05.

Historical plans do not override normative domain contracts.

- [Test-run evidence retention](TestRunEvidence_2026-10-21.md) — completed workflow implementation; product qualification boundaries remain explicit.
- [Configured icon fallback reading direction](IconFallbackReadingDirection_2026-10-28.md) — F-source functional, build and runtime criteria passed; performance policy and consumer adoption remain separate.
- [Delayed submenu-close foreground qualification](MenuDelayedSubmenuForeground_2026-10-28.md) — F-source 57-suite and 12-suite foreground outcomes passed; prior failures and unassigned cause remain historical.
- [Stationary submenu hover](StationarySubmenuHover_2026-10-28.md) — F-source keyboard/timer/Info-row and full native evidence passed; shared performance acceptance is not claimed.
- [Qualification runner reliability](QualificationRunnerReliability_2026-10-28.md) — F-source full static and native criteria passed; overall CI failed at the independent paired-performance verdict.

- [CodeReview_2026-10-10](CodeReview_2026-10-10.md) — CR1-37 are reconciled to source and current native coverage. CR21 opening-character loss remains unreproduced and the blind filter is rejected; CR34 history administration remains explicitly unperformed, with shared ownership preserved. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [CodeReview_2026-10-28](CodeReview_2026-10-28.md) — recorded dispositions and integrated repairs; the six-build/75-suite R27 cohort is aggregate evidence. Missing directed guards and counterfactual qualification belong to the [current parent](../WIP/RemainingWork_2026-11-04.md#d-t1). Optional cache/architecture proposals are not claimed implemented. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [CodeReview_2026-10-31](CodeReview_2026-10-31.md) — The R28/DX sequencer and accepted RichText/file-drop features are implemented and reviewed against their source-specific tests. Complete local native, SDK, compatibility, gallery and measurement collection evidence is retained; source/policy/platform acceptance boundaries remain explicit. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [CodexBranchReview_2026-10-02](CodexBranchReview_2026-10-02.md) — CB1-10 retain bounded lifetime, collapsed-root, callback and sizing evidence plus current regressions. Recovery refs and consumer pins remain preserved; a local archive is not product adoption or deletion authority. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [DeliveryReview_2026-10-31](DeliveryReview_2026-10-31.md) — Chosen DX repairs and Enter/source contracts are implemented. Actual API3 and API4 compatibility branches each pass six builds, 15 ordinary and nine foreground suites. DX7 remains the expressly unscheduled pre-adoption receipt repair/test condition in authoritative input/hosting documentation; DX11 ordinal restoration remains optional. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [GridTextOverflow_2026-09-21](GridTextOverflow_2026-09-21.md) — Clipping, overflow inspection and full-value copy behavior have maintained native/embedded oracles and current R27 coverage. The archived original performance and ARM results retain their original source identities; universal RTL column mirroring is not inferred. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [MenuDescriptions_2026-09-21](MenuDescriptions_2026-09-21.md) — Described Unicode rows, accessibility name/help, keyboard/UIA ownership, timer and resource lifetime contracts are integrated and tested. Both actual compatibility matrices complete, including final nine-child restoring leases; all earlier desktop/fixture failures remain historical and are not causally explained by later passes. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [Msvc1452ReleaseOptimization_2026-10-23](Msvc1452ReleaseOptimization_2026-10-23.md) — MSVC/profile and five-repository policy ownership are reconciled with the historical audit and current read-only policy identities. R27 six builds, matched same-toolset size reporting and the complete 144-measurement paired study are recorded. The feature batch is not a compiler-only experiment; unqualified policy, noisy controls and product/native-platform acceptance remain shared holds. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [NativeBuildPolicyCoherence_2026-10-28](NativeBuildPolicyCoherence_2026-10-28.md) — The common /Wall, zero-warning admission, Debug/ASan symbol and Release ICF contracts are implemented with their documented consumer exceptions and short-path identities. Current six-profile builds and production SDK warning-negative/header-closure checks pass. Size growth and complete paired collection are reviewed without claiming policy acceptance. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [PopupReadiness_2026-10-17](PopupReadiness_2026-10-17.md) — Current preparation, hover/dispatch and menu diagnostics have maintained cases and passing R27 ordinary/foreground coverage. The original healthy-state probe lacks retained timing/lifecycle facts, so its cause remains unknown; retrospective attribution is rejected. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [ProductionReview_2026-10-05](ProductionReview_2026-10-05.md) — Q1-31 and supporting leads are reconciled to bounded source/test outcomes and accepted alternatives. Current source passes native, relocated-consumer and actual production SDK checks. Compiler-free PR/native-main policy supersedes older workflow recommendations; real consumer adoption and independent policy/manual gates remain separately owned. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [ReadOnlySourceSnapshot_2026-10-26](ReadOnlySourceSnapshot_2026-10-26.md) — API4 source/selection ownership and snapshot synchronization are implemented with exact-source and lifecycle tests. Source-specific runtime, size and complete paired collection evidence is retained; source sharing does not imply universal zero-copy or an accepted performance verdict. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [RichTextAudit_2026-10-21](RichTextAudit_2026-10-21.md) — All 278 original RichText IDs retain their title, source/test owners and reviewed disposition: 167 addressed including gallery, 93 challenged and 18 refuted. Accepted repairs and bounded language/rendering/resource contracts pass current native coverage. Generic lifecycle/field rewrites and unmeasured zero-copy/storage proposals are explicitly challenged, not described as implemented. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [RichTextEditor_2026-10-17](RichTextEditor_2026-10-17.md) — Requested bounded Markdown, native math/Mermaid, images, metadata, footnotes, editing, source/selection, accessibility and export features are implemented with preserved unsupported-source fallback. Pinned metadata validity, allocation/capacity, native profiles and reviewed gallery are recorded; full browser/TeX/Mermaid or decoded-value conformance is not promised. Physical/platform/product and policy acceptance remain shared obligations. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [RichTextFileDrop_2026-10-20](RichTextFileDrop_2026-10-20.md) — Bounded OLE file lists, source MOVE, insertion/undo, cancellation and lifecycle behavior are implemented. Dedicated STA fixtures and their MTA-caller regression pass the R27 cohort. Physical interoperability and product adoption remain separate; exact plain-Unicode RichText paste EOL preservation is normative. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [SliderTouchHalo_2026-10-04](SliderTouchHalo_2026-10-04.md) — Touch-halo painting, clipping, overlap and hit geometry are implemented and have deterministic source/pixel/interaction tests in current native coverage and reviewed gallery. Synthetic input does not qualify physical touch hardware. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [SourceInkRendererQualification_2026-10-27](SourceInkRendererQualification_2026-10-27.md) — Bounded source-ink drawing and canonical fallback remain implemented with exact pixel, font, transform, device and current native coverage; preview remains default off. Both actual targets expose Context7, while forced refusal covers fallback without inventing a real QI-miss observation. Consumer and independently qualified performance acceptance remain in the shared ledger. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [SubtleMarkdownPresentation_2026-10-27](SubtleMarkdownPresentation_2026-10-27.md) — Bounded heading, quote, table, code and centered display presentation is implemented with geometry/pixel/source tests and reviewed gallery. Current source-specific native and complete paired collection evidence is recorded; unsupported content remains source preserving and performance-policy acceptance is not inferred. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).

- [WipFolderQuality_2026-10-31](WipFolderQuality_2026-10-31.md) — The 19 remaining requested plans and three companion trees are archived with link-aware migration and preserved historical statuses; CiRunScope and ScopedTesting were already Done. Durable contracts are merged into domain specs, per-ID decisions and byte-exact receipts are retained, and only the shared qualification, S3-S7 and FrameUpdate plans remain outside this archival scope. See the [delivery packet](../../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](./ConsumerUiQualification_2026-10-11.md#historical-record).
