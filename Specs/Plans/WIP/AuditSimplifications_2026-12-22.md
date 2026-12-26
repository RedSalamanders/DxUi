# Audit simplifications: seven refactorings to do right after performance and motion part 2, 22 December 2026

Status: ACTIVE — **HIGH PRIORITY: the next plan to run.** Created on 22 December 2026 on the developer's decision: "yes
later BUT this must not be forgotten and log as a high prio next spec in spec folder and of course archive with all
this code when it will be merge". The two red-team audits of 21 December 2026 proposed seven simplifications beside
their findings. The findings are corrected on the performance and motion part 2 branch
([red-team audit remediation](../Done/RedTeamAuditRemediation_2026-12-21.md)); the simplifications were kept out of it, so that
code just proven is not rewritten before it merges. None is started. A ticked item is implemented; an unticked item is
not.

- **Priority and start**: high. This plan is committed on the part 2 branch so that it merges with that code and cannot
  be lost. It starts as soon as the part 2 pull request is merged, and no item starts on a `main` that lacks that
  branch: `SIM1` to `SIM4` rewrite code of the branch, and `SIM5` to `SIM7` touch rich text functions whose audit
  corrections are on the branch too (`930fb0428`, `b698f836b`).
- **Rule for every item**: no behaviour change. An item lands with the suites it touches passing unchanged in Debug, in
  Release and under the sanitizer, and with the work counted for a frame (allocations, ticks, repaints, model reads)
  not growing. The tests the audit corrections added pass unchanged: they are the proof that merging copies of code
  loses none of the corrections. An item that edits a public header also passes the consumer fixture of the API
  revision.
- **Owning contracts**: [architecture](../../Core/Core_Architecture.md),
  [performance and resources](../../Core/Core_PerformanceAndResources.md),
  [controls and layout](../../UI/UI_ControlsAndLayout.md) and [validation](../../Testing/Testing_Validation.md). No
  contract text is expected to change: these are refactorings.
- **Coordinated plans**: [performance and motion, part 2](../Done/PerformanceAndMotionPart2_2026-12-13.md), whose `W5.5`
  records the rows glide's code as written twice, which `SIM2` settles;
  [red-team audit remediation](../Done/RedTeamAuditRemediation_2026-12-21.md), which holds the findings and the verifiers'
  readings named below; [remaining work](RemainingWork_2026-11-04.md), the general ledger.
- **Where the text comes from**: the audits' own proposals, with what the verifiers of 21 December 2026 read and what
  the conductor counted on 22 December 2026. The audits' line numbers are those of the commits they audited and have
  moved since: this plan names files, types and functions only.

## Order of work

`SIM2` and `SIM1` first: they merge copies of the code in which the audits found most of their faults, so that a later
correction is made once. `SIM3` next (the public header). `SIM4`, `SIM5` and `SIM6` are small and independent. `SIM7`
is recommended against by the verifiers and waits for a decision. Two items that edit the same source file do not run
at the same time: `SIM1` and `SIM2` both edit the `Grid` and the `Tree`.

## On the code of the part 2 branch

- [ ] **SIM1 One set of keyed motion slots.**
  - **Today**: by the audit, six copies of one four-slot state machine: the `Grid`'s row hover and selection fades, the
    `Tree`'s row hover and selection fades, the `ComboBox` list's row highlight and the `MenuPopup`'s row highlight. No
    shared type exists (counted: no `KeyedMotionSlots` in the sources).
  - **Change**: one `Detail::KeyedMotionSlots<Id, N>` beside the control motion helpers
    (`src/Controls/DxUi.ControlMotion.h`), used by the six, so that three rules live in one place: the settle of a slot
    the last paint did not draw, the lifetime check after a request, and a verifier's paint that changes nothing. The
    audit counts about 900 lines removed.
  - **Guard**: the corrections' tests of each of the six pass unchanged (the unseen settle, a control destroyed inside
    a request, the fades declared to UI Automation); the bytes of each control's motion block do not grow; a paint and
    a tick allocate nothing.
  - **Size**: L.
- [ ] **SIM2 One rows glide for the `Grid` and the `Tree`.**
  - **Today**: the `Grid`'s rows glide (`RowGlide`) and the `Tree`'s reorder glide (`ReorderGlide`) are two copies of
    the record, the key and the landing; part 2's `W5.5` records it as "not factored".
  - **Change**: one `Detail::RowPlaceGlide` used by both (the audit proposes a capacity of 128 rows), so that the
    record of where the rows were drawn, corrected in the `Grid` for the audit's first finding on the branch, is right
    once for both.
  - **Guard**: the rows glide tests of both controls pass unchanged, the three cases of the audit among them (a second
    change in flight, after a landing, and after a landing by a disable); the `Grid`'s glide stays opt-in and off by
    default ("Yes, keep it"); the model reads of a frame do not grow.
  - **To decide with it** (from part 2's `W5.5`, moved here on 23 December 2026): with several rows selected and
    dragged in a `Tree`, only the dragged row and its children are drawn above; the other selected rows glide in their
    order. The merged glide keeps that, or draws every selected row above: a choice to state, with a test.
  - **Size**: M.
- [ ] **SIM3 One motion box in the public header.**
  - **Today**: sixteen copies of a deleter structure for the controls' motion blocks in `include/DxUi/DxUi.h` (counted
    on 22 December 2026).
  - **Change**: one `Detail::MotionBox<T>`, and no further private structure or helper added to the public umbrella
    header.
  - **Guard**: the size and the layout of every public class stay as they are; the consumer fixture of the API revision
    compiles and passes; `docs/upgrade.md` says what an application sees, if anything.
  - **Size**: M.
- [ ] **SIM4 The Windows includes of the public headers.**
  - **Today**: 10 of the 32 headers under `include/DxUi/` include the Windows header themselves (counted on 22 December
    2026).
  - **Change**: one pass over them, with the same lean and no-min-max defines everywhere.
  - **Guard**: a consumer that includes a public header before or after the Windows header compiles in both orders.
  - **Seen beside**: by the review of the reduced-motion policy (22 December 2026): the umbrella header now includes
    all of `include/DxUi/FrameRuntime.h`, and one of its names could clash in an application that imports the whole
    `DxUi` namespace. To look at with this item.
  - **Size**: S.

## On the rich text code of `main`

The audits found this code on `main`; the corrections of their findings in it are on the part 2 branch. The verifiers
read the three on 21 December 2026: all are refactorings, none a fault in disguise.

- [ ] **SIM5 Compare a paper heading by value.**
  - **Today**: a `PaperHeading` held by a shared pointer is compared by pointer in the editor, the layout options and
    the semantic document, so an identical heading made again rebuilds the semantics, the geometry and the page flow.
  - **Change**: a comparison by value (the audit names it `SamePaperHeading`; it does not exist yet).
  - **Verifiers' condition**: it must not guard the resets that the audit's third finding on `main` corrected. The
    simpler way they name: `TrySetAppearance` reuses the previous pointer when the values are equal.
  - **Size**: S.
- [ ] **SIM6 Move the page flow's code out of its header.**
  - **Today**: `src/Controls/DxUi.RichPageFlow.h` holds its code, so an edit of the pagination recompiles the semantic
    geometry source.
  - **Change**: the template visitors stay inline; `PrepareHeader`, `DrawHeaders`, `Prepare`, `Hit` and `Extent` move
    to a source file.
  - **Verifiers' reading**: not needed for testing (a test can include the header today); it edits the functions that
    the first and fourth findings on `main` corrected, so it goes in a commit of its own, if still wanted.
  - **Size**: S.
- [ ] **SIM7 Tighten the clamp between two bands of the page flow (`ForFlow`).**
  - **Change proposed by the audit**: when a point lies below a span and a next span exists, choose the closer span
    boundary, where today the point is projected past the span's bottom into the bottom margin.
  - **Verifiers' reading**: recommended NOT to do.
  - **Decision owed**: do it or drop it. Until the developer decides, nothing is built.
  - **Size**: S.

## Close

This plan moves to `Specs/Plans/Done/` when each item is landed, or dropped by a decision recorded here.
