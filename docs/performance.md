# Performance and testing

The migrated paired study is currently **policy-review-required**. A changed pull request cannot pass on its own candidate
policy. The measured base must contain an independently reviewed, qualified versioned policy, and every receipt must carry
full source, executable, benchmark, harness, toolchain, dependency, machine, CPU, OS, GPU/driver, WARP binary, system DPI
and power-policy identity. Toolchain identity comes from MSBuild-evaluated properties and compiler/linker/MSBuild/default-
toolset hashes, imported project files, resolved compiler settings, and the selected SDK headers/libraries. Dependency
identity includes the platform-scoped vcpkg status, installed package inventories/ABI metadata, and runtime DLL closure.
Missing or unavailable identity inputs remain inconclusive. Historical
reports remain readable under the legacy judge; the migrated CI gate treats them as read-only, never as qualified passes.

Fresh measurements require a `performance-build-v2` attestation. Each side records its expanded projects and resolved
source/shader inventory separately from the comparison profile. Adding a library source file changes that side's build
inputs; it does not by itself mean the two sides used different compilers. The shared comparison profile binds the actual
compiler, backend, shader compiler, linker and librarian bytes, SDK inputs, effective options and evaluated target context
for both the library and benchmark. Missing metadata, unsupported overrides or mixed compiler profiles fail closed.
Build and measurement inputs are checked before and after execution. Earlier attestations require a fresh build.

Default-output incremental builds additionally require a separate receipt for the complete
`.build/Intermediate/<platform>/<configuration>` inventory and bytes from the last successful guarded build. This
includes every solution project's objects, tracking logs, generated shader headers and shader objects. Missing, renamed,
added or changed cache files force `Rebuild`, even when timestamps match. Both receipts are revoked before a build attempt
and on failed publication. `SkipBuild` verifies the final v2 build receipt; disposable intermediate bytes are not final
artifact evidence.

The supported native closure hashes the actual resolved C++ and HLSL files and every file in the owned native source and
include trees. Ignored inputs, external source/include/library paths, arbitrary response or path-bearing option overrides,
custom output paths, precompiled headers and modules are refused. The intermediate include directories accept only the
two exact derived composite-shader headers and supported object/tracking/output files; extensionless or alternate header
inputs there are refused. The tool closure includes all bytes, including extensionless STL headers, in the selected
MSVC/ATL, SDK/UCRT/WinRT/C++/WinRT, auxiliary VS and NETFX header/library roots; absent optional roots are recorded too.
These checks support the repository's default native profile, not arbitrary consumer build arrangements.

Qualification reconstructs every decision from the hash-verified raw receipt bytes. It requires all three declared
scenarios, all 26 metric slots and every scheduled same-side control. Both frozen judges are replayed, the consumed set
must equal the complete replayed decision, and control drift is derived from those same parsed receipts. A passing label
in a summary or comparison file cannot override the raw evidence.

DxUi must remain fast and use little memory. The normative
[performance contract](../Specs/Core/Core_PerformanceAndResources.md) requires before/after evidence and developer
advice for a confirmed regression. A green functional suite alone does not establish performance acceptance.
The [recent-merge review packet](../Measurements/Review-2026-10-08/README.md) retains its original baseline,
targeted failure evidence and final-candidate qualification boundaries.
The [remaining-branch integration record](../Measurements/BranchIntegration/2026-10-10/README.md) retains PR #69's
six-profile native and synthetic consumer results, reproduced model-assignment races and inconclusive paired study.
Its functional merge leaves benchmark-policy and ARM64 foreground qualification open.
The [10 October same-binary A/A study](../Measurements/Performance/2026-10-10-aa/README.md) retains all 144 original raw
receipts and the independent audit. All 72 short controls are unstable despite zero aggregate flags. The recorded
100-nanosecond QPC tick limits interpretation of sub-microsecond clean preparation; process-memory spread is already
wider before capture. These observations do not attribute the memory to a control, establish a quiet host or qualify
the policy. The original reports retain their original harness identity.
The [guarded v2 A/A study](../Measurements/Performance/2026-10-10-aa-v2/README.md) repeats the three fixtures with
the repaired provenance harness and exact compiler/dependency/artifact byte guards around all 144 reports.
Both full judges reproduce zero aggregate flags, but all 72 controls remain unstable and every timing/memory
cell drifts at least once. The agreed quiet window provides no continuous ambient-load trace. Initialization
spread and large same-binary outliers justify a bounded attribution pilot before another full calibration;
the original Grid flags, thresholds, unqualified-policy status and required-CI hold remain unchanged.
The [12 October clean-harness A/A attempt](../Measurements/Performance/2026-10-12-aa-qualification/README.md)
also completes all 144 receipts with a single executable and replayed judges. All 72 controls remain unstable;
54/78 timing/memory cells drift at least once, and the legacy and migrated judges disagree on three timing slots.
The absolute C++ allocation limits hold. This does not qualify the policy or attribute a regression.
The [separate hosted A/A](../Measurements/Performance/2026-10-12-aa-qualification/hosted/README.md) replays both
judges and 72 controls from its uploaded raw reports: 71 controls are unstable and 39/78 timing/memory cells drift.
Its diagnostic benchmark job succeeded, but strict and required-policy conclusions remain inconclusive; the
upload cannot independently rehash the hosted executable/build inventory.

The [bounded profiling pilot](../Measurements/Performance/2026-10-10-profiling/README.md) retains six frozen baseline
reports and separate startup/CPU/cache/heap diagnostics. Use
`performance-profile.ps1 -Configuration Release -Platform x64 -Scenario Default` (or `MultilineGrid`), adding `-Heap`
for the sampling profile and `-SkipBuild` only after an attested build.
The fixed diagnostic warm-up checkpoints are 20, 100 and 200 dirty completed frames; extra telemetry runs outside frame
timing, with its own sampling duration and unavailable-query records. The owned child is limited to 120 seconds. Retain
every process in a declared finite schedule and compare heap-off/on profiles for observer effects. These reports describe
CPU consumption and allowed affinity, not actual scheduling delays or per-component native allocation ownership. The
kernel-tracing preflight on this machine was refused; no quiet-host or scheduler attribution follows from its absence.
The canonical fixture, acceptance metrics, bands and required-CI hold remain unchanged.
The completed twelve-report pilot still varies after 200 warm frames. Total stage sampling costs 0.840-1.521 seconds
per process, including heap accounting when enabled. The shared sampler remains enabled with heap accounting off,
so its own effect needs measurement before attributing
the variability. CPU-time quantization also makes some clean-window deltas zero; raw cycle counts are consumption
observations rather than elapsed durations. See the retained packet for exact ranges and validation limits.

Paired runs now overlay the benchmark project alongside the fixture, retaining
each side's library project and source. They stage/restore its timestamp for fresh
builds and record both full identities before consuming a measurement slot.
This handles different per-item options and the
[MSBuild newest-project/import selection](https://github.com/dotnet/msbuild/blob/main/src/Build/Evaluation/Evaluator.cs)
without excluding metadata or relaxing comparison. SkipBuild preserves attested
contexts and refuses a changed benchmark project. A successful preflight is setup
admission, not performance acceptance; the unqualified-policy gate still applies.

The [RichTextEditor source-command investigation](../Measurements/RichText/README.md)
retains a corrected matching-profile 48-process Default study and eight CPU/cache
profiles. Its clean-frame p95 paired effect is -1.31%, with both judges agreeing
on all 26 within-noise verdicts. All 24 controls flag some drift; 13 cross the
clean-p95 band. About 98% of the same-frame tail remains in the combined target
bind/clear, copy/readback and other-overhead remainder. This is a boundary for
further attribution, not scheduler-delay proof. The refused TEMP/TMP setup and
all historical warnings remain retained. Source causality, full-scene/policy
qualification and performance acceptance remain open.

The [Grid text-overflow investigation](../Measurements/GridTextOverflow/2026-09-21/README.md)
retains matched original/candidate reports and unresolved resource flags; it is not an acceptance record.
The [rejected associative-cache experiment](../Measurements/GridTextOverflow/2026-09-23/assoc-cache-rejected/README.md)
reduces layout churn but increases private memory; its prototype was restored, and invalid incremental
comparison attempts remain explicitly excluded from qualification. The
[review follow-ups](../Specs/Plans/Done/ReviewFollowUps_2026-09-29.md) later adopted set-associative Grid layout
tables under a frame-rate-first priority, which the performance contract records with their
[paired runs](../Measurements/ReviewFollowUps/2026-09-29/paired-local/README.md). The
[reliability follow-ups](../Specs/Plans/Done/ReliabilityAndFollowUps_2026-09-30.md) release a grid's layouts when it
stops painting; their [six-run paired set](../Measurements/ReliabilityAndFollowUps/2026-09-30/paired-local/README.md)
is the first judged by the rank-test verdict. Since plan item `W9.4`, a single-line cell keeps the glyph runs captured
from its layout instead of the layout ([receipt](../Measurements/PerformanceAndMotion_2026-11-13/W9.4/README.md)): 575 B
per visible cell on `FX9` when it landed (592 B now that each entry also counts the units it shaped), against
13,091 B before, with the same pixels and the same layouts created per frame.

## Run and compare

Before changing implementation, measure the current revision on an otherwise quiet machine:

```powershell
.\performance.ps1 -Configuration Release -Platform x64 -OutputPath .build/reports/before.json
# Implement the change, then rebuild and measure using the same fixture and settings:
.\performance.ps1 -Configuration Release -Platform x64 -OutputPath .build/reports/after.json -Baseline .build/reports/before.json
.\test.ps1 -Configuration Release -Platform x64 -PerformanceBaseline .build/reports/before.json
```

Keep the baseline; never overwrite it with the candidate. Use separate files for each configuration/architecture.
When the benchmark itself changed, or the baseline predates it, measure both revisions with one harness:

```powershell
.\performance-paired.ps1 -BaselineRevision <commit> -Scenario Default,MultilineGrid,MultilineGridDistinct
```

It creates a detached baseline worktree under `.build/paired`, copies this checkout's measurement scripts, comparator
and benchmark inputs into it, builds both trees, then runs at least twelve independently randomized blocks per scenario.
Each block independently draws ABBA or BAAB with equal probability, with two runs per side in either order. Counts across
blocks are unconstrained; the versioned allocation protocol, seed and literal schedule are retained and replayed. That is 24 runs per side at the
default, not 12 independent observations. `-Blocks` accepts 12–20 and `-Seed` replays an explicit schedule. `-SkipBuild`
reuses the existing build of this checkout and of named
trees (below); detached worktrees always build. `-CandidateRevision` measures a second
historical revision instead of this checkout, still with this checkout's harness.

The migrated verdict uses direction-normalized paired log-ratios per independent block and a two-sided exact sign-flip
randomization test. Holm step-down controls familywise alpha 0.05 over all 26 predeclared phase/metric slots. Twelve blocks
can reach p = 2/4096 = 0.000488, below the first Holm boundary 0.05/26; six runs per side were not enough for that
family. The legacy six-run Mann–Whitney judge remains available to read historic receipts, but cannot pass migrated CI.
Study schema 3 and judge v2 reject earlier globally balanced allocation records: that design does not support the
independent sign-flip distribution. Old measurements remain diagnostic evidence; qualification requires fresh studies.

- A metric is `regressed` (or `improved`) only when its Holm-adjusted p is at most 0.05 and the candidate's median lies beyond its band, 5%
  for timing and FPS and 2% for process memory, on the worse (better) side. Anything else is `within-noise`: a
  significant shift inside the band, and a shift beyond it that the runs cannot separate from noise, are both
  reported with their values and neither is a verdict.
- Exact budgets (surface bytes, replacement peak, C++ allocations) stay exact: any candidate run median above the
  baseline run-median median is `regressed`, and a raw candidate-round maximum above the retained baseline raw maximum
  independently regresses. The summary reports the baseline/candidate maxima and median/peak verdicts separately.
- The set is `advice-required` when any metric is `regressed`, otherwise `within-noise-budget`, which says that no
  change was established, not that none exists. Advice-required needs developer advice (optimize, reduce scope or defer;
  never a silent rebaseline). Holm correction caps the declared family's false-positive rate at 0.05.
- The analysis uses blocks as the independent units; the two runs per side inside each block summarize that block and do
  not increase the inferential sample count. Exact surface/allocation budgets bypass p-values and keep both the
  any-candidate-run-median-above-baseline-median rule and the independent no-tolerance raw-peak rule.
- Qualification binds each scheduled baseline/candidate run's summary provenance to its hash-verified raw receipt
  before using the summary's unchanged-library classification. It also enforces the absolute whole-frame allocation
  limits on every raw round: zero clean allocations, and at most 64 per frame in Release or 320 in Debug/ASan Debug
  dirty rounds. The declared receipt ceiling must agree with the build profile. Equal over-budget sides remain
  inconclusive; a relative no-growth finding cannot clear the absolute budget.
- Identical source or executable fingerprints are provenance only and do not classify timing flags as chance. A/A
  calibration is a separate study that builds one explicit revision once and measures its exact executable under
  both randomized labels, retaining separate receipts for every invocation. Missing or mismatched full
  harness/toolchain/executable/dependency identity is
  inconclusive. Every copied harness input, including historical include aliases, is byte-verified after overlay and
  around execution. A corrupt copy or failed restoration is a failed study, retained for diagnosis before a fresh run.

`summary.json` keeps the seed, block order, every receipt hash, the migrated decision and the legacy decision over those
same receipt bytes. The legacy judge is loaded from the measured base commit's immutable Git object in its own module
scope; both source hashes and verdict agreement are retained, and report bytes are rehashed before and after judgment.
Unavailable base code, changed reports or changed verdicts remain `policy-review-required`/inconclusive until reviewed.
A changed judge, assignment generator or policy remains `policy-review-required` until the base policy is independently
qualified. The policy binds the assignment protocol and normalized generator/replay source hash as well as the judge;
candidate code cannot inherit trust by retaining the protocol name or self-approve the trust policy.

The [S0-S2 final PR review](../Measurements/CiBudget/2026-10-11-cold-build/final-ci.md) reproduces both complete
methods and all controls from 144 exact raw reports. All three original method-agreement flags remain false and
69/72 controls are unstable; publication/aggregate remain failed and policy qualification stays open. The recorded
implementation-only merge supplies no speedup or accepted non-regression. Raw composition and private-memory shifts
remain investigation targets in the [qualification WIP](../Specs/Plans/Done/ConsumerUiQualification_2026-10-11.md).

To measure work that is not a commit, name the tree instead: `-BaselinePath` and `-CandidatePath` take the top of an
existing DxUi working tree with its dependencies restored (`vcpkg-install.ps1`), such as one feature worktree against
another, or a revision against this checkout's uncommitted edits
(`-BaselineRevision <commit> -CandidatePath .`). A named tree is measured as it is. The harness files that differ
from this checkout's are written into it for the run, with the originals saved under the run directory, and put back
when the run ends; its build output stays, and its receipts report `sourceDirty` when the overlay changed anything. Two
revisions, or a revision and this checkout, are refused when both name one commit. A pair with a named tree is
refused when both trees have the same library source fingerprint (`src`, `include`, `Build`, the build props and the
vcpkg manifests), because nothing differs to measure; that is how uncommitted work on a revision's own commit is
compared with it. `-SkipBuild` on a named tree needs its existing build, and refuses a tree whose overlay changed a
compiled benchmark input, since that build predates the harness its receipts would name. `summary.json` records each
side's revision or path, commit and source fingerprint. Every receipt, comparison and
`summary.json` is retained; an `advice-required` set still needs developer advice.

A merge does not have to wait for a quiet developer machine: the [validation workflow](../.github/workflows/ci.yml) runs
the study on one hosted x64 Release runner. The current workflow allocates 180 minutes for pull requests and 240 minutes
for manual diagnostic runs because twelve blocks across three scenarios produce 144 benchmark receipts. Its
[contract](../Specs/Core/Core_PerformanceAndResources.md#hosted-paired-gate) has the rules; in short:

- **Pull requests.** Every pull request to `main` that changes something the benchmark measures (library sources and
  headers, the build props and vcpkg manifests, the sources of the benchmark executable, its fixtures and samples, the
  build and measurement scripts and the workflow; never Markdown) is measured by the `paired-benchmark` job. It compares
  the pull request's merge ref with that merge commit's first parent, the base as the merge ref was made, in `Default`,
  `MultilineGrid` and `MultilineGridDistinct`, twelve independent blocks each: 24 runs per side per scenario. The job starts for every pull
  request to `main`: its first step decides from the changed paths and its summary names the files that did, and a pull
  request that changes none of them ends the job within a couple of minutes, passed, without restoring or measuring
  anything. The job is not skipped for such a pull request because GitHub names a skipped job by its unevaluated name
  expression, which a required check would never see. The check `paired-benchmark (pull request)` (named apart from the
  push and manual runs of the same job, so that a required check names one check run) can therefore be made required in
  branch protection without holding documentation changes. A step that cannot decide fails the job: nothing passes
  unmeasured because its scope could not be read.
- **Manual runs.** A manual run with `benchmark_baseline` (and optionally `benchmark_candidate` and `benchmark_scenarios`)
  measures the revisions it names with twelve blocks by default. It publishes the verdict the same way and stays green for a
  finding; only a pull request is gated. A manual run is its own concurrency group, so a later push does not cancel it,
  while a newer push to a pull request cancels that pull request's older run.
- **What is published.** The job summary lists each scenario's set verdict and every metric's medians, change, p-value,
  band, same-binary controls and outcome, flagged metrics first. `paired-benchmark-x64-Release` keeps every receipt,
  comparison, `summary.json` and `verdict.json` for 14 days; copy a run worth keeping into `Measurements`.
- **What fails a pull request.** During migration, `policy-review-required` and every `inconclusive` or degraded result fail.
  This includes historic summaries, an untrusted or changed policy, and missing/mismatched toolchain, executable,
  harness or dependency identity. The candidate cannot establish its own trust anchor. A regression is never dismissed
  from a matching source fingerprint alone. Hosted controls drift in several timings in almost every run (the
  [calibration set](../Measurements/HostedPairedGate/2026-10-01/README.md) records 18 of 18), which is why the controls of
  the flagged metric decide and not all twenty-six; exact budgets never drift, so a rise in one always confirms. A
  [second calibration set](../Measurements/HostedPairedGate/2026-10-01/aa-2/README.md) of identical code flagged five
  clean-phase timings, each with a drifted control: inconclusive, so expect an occasional re-run.
- **Unchanged library code.** Matching source/executable hashes identify what ran but do not form a noise model. Timing and
  memory flags remain unresolved until trusted calibration supports the inference; exact budgets remain deterministic.
- **No verdict.** A run that cannot finish fails with the reason in its summary. The usual cause is a pull request that
  changes the harness and the library's interfaces together: its base cannot be built with the merge ref's harness, so
  measure that comparison by hand with `performance-paired.ps1`, as before.
- **Approved tradeoffs.** The gate has no waiver list. A tradeoff the developer approves is recorded in the
  [contract](../Specs/Core/Core_PerformanceAndResources.md) with its measured budget, as the accepted ones are, and a
  maintainer merges over the failed check.

To judge a local or retained run the same way, point the verdict script at its reports directory:
`./Tools/Publish-BenchmarkVerdict.ps1 -Reports .build/paired/<run>/reports [-Gate]` prints the summary, writes `verdict.md`
and `verdict.json` beside `summary.json` and, with `-Gate`, exits 1 for anything but a pass. A laptop in use drifts in
every control, so a flagged metric there reads as inconclusive.

Hosted runs are serial on one machine but not a controlled quiet desktop; record that limitation.
`-Scenario MultilineGridRetention` extends the French multiline fixture with six complete passes through
its 1,000 rows. It records process memory, handles and retained surface bytes every 200 frames, after
clearing the Grid model, and after destroying the control tree/detaching the host. Compare identical
harness hashes and configurations. This bounded retention experiment is separate from the common
short benchmark and does not establish hours-long, multiple-view or hardware presentation acceptance.
`-Scenario MultilineGridHeap` adds process-local heap walks outside the timed rounds.
It reports busy/free blocks, overhead, region commitment and per-heap errors, using bounded
enumeration and one heap lock at a time. Partial/failed walks are not total memory accounting.
`MultilineGridHeapPaced` additionally targets 50 retention frames/second to distinguish
frame-count effects from wall-clock cleanup. These opt-in diagnostics never pace production;
their retention timing is not performance acceptance. The five FPS rounds remain unpaced.
[Matched heap attribution and rejected experiments](../Measurements/GridTextOverflow/2026-09-21/heap-attribution/README.md)
retain the observations, limits and unresolved resource gate.
Every `test.ps1` invocation runs the complex-UI benchmark, including filtered suite runs, and embeds its scenarios
and report path in every suite receipt. Without `-PerformanceBaseline`, the result is explicitly **unpaired**.
This records throughput but cannot claim absence of regression. CI artifacts retain those measurements; a developer
must supply a matched baseline comparison before accepting an implementation change.

The fixture is 1280×720 at 96 DPI, reduced motion, 83 controls: a root, 16 cards each containing a label, toggle,
slider and progress bar, plus a Tree and four-column Grid backed by 1,000 rows. After 20 warm-up frames it runs
five rounds of 40 frames for each scenario. Clean frames reuse the prepared surface; dirty frames update 32 values,
scroll the grid and repaint. A screenshot is recorded outside timing at `.build/test-artifacts/complex-ui.png`.

For changes to multiline grid rendering, also run `performance.ps1 -Scenario MultilineGrid` on
both implementations. Its distinct fixture, `dxui-complex-ui-multiline-grid-v1`, uses long French
sentences, explicit paragraphs, combining accents and an emoji, 64-DIP rows and a two-line clamp.
The grid advances one row per dirty frame to exercise reuse across viewport changes. Other controls,
round counts, completion readback, resource gates and measurement methods remain the same.
All four columns of a row share one text, so a frame exercises only about six distinct layout-cache keys; the
fixture understates cache misses for grids with distinct per-column text.
The harness records `complex-ui-multiline-grid.png` outside timing. This optional fixture does not
replace the default benchmark; never compare reports from the two different scenarios.
`-Scenario MultilineGridDistinct` (`dxui-complex-ui-multiline-grid-distinct-v1`) keeps that geometry, clamp and
scrolling but gives every cell its own French text (four column-specific sentences per row, with accents and an
emoji), about 24 distinct layouts per frame, and keeps the Tree's short names; it records
`complex-ui-multiline-grid-distinct.png`. Run it with `MultilineGrid` for any change to grid text layout or its
cache: the repeated-text fixture cannot show conflict misses, and this one cannot show sharing between identical
values. In `MultilineGrid`, drawing the Tree's long names with their color emoji on WARP takes most of a dirty frame
and the multiline grid almost none of its time
([frame-cost investigation](../Measurements/ReviewFollowUps/2026-09-29/frame-cost/README.md)), so a grid text-layout
change shows there in allocations and memory long before it shows in FPS; the distinct scene's short Tree names
leave its frame to the grid.

Receipts record completed offscreen WARP FPS, p50/p95 total frame milliseconds, p95 preparation and CPU composition
times, C++ allocation counts with the gated dirty per-frame ceiling (`dirtyAllocationCeilingPerFrame`: 64 in
Release, 320 in Debug where the debug STL allocates container proxies; clean rounds must allocate nothing), exact
surface payload and replacement peak, process private bytes and working set
with sampled peaks and private-byte growth. A separate FX5 [performance fixture](#performance-fixtures) receipt (written by every Embedded run to
`.build/test-artifacts/performance-fixtures/`; `DxUi.EmbeddedTests.exe --memory-receipt <report.json>` or
`--memory-receipt-hardware <report.json>` on demand) records live tracked C++ bytes, the view's retained text layouts
and bitmaps, the hidden residency delta, control object sizes and, on a hardware adapter, local and non-local video
memory per phase; it also lists every retained cache with its entries and resident bytes and reports each line of the
`G13` memory budget as a counter beside its limit, a line over budget naming the plan item that closes it; see
[memory metrics](../Specs/Core/Core_PerformanceAndResources.md#memory-metrics). Source commit/content fingerprint, executable/fixture hashes, compiler,
machine, CPU, OS, WARP binary version, active power policy, native architecture and configuration make the comparison
auditable. The fixture fingerprint covers the minimal benchmark entry (`Embedded.Tests.BenchmarkMain.h`), benchmark, shared
sample scene and graphics helper; receipts declare `workloadOwner: DxUi`. Functional tests run in a separate
non-inlined function so their stack frame is not part of benchmark entry. A Debug run of the paired benchmark executable draws
the [marks of controls outside their bounds](layout.md#a-control-smaller-than-what-it-draws); the test program turns them off.
Changes to those inputs invalidate earlier fixture comparisons, so measure a fresh baseline with the final harness on the previous implementation before comparing a candidate. `-SkipBuild` is recorded; the caller is responsible for matching existing binaries to the recorded sources.

FPS includes target clear and a blocking readback of one pixel into a reusable staging texture, ensuring submitted
work has completed. It excludes PNG encoding, statistics serialization and process-memory sampling. This readback
exists only in the benchmark. It is **not displayed FPS**, GPU timestamp duration or a hardware-GPU performance claim.
Private bytes/working set include the fixture and OS/driver allocations; C++ counters do not intercept all driver
allocations. Surface payload excludes driver overhead. A fixed-size fixture does not establish every consumer's budget.

The comparison uses the median of five rounds: 5% timing/FPS and 2% process-memory investigation bands; deterministic
surface and allocation budgets allow no growth. These bands identify noise, not acceptable slowdowns. Retain all
rounds, repeat suspicious results with the original baseline on the same quiet fixture, and investigate trends even
inside the bands. A mismatch or regression returns nonzero and writes a comparison receipt. Do not increase a
tolerance or replace a baseline to hide a slowdown. Present measured options: optimize, reduce optional work, or
defer/revert the new development; ask the developer for advice before accepting a confirmed degradation.

For shipping decisions also measure hardware rendering and actual presented FPS/frame pacing at the consumer's
target refresh rate, 96/144/192 DPI, large lists, text entry, animations, multiple views, resize and device recovery.
Record GPU/driver, power policy, resolution, controls/data size, texture/cache totals, p50/p95/p99 frame/input latency,
CPU time, allocations and bytes, handles, threads, wake-ups and long-run retained memory. Hidden/idle work must stay
zero. WARP numbers cannot stand in for native graphics hardware, physical input or screen-reader checks.

## Work counters

Timing varies from run to run; work counts do not. The library counts, per thread and in every configuration, the work
behind a frame: `Paint` executions, controls visited by paint, tick and hit-test walks, preparations, renders, presents
and pixels repainted, wakes by source, every text layout, text format, geometry, brush, bitmap, effect, layer, command
list, device context and D3D11 device it creates (and each implicit `DrawText` layout), backdrop blurs, UI
Automation snapshot builds with their records and bytes, and rich-text hover title resolutions with any semantic elements
a hover lookup scans. The counters are private test instruments, not public API; the
[performance and resources contract](../Specs/Core/Core_PerformanceAndResources.md#work-counters) defines each one.

A library test measures an action with `Detail::WorkCounterScope` and asserts exact counts, for example that a clean
frame creates nothing or that an action paints exactly the controls it changed. To count destructions and churn, it installs a
`Detail::ResourceLifetimeTracker` over storage it allocates beforehand. New library code creates those resources only
through the counted helpers (`CountedCreateTextLayout(factory, …)` instead of `factory->CreateTextLayout(…)`);
`Tools/tests/Test-CountedCreation.ps1` fails on a raw call, whatever its receiver.

Plain text a control draws through its host goes through `DrawHostText` (which `DrawCenteredText` uses), not
`DrawText`: the host keeps one layout per string of its last paint, so an unchanged string is laid out once, not on every
frame. A hover frame of the ComplexUi fixture (`FX5`) creates no text layout. The
[contract](../Specs/Core/Core_PerformanceAndResources.md#retained-text-layouts) states the key, the bound, what releases
the layouts and the oracle that proves they draw exactly what `DrawText` draws; `--test-retained-text-layouts` runs the gate.
A string drawn as plain glyph runs on one line keeps those runs instead of its layout
([retained text glyph runs](../Specs/Core/Core_PerformanceAndResources.md#retained-text-glyph-runs),
[receipt](../Measurements/PerformanceAndMotion_2026-11-13/W6.5/README.md)): about 434 B per string all-in against about
18 KB, so the dense `FX12` screen keeps 0.44 MB for its 1,014 strings instead of 18.2 MB, with the same pixels.

Popups keep what their surface draws with: an open `ComboBox` list or menu popup makes its shadow masks and effects,
its backdrop's clip and its gradients once and reuses them until the popup's size, theme, DPI or device changes. A
steady popup frame (a hover or keyboard step) creates none of them; only a `Solid` `ComboBox` list, drawn over the
view's content, still runs its two shadow passes, because no retained form of them gives its exact pixels. Since W5.12
a blurred `ComboBox` list blurs the view's own surface in the paint that draws it, copying only what lies under it and
its blur's reach, so its work is bounded by its own area and a region frame under it equals a whole frame; a menu popup
window takes DWM's transient backdrop and draws no blur or shadow of its own ([overlay
backdrops](../Specs/Core/Core_PerformanceAndResources.md#overlay-backdrops)). A menu popup renders once per open.
`PaintTransientSurface` keeps its backdrop's clip and blurred capture in your `TransientSurfaceBackdrop`; `SetCapture`,
`Reset` and `ReleaseRetainedBlur` release them. A backdrop without a capture blurs the view's own surface behind the
surface. `CaptureTransientSurfaceBackdrop` is kept only so existing code compiles: it captures nothing and returns a
backdrop without a capture, so a surface no longer shows anything from outside the view, such as the desktop behind the
window. The [contract](../Specs/Core/Core_PerformanceAndResources.md#popup-surfaces) states the keys and releases;
`DxUi.EmbeddedTests.exe --test-popup-surfaces` compares the frames with the code before W2.4
([receipt](../Measurements/PerformanceAndMotion_2026-11-13/W2.4/README.md)).

```powershell
# The ComplexUi work receipt: per-frame counters for 40 clean and 40 dirty frames, with the C++ allocation sink.
.\.build\x64\Release\DxUi.EmbeddedTests.exe --test-work-counters .build\work-counters.json
```

Today a dirty ComplexUi frame paints all 83 controls and makes 2 C++ allocations in Release (54 at the
[baseline](../Measurements/PerformanceAndMotion_2026-11-13/W0.1/README.md)); a clean frame makes none and creates nothing
([receipt](../Measurements/PerformanceAndMotion_2026-11-13/W2.5/WorkCounters/README.md)).

The source matcher proves only that DxUi's source names no raw creation call. Counting COM wrappers, which exist only in
test executables, check what actually reaches Direct2D and DirectWrite: a test constructs
`NativeWorkTests::CountingWrappers` (`Tests/Support/Support.Tests.CountingDirect2D.h`) before it creates its
`GraphicsDevice`, and every Direct2D factory, device and device context and every DirectWrite factory the
host then creates is a wrapper around the real object. The wrappers count each creation by kind, to compare with the
helpers' counts (`CompareCreations`), and each Direct2D draw call in `frame.drawCalls`, which stays 0 wherever no wrapper is
installed. They pass every call through unchanged and change no pixel; they run in dedicated tests, not whole suites.

```powershell
# The ComplexUi receipt under the counting wrappers, then pixel identity and cost with and without them.
.\.build\x64\Release\DxUi.EmbeddedTests.exe --test-counting-wrappers .build\wrapped.json .build\wrapper-comparison.json
```

On that fixture the wrappers see exactly the helpers' creations on every frame, and a dirty frame makes 399 Direct2D draw
calls, a clean frame none ([receipt](../Measurements/PerformanceAndMotion_2026-11-13/W0.1/CountingWrappers/README.md)).

## Performance fixtures

The performance and motion plan measures fourteen fixtures, `FX1`-`FX14`: idle carets, a `ComboBox` popup, `Grid`
scrolling, menus, the 83-control ComplexUi scene (`FX5`), accessibility, IME, rich typing, large lists, live resize,
motion, dense screens, the whole application and a tooltip path. Each is defined once and every measurement runs that one
definition: work counters and memory per step, timing on hardware, the incremental-versus-fresh pixel oracle and the gates
of later items. Two runs of a fixture on WARP must record equal counters; the test suites check it.

```powershell
# Counts and memory of FX5 at 1280x720, 96 DPI, WARP, with provenance; written under Measurements/PerformanceAndMotion_2026-11-13/FX5.
./performance-fixtures.ps1 -Fixture FX5
# The 3840x2160, 192 DPI variant on the hardware adapter.
./performance-fixtures.ps1 -Fixture FX5 -Variant uhd-192dpi -Adapter Hardware
```

A receipt records every counter per step and phase, the memory fields above, and the source commit, build, compiler, OS,
adapter and driver, display refresh rate, power plan and how busy the machine was; it changes nothing on the machine.
Timing stays "not measured" unless it comes from `performance-timing.ps1` on a hardware adapter. Built today: `FX1` (idle carets),
`FX2` (`ComboBox`), `FX3` (`Grid`), `FX5` and `FX14` (tooltip path). `FX4` (menus: a 4,096-row menu stepped
100 times with the keyboard, an open/close cycle and ten menu sessions in an embedded-only application) is built but
interactive only, because a menu takes the foreground: ordinary runs print `FX4: interactive, not run`, and it runs only
with the person's agreement, under the desktop lease (`test.ps1 -Interactive -Suites Menu -Tests
TestPerformanceFixtureFx4IsDeterministic`, `performance-fixtures.ps1 -Fixture FX4 -Interactive`). Each of its steps
renders the popup within the step while the popup's host holds its frame-latency credit, so the paced popup never defers a
step's paint to a later one; see its [run sheet](../Measurements/PerformanceAndMotion_2026-11-13/FX4/README.md). See the receipts of
[FX1](../Measurements/PerformanceAndMotion_2026-11-13/FX1/README.md), [FX2](../Measurements/PerformanceAndMotion_2026-11-13/FX2/README.md),
[FX3](../Measurements/PerformanceAndMotion_2026-11-13/FX3/README.md), [FX5](../Measurements/PerformanceAndMotion_2026-11-13/FX5/README.md) and
[FX14](../Measurements/PerformanceAndMotion_2026-11-13/FX14/README.md), the
[contract](../Specs/Testing/Testing_Validation.md#performance-fixtures) and the
[fixture-author guide](../Tests/README.md#performance-fixtures).

`FX6` (accessibility), `FX7` (IME) and `FX13` (whole application) run on the embedded host. `FX6` counts snapshot
builds, records and bytes per mutation with no UI Automation client and with one, per `Slider` step and per pixel of a
`Splitter` drag, and the units a word walk over a 64 Ki-unit document visits; its "client" is the client gate's test
switch, so no count depends on when events arrive. It also counts copies of its document (`cppLargeAllocations`): since
the text-provider change (`W8.4`) a word step copies none and the 64-step walk visits about 1,600 units, where every step
used to rescan the document from its start (2.1 million units). Since incremental publication (`W8.2`, [receipt](../Measurements/PerformanceAndMotion_2026-11-13/W8.2/README.md))
a `Slider` step re-reads one record and builds no whole window, and the `Splitter` drag builds once, at its release. A
layout that moves every control still costs a publication that rebuilds every bounding rectangle (about 11 ms on a
2,000-control form), so geometry-only publications are published at most once per 100 ms and once when the layout settles.
Since the build-cost change (`W8.3`, [receipt](../Measurements/PerformanceAndMotion_2026-11-13/W8.3/README.md)) a whole
build reads labels from an index, tests control types without `dynamic_cast` and shares text controls' text, and a scroll
moves its scroll scope instead of every rectangle. `FX7` composes and commits ten syllables through the production text
store in a 64 Ki-unit `TextField` and `RichTextEditor`, one TSF lock per step, and counts the copies of the document
(`cppLargeAllocations`). `FX13` idles an application for 60 simulated seconds with nothing armed and with a focused
caret, then hides it; its cold start to the first presented frame is a separate real-time receipt. See the
[FX6](../Measurements/PerformanceAndMotion_2026-11-13/FX6/README.md),
[FX7](../Measurements/PerformanceAndMotion_2026-11-13/FX7/README.md) and
[FX13](../Measurements/PerformanceAndMotion_2026-11-13/FX13/README.md) receipts.

## Frame timing on hardware

The five-round receipt above cannot confirm a small speed-up: a clean round lasts about 15 ms and every frame waits
for its own readback. `performance-timing.ps1` is the method for timing budgets and design decisions
([contract](../Specs/Core/Core_PerformanceAndResources.md#frame-timing-method)). Each run is a fresh process of at least
1,000 frames and 2 s that records, per frame, the UI thread's preparation and composition cycles separately and the
GPU time from D3D11 timestamps read one frame late. Runs are interleaved A/B/B/A in sessions, six metrics are judged
against a 3% (CPU) or 5% (GPU) equivalence margin, and every result states its minimum detectable effect.

A calibration measures one executable in every slot and records each metric's same-binary noise floor; a metric whose
floor is not below its margin becomes advisory. It needs a quiet machine with a hardware GPU and takes about three
minutes for five sessions of FX5 dirty frames, plus the build:

```powershell
./performance-timing.ps1 -Purpose Calibration -Fixture FX5 -Phase Dirty -OutputDirectory Measurements/PerformanceAndMotion_2026-11-13/W0.2/calibration-FX5-dirty
# Compare a baseline executable (A) with this tree (B); six sessions are the minimum for a difference:
./performance-timing.ps1 -Purpose Comparison -Sessions 6 -BaselineExecutable <baseline>/DxUi.EmbeddedTests.exe -CalibrationPath <calibration>/receipt.json
# Exercise the method without a verdict, for example under load, on WARP or without changing the power scheme:
./performance-timing.ps1 -Purpose Smoke -Sessions 1 -PowerPlan Keep -IdlePreflight Record
```

The study switches to the existing High Performance power scheme and restores the original however it ends; it
never creates a scheme or asks for elevation, so use `-PowerPlan Keep` (smoke only) where the scheme is absent. Only
the measuring UI thread is pinned, by default to the quietest physical core. A run is admitted on what disturbs the
measurement, not on total load: every run records whether the measuring thread kept its processor for the whole frame,
how busy its core's sibling and its own processor were, and how many logical processors other processes kept busy;
each session also records how busy other processes kept the measured GPU. The measured process keeps its own helper
threads (Direct2D, DirectWrite, driver workers) off the measuring core through CPU sets (`-CoreIsolation On`, the
default): a busy sibling makes frames about 50% slower. Under the default provisional rule a session starts when other
processes keep at most a quarter of the logical processors busy (8 of 32), its four runs' other load may differ by at
most 2 logical processors (two extra busy ones cost FX5 about 1.6%, four about 3.2%), and a calibration or comparison
repeats a session whose runs were disturbed, up to three times. A refused preflight waits and retries, and an
interrupted study resumes from its checkpoint when the same command runs again. `-Admission Legacy10` restores the
original 10%-of-the-host preflight. Wait for a quiet window rather than stopping other work. A calibration or comparison
refuses WARP, Debug, short runs and fewer sessions.

The limits come from a load-sensitivity study that measures FX5 quiet against busy logical processors placed away from
the measuring core (and, optionally, one on its sibling). A partial study (26 of 30 sessions) found two extra busy
logical processors within the margin and four outside it; the next one brackets that boundary (about nine minutes on a
quiet machine, resumable):

```powershell
./performance-timing.ps1 -Purpose LoadSensitivity -Fixture FX5 -Phase Dirty -PreflightSeconds 1 -LoadLevels 0,1,2,3,4 -NoSiblingArm -CalibrationPath Measurements/PerformanceAndMotion_2026-11-13/W0.2/calibration-FX5-dirty/receipt.json -OutputDirectory Measurements/PerformanceAndMotion_2026-11-13/W0.2/load-sensitivity-FX5-dirty
```
New fixtures plug in through `FrameTiming::MakeFixture` in `Tests/Embedded/Embedded.Tests.FrameTiming.h`.

A timed dirty frame is always a step the fixture declares. A fixture whose timed phase cannot continue past its last
step (FX3's wheel reaches the end of the list) has its scene rebuilt, untimed, before the phase starts again; set
`timedPhaseRepeats` in its definition only when every step past the last does the same work (FX5). A judged dirty run
refuses frames that prepare nothing, and a metric measured with a clock too coarse for its margin (the UI-thread cycle
clock moves in steps of about 427 cycles) is advisory, so a 0.00% floor from a constant statistic is never judged.

On the reference machine (RTX 5080, 15 November 2026), FX5 dirty frames judge median preparation cycles (noise floor
0.55%, minimum detectable effect 0.35%), median submission time (0.55%, 0.39%) and median GPU frame time (1.24%,
0.63%); median composition cycles, p95 UI-thread cycles and p95 GPU frame time are advisory
([receipt and table](../Measurements/PerformanceAndMotion_2026-11-13/W0.2/README.md)). FX3 dirty frames (Grid wheel) judge
median preparation cycles (1.85%, 0.87%) and median submission time (1.69%, 0.83%); its GPU median is advisory there,
with a 5.64% floor above the 5% margin, as are its composition cycles (a constant ten clock steps) and both p95 values.
The committed receipt is the retained form, about 43 KB per calibration; the full receipt with every per-frame sample
stays under `.build/reports/frame-timing/raw/`, and `Tools/Convert-FrameTimingReceipt.ps1` converts an existing full
receipt, refusing if any judged value would change.

### Where a frame's time goes

`performance-attribution.ps1` records, on a hardware adapter, where the UI thread's frame time goes on `FX5`, `FX3` and
`FX12` at 1920x1080 and 3840x2160: frame CPU and GPU time from the timing method above; the time inside `EndDraw`,
Direct2D draw calls and DirectWrite layout creation, measured through the test-only counting wrappers, with DxUi's own
code as the rest of preparation; the share of sampled CPU by module (DxUi, `d2d1`, `dwrite`, `d3d11` and the driver,
runtime, system); and the window host's `Present` time. The module shares come from sampling inside the test process, so
no kernel-trace rights are needed; the run records whether kernel sampling would have been allowed. It reads the power
scheme without switching it, refuses a receipt unless High performance is active and the machine is quiet, measures a pass
again when other processes disturbed it or its frames did no work, and keeps per-frame data in the build tree:

```powershell
# The two cases the W0.7 decision rule reads first (about 3 minutes), then the rest, reusing their clean passes:
./performance-attribution.ps1 -Purpose Receipt -CaseSet Decision
./performance-attribution.ps1 -Purpose Receipt -SkipBuild -ResumeFrom .build/reports/frame-attribution/Receipt-Hardware-<utc>
# Or the whole receipt at once: about 15 minutes on a quiet machine (18 cases, three 10 s passes each, plus scene builds).
./performance-attribution.ps1 -Purpose Receipt
# Exercise the method on WARP or under load, without a receipt:
./performance-attribution.ps1 -Purpose Smoke -Adapter Warp -Seconds 1 -IdlePreflight Record
```

The method and its limits are in [the performance contract](../Specs/Core/Core_PerformanceAndResources.md#hardware-attribution-method).

The first receipt (23 November 2026, RTX 5080; [README and tables](../Measurements/PerformanceAndMotion_2026-11-13/W0.7/README.md))
measures budget `G5`, a full repaint of the 2,000-control screen at 4K (`FX12@uhd-192dpi`): 9.5 ms of UI-thread CPU and
11.6 ms of GPU busy time against at most 4 ms of CPU with GPU below CPU, so `G5` is not met. About 94% of that frame is spent
inside Direct2D calls.

## Trace provider

DxUi writes a [TraceLogging](https://learn.microsoft.com/en-us/windows/win32/tracelogging/trace-logging-about) provider
that shows, on your own machine and without a debugger, when input arrived, when a frame was requested and why, how long
preparation took and when the frame was presented. It is the way to measure input-to-present latency and to diagnose a
stall in the field.

| | |
| --- | --- |
| Provider name | `DxUi` |
| Provider GUID | `{89b12dac-c17b-5934-baa0-35b9f94990e6}` (the EventSource name hash of `DxUi`, so tools that accept `*DxUi` find it) |
| Level | 4 (information), every event |
| Keywords | `0x1` input, `0x2` frame, `0x4` wake |

The provider is registered for the life of the process and is dormant until a session enables it. While no session
listens, each event site is one branch: nothing is allocated, formatted or locked, and the ComplexUi dirty frame still
makes exactly its 2 Release allocations. With a session listening, events are written on the thread doing the work and
still allocate nothing ([receipt](../Measurements/PerformanceAndMotion_2026-11-13/W0.8/README.md)). An `EmbeddedHost`
gains no thread, timer or window. Events carry identifiers, counts, sizes,
reasons, results and times only: never text, control names, file paths or document content.

### Capture a trace

From an elevated prompt (or as a member of Performance Log Users, the right ETW sessions need):

```powershell
.\Tools\Capture-DxUiTrace.ps1 -Start     # file-backed session; .build\traces\DxUiTrace.etl unless -OutputPath says otherwise
# ... run the application and reproduce the stall ...
.\Tools\Capture-DxUiTrace.ps1 -Stop      # stops the session and decodes the events to DxUiTrace.xml beside the .etl
```

The tool uses only the inbox `logman` and `tracerpt`; the `.etl` also opens in Windows Performance Analyzer. Without the
tool: `logman start DxUiTrace -ets -p {89b12dac-c17b-5934-baa0-35b9f94990e6} 0x7 0x4 -o dxui.etl -ct perf`, then
`logman stop DxUiTrace -ets`.

### Event schema

Every event has `HostId` (UInt32: a process-unique host number, 1-based, assigned on a host's first traced event; 0 for a
wake that belongs to no single host) and `Qpc` (UInt64: `QueryPerformanceCounter` ticks, the one clock of every event).
The ETW header adds the process, thread and session time. Fields are written in the order listed.

| Event | Keyword | Fields after `HostId` | Written when |
| --- | --- | --- | --- |
| `InputReceived` | input | `Input` (UInt64), `Kind` (UInt8), `Qpc` | A `WindowHost` receives a mouse move, button down or up, wheel, key down or up, or character message; an `EmbeddedHost` receives a `DispatchPointer`, `DispatchKey` or `DispatchCharacter` call. |
| `FrameRequested` | frame | `Frame` (UInt64), `Input` (UInt64), `Reason` (UInt8), `Qpc` | A `WindowHost` invalidates its window, or an `EmbeddedHost` calls the application's `requestPreparation`; only the first request for each frame. |
| `PrepareBegin` | frame | `Frame`, `Input`, `Qpc` | A `WindowHost` render pass or an `EmbeddedHost::Prepare` begins painting. |
| `PrepareEnd` | frame | `Frame`, `Input`, `Result` (HRESULT), `Pixels` (UInt64), `Qpc` | That painting ends; `Pixels` are the device pixels cleared and repainted. |
| `Present` | frame | `Frame`, `Input`, `Partial` (Boolean), `Result` (HRESULT), `Qpc` | A `WindowHost` `Present` or `Present1` call returns. |
| `Composite` | frame | `Frame`, `Input`, `Qpc` | An `EmbeddedHost::Composite` draws the prepared surface. |
| `Wake` | wake | `Source` (UInt8), `Qpc` | DxUi takes a turn on the owner thread because something woke it. |
| `HitReuseOff` | input | `Qpc` | A host stops reusing pointer hit results: the first control whose hit testing it cannot see attached (`ControlHost::DebugGetFirstUnreportedHitControlType` names it). |
| `InputDispatched` | input | `Frame` (UInt64), `Input` (UInt64), `Kind` (UInt8), `FirstInput` (UInt64), `Moves` (UInt32), `OwesFrame` (Boolean), `FirstArrivalQpc` (UInt64), `LastArrivalQpc` (UInt64), `Qpc` | A `WindowHost` dispatches a pointer move to its controls ([pointer-move pacing](../Specs/Rendering/Rendering_Win32Host.md#pointer-move-pacing)): `Input` is the latest move dispatched, `FirstInput` the first move it absorbed while a frame was in flight, `Moves` how many moves it stands for, `FirstArrivalQpc` and `LastArrivalQpc` when the first and the latest arrived, `OwesFrame` whether it left a frame to render. `Frame` is the host's next frame. |
| `FramePaced` | frame | `Frame` (UInt64), `Source` (UInt8), `TargetQpc` (UInt64), `SampleQpc` (UInt64), `PeriodQpc` (UInt64), `Clamped` (Boolean), `Qpc` | A paced `WindowHost` frame samples its animation time ([frame pacing](../Specs/Rendering/Rendering_Win32Host.md#frame-pacing)): `TargetQpc` is the compositor's target time the frame's present is predicted for (0 without statistics), `SampleQpc` the time the animation sample stands for (the target unless clamped or fallen back), `PeriodQpc` the refresh period, `Clamped` whether the hitch clamp shortened the step. `Frame` is the frame the sample is for. |

`Kind`: 1 pointer move, 2 pointer down (any button, double clicks included), 3 pointer up, 4 wheel, 5 key down, 6 key up,
7 character, 8 pointer leave and 9 pointer cancel (embedded dispatch only). `Reason`: 1 invalidate (a control or the host
changed what the view shows), 2 visibility (shown again), 3 recovery (a device or resource retry), 4 continuation
(content preparation continues, or the view changed during its own preparation), 5 input wake (embedded: the request an
input dispatch deferred until it returned). `Source` of `Wake`: 1 animation timer, 2 `EmbeddedHost::AdvanceAnimation`, 3 menu
submenu-hover timer, 4 `WM_PAINT`, 5 a paced-frame message, 6 the paced skip timer. `Source` of `FramePaced`: 1 compositor
statistics, 2 fallback to the current time, 3 a test's animation clock. A paced frame samples its target time when
`Source` is 1, `Clamped` is false and `SampleQpc` equals `TargetQpc`; the animation clock itself has 1 ms resolution.

### Input to present

Numbers are per host. `Input` on `InputReceived` counts that host's inputs; `Frame` counts its preparations. A
preparation records the newest input the host had received when it began, and its `PrepareEnd`, `Present` and
`Composite` carry that number. So the present that first shows input *N* is the first `Present` (or `Composite`) on the
same host whose `Input` is at least *N*, and input-to-present is the difference of their `Qpc` values divided by the
`QueryPerformanceFrequency`. `FrameRequested.Frame` names the frame that will satisfy the request.

A paced `WindowHost` dispatches at most one pointer move per presented frame: moves that arrive while a frame is in flight
are merged into one dispatch at the next frame. For pointer moves, measure from `InputDispatched`: the present that shows it
is the first `Present` whose `Input` reaches its `Input`, and input-to-present is taken from its `FirstArrivalQpc`, the first
move it absorbed, so the wait for the frame in flight is counted (from `LastArrivalQpc` it would be hidden). Counting
`InputDispatched` events with `OwesFrame` between consecutive `Present` events checks the one-per-frame rule.

The hardware measurement (plan item W3.7, budget `G8`) runs the `FX3` grid in a `WindowHost` under a stream of pointer moves
and writes `.build/w37/input-to-present-<refresh>hz.json` with the p50 and p99 from the first and from the latest move. On a
quiet machine with a hardware adapter, at each refresh rate to judge (60 and 144 Hz):

```powershell
$env:DXUI_W37_HARDWARE_GATE = '1'
.\test.ps1 -Configuration Release -Suites WindowHost -Tests TestPointerPacingInputToPresentOnHardware
```

Without the variable the test records the evidence and judges nothing; on WARP it reports a capability skip.

Numbers advance only while something listens, so a second session in the same process continues where the first one
stopped; compare numbers within one host and one session. An embedded
application presents on its own schedule: `Composite` is when DxUi drew into the application's target, and the
application's own present follows it.

## Dedicated library evidence

The [no-capture menu scaling record](../Measurements/MenuDescriptions/2026-09-21/scaling-v1/README.md)
retains the first 320-cycle probe and its non-monotonic private-memory changes.
The current v4 diagnostic retains live/free process-heap counters; partial heap
errors must be reported, and heap totals are not total process memory or native
call-stack attribution. No per-entry cost or resource acceptance is inferred.

Use `./test.ps1 -Configuration Release -Suites MenuResourceScaling` to investigate
the incremental cost of menu descriptions. The diagnostic keeps the window extent
constant, rotates described-row counts and samples before opening, after ordinary
paint and after closing. It performs no menu bitmap capture. Its raw JSON lines
are retained in the suite log, including DPI, entry counts and process/handle
counters. Release x64 CI runs it alongside the existing native matrix.
This suite and `MenuResources` require foreground interaction. Run them locally with
`./test.ps1 -Interactive -Suites MenuResourceScaling` (or `MenuResources`), which asks first, holds
the desktop lease and restores the foreground window, focus and cursor; `--no-activate`
is rejected. V4 records all 320 native extents from a visible owned parent on one
monitor. Earlier locally failed activation-blocked runs remain invalid evidence.
The first description enables a whole-menu semantic tree; later descriptions add
text layouts. A process-memory delta divided by the number of entries is therefore
not a measurement of one entry's allocation. Treat this as attribution evidence,
not a substitute for the required matched-source performance comparison.

`./test.ps1 -Configuration Release -Suites MenuTextLayoutResources` isolates the
native text-layout path: twelve Body labels, twelve Small descriptions, their
pairs (what a described row held before it held one layout) and twelve rows of one
formatted layout each (what it holds now), sampled before creation, before/after
metrics and after release. It uses 32 rotated cycles without popup, semantic tree
or paint and does not take focus. Compare its live-heap deltas with the whole-menu
probe; private-memory changes still include allocator retention and cannot identify
an individual allocation. Fixture v5 of `MenuResourceScaling` also opens described
menus whose captions all differ, which the earlier cases (one caption in every row)
cannot show.

The [popup-local sharing experiment](../Measurements/MenuDescriptions/2026-09-23/popup-text-sharing/README.md)
compares separate, combined and shared native layouts. Sharing equal text/font/width
reduces duplicate shaping storage; unique captions do not have the same saving.
Its text-only evidence is separate from whole-menu and common-scene acceptance.
The same packet retains a matched whole-menu comparison: twelve repeated-caption
rows use 575,310 versus 367,894 live heap bytes. A described row now holds the one
formatted layout that experiment called combined, instead of shared layouts, so the
saving no longer depends on repeated captions. The
[row-layout packet](../Measurements/MenuDescriptions/2026-09-30/row-layout/README.md)
measures it against that sharing in the whole menu (Release x64, `MenuResourceScaling`
v5, open minus before): rows with distinct captions use 33.7% (twelve), 36.6% (24) and
38.2% (48 rows) fewer live heap bytes, and rows that all repeat one caption use 1.6%,
4.8% and 6.9% more. Its captures and the gallery sheets are byte-identical to main's.
It is live heap in an open menu, not the common-scene flag below. The
[six-profile native qualification](../Measurements/MenuDescriptions/2026-09-23/native-ci-sharing/README.md)
passes functionally with explicit ARM64 desktop skips. Its common-scene timing flags compare two
described-menu builds, not the feature against unchanged main; the matched pairs against main never
flag clean frame p95. Their clean private-memory increase, once accepted under a waiver, does not
reproduce in a [six-run local paired set](../Measurements/MenuDescriptions/2026-09-30/paired-local/README.md)
(+0.36%, p = 0.70), so the waiver is removed; consumer adoption remains separate.

`DxUi.EmbeddedTests.exe --benchmark-grid-selection <report.json> [parts]` is an opt-in measurement of Grid selection
membership, run in Release. It uses synthetic data and only the public `Grid` and `GridSelectionModel` interfaces, so
one source measures any revision; `parts` names some of paint, selectionCost, membership, retention, mutators, preserve and
complexUiScene. It paints Grids of 1,000 to 1,000,000 rows, selected as Ctrl+A selects them, offscreen
on WARP (the time and the UI thread's cycles of Prepare, the time of the whole frame, and the C++ allocations and
bytes of each round), isolates what `IsSelected` costs inside such a paint (one Grid painted alternately with a small and
a full selection that draw alike), times `IsSelected` per call over selections of 0 to 1,000,000 ids with the questions in
an order a processor learns and in a random one it cannot, counts the C++ heap bytes a selection model holds after Ctrl+A
and after each way back from it, times the selection model's mutators with their C++ heap bytes and `PreserveOrdered` over
a long list, and reports how many rows the default complex-UI scene's Grid
holds selected (none). Its entry is dispatched outside `Embedded.Tests.BenchmarkMain.h`, so the complex-UI fixture's hashed inputs do not change.
Compare builds of the one harness as an interleaved A, B, B, A set (A, B, C, C, B, A for three). The
[record of the sorted selection copy](../Measurements/GridSelection/2026-10-01/README.md) does so, ten runs per side
twice and then for three builds: `IsSelected` costs 9 to 16 ns from 1,500 to 1,000,000 selected ids when a processor can
predict the questions (48 to 149 ns when it cannot), where a scan cost up to 94 us, and a paint no
longer grows with its selection (27% to 30% less Prepare time at 200,000 selected rows and 70% to 73% less at
1,000,000; the 20,000-row difference of a few percent is below what the runs separate). The record also shows what
it costs: 8 bytes per selected row, and a sort in `SetRange` over ids that do not already ascend. Its second set shows that
a binary search is dearer than a scan for 2 to 512 selected ids when the questions cannot be predicted (the ids of the
rows on screen against hashed ids), by 5 to 20 ns a call at 8 to 128 ids, which is why the model scans up to 1,024 ids and
searches above; that a
model gives back the room of a large selection (3.2 MB after Ctrl+A over 200,000 ids and `Clear`, 0 now); and that
`PreserveOrdered` over a long list with a modest selection needs a table of bits to stay under a hash set's cost.

[Retained independent measurements](../Measurements/README.md) include raw rounds and comparison receipts with a
scenario explanation. They measure the library's synthetic workload; AV adoption receipts live in RedXe.
The `dxui-complex-ui-v2` scene is a new fixture, so its baseline/repeat pair demonstrates the measurement procedure
on unchanged library code, not an implementation speedup. Never compare it to `complex-ui-v1` as if the workload
were identical. Presentation, hardware-GPU, input latency and long-duration acceptance require additional evidence.

## ARM64 evidence

On the current development computer, Windows and the PowerShell process both report **X64**. Local ARM64 validation
uses the installed cross-compiler:

```powershell
.\build.ps1 -Platform ARM64 -Configuration Debug
.\build.ps1 -Platform ARM64 -Configuration Release
```

These commands compile/link; they do not execute ARM64 code. `test.ps1 -Platform ARM64` rejects an x64 host.
`performance.ps1` requires target/native architecture to match, including rejecting x64 emulation as native evidence.
Native ARM64 execution uses `windows-11-vs2026-arm`. The shared main qualification runs Release on both
architectures; Debug/ASan and other extended profiles are selected through the manual
[qualification workflow](../.github/workflows/qualify.yml), under the [CI contract](../Specs/Build/Build_UnifiedCI.md).
That label identifies [GitHub's native ARM64 runner](https://docs.github.com/en/actions/reference/runners/github-hosted-runners).
Only an actual successful job and its receipts establish a runtime pass; configuration and cross-builds do not.
The [historical qualification record](../Specs/Plans/Done/ConsumerUiQualification_2026-10-11.md) retains PR #77's failed
post-merge `main` run separately from the green PR #78 candidate and its successful fresh merged-`main` six-profile
run. The latter closes hosted ARM64 Menu and NativeTextInput foreground functional execution at that identity;
opt-in menu resource fixtures, separately agreed manual focus work and physical-input gates remain open.
The [current delivery plan](../Specs/Plans/WIP/RemainingWork_2026-11-04.md) requires x64 Debug/Release/ASan
runtime and ARM64 compilation only. Its cross-builds do not add ARM64 runtime acceptance or alter the normal
two-architecture Release gate.
The [13 October merged-main qualification packet](../Measurements/Performance/2026-10-13-main-qualification/README.md)
records exact `e0260dde` six-profile CI results and all six approved local x64 opt-in resource passes.
Its twelve-report profiling pilot retains a large same-source Default timing excursion. The main-push
paired job was skipped and the trusted policy remains unqualified; ARM64 opt-in resources and physical-input
gates remain open.

The [grid candidate's native receipts](../Measurements/GridTextOverflow/2026-09-21/native-ci/README.md)
cover all six x64/ARM64 profiles, preserve an intermittent accessibility setup failure
and identify ARM64 Menu desktop-capability skips. These functional receipts do not
close the candidate's separately measured resource regression. A
[hosted paired benchmark](../Measurements/GridTextOverflow/2026-09-27/paired-hosted/README.md) of the
merged grid stays within the accepted V11 memory envelope.

## Incremental-versus-fresh oracle

A change that retains more between frames (a layout cache, a retained drawing, a partial frame, skipped paint) proves its
pixels with the incremental-versus-fresh oracle: two identical scenes run a seeded mutation script, and after every step
the second drops every retained cache (`DebugDropRetainedStateForTest()` on `ControlHost` or `EmbeddedHost`) before it
draws. Pixels (exact BGRA on WARP), control bounds and the UI Automation tree must match. Run it natively with
`./test.ps1 -Configuration Debug -Platform x64 -Suites Rendering -Tests TestNativeIncrementalParityLayout` (or
`...Interaction`, `...Rich`, `...RichObjects`); the embedded scripts run in the Embedded suite and alone with
`DxUi.EmbeddedTests.exe --test-incremental-parity`. `richObjects` edits around and inside every prepared rich object
kind and completes the same decoded pictures in both scenes, so it proves objects carried across edits (W2.3) against a
fresh preparation of every object. A failure prints the script, seed, step, pixel and control; set
`DXUI_PARITY_SEED` to that seed to replay it alone. A new cache adds its row to `src/Controls/DxUi.RetainedCaches.cpp`
(an entries count and a drop) or an exemption with its reason; a new script is one build and one step function beside
the others in `Tests/Support/Support.Tests.IncrementalParity.h`. Native frames are read from the back buffer of a full
frame, so native partial frames wait for the presented-image reader; see the
[validation contract](../Specs/Testing/Testing_Validation.md#incremental-versus-fresh-oracle).

## Other checks and formatting

Run `validate.ps1` and `format.ps1 -Check`. `validate.ps1` is the one validation entry point: it runs
`validate-skills.ps1`, `validate-specs.ps1`, `validate-dependencies.ps1`, `validate-test-port.ps1`,
`validate-build-matrix.ps1` and `Tools/tests/Invoke-ToolingTests.ps1`, each in its own process, reports every failure
before it fails, and is what CI's validation job runs (each validator also runs alone, and `test.ps1` runs the tooling
tests beside its native suites). No validator scan enters a nested git checkout, such as an agent's worktree under
`.claude/worktrees`, so a half-edited copy cannot fail this tree. The comparator behind
`performance.ps1` is `Tools/Compare-Performance.ps1`; its tests reproduce every stored paired comparison under
Measurements exactly. Follow `Test-Changes.ps1 -Explain` and the affected default while editing; `-Mode PrePush`
accounts for full local and actual PR coverage without duplicating identical evidence. Code changes require x64
Debug, Release and ASan Debug execution and ARM64 builds in all three configurations; native ARM64 runtime must
also pass. To iterate on one control test instead of its whole suite, run
`./test.ps1 -Configuration Debug -Platform x64 -SkipBuild -Suites Menu -Tests TestDescribedMenuReleasesItsMemoryWhenItCloses`
(or `DxUi.ControlTests.exe --suite=Menu --test=<Name>[,<Name>]`): only the named tests run, an unknown name fails the run,
and the receipt is a separate `*.filtered.json` file. It supports development; a change is validated by the whole suites.
A test that never returns must not hold a CI job: the runner gives every control test (and every fixture suite without named
tests) a deadline, 300 s by default, and a test that outlives it ends the run with `TIMEOUT: <TestName> after <N> s` and exit
code 124. `DxUi.ControlTests.exe --test-timeout=<seconds>` (`test.ps1 -TestTimeout <seconds>`) changes it and 0 turns it off,
which debugging a test needs; every run prints its deadline on a `[WATCHDOG]` line and every `[DONE]` marker carries the
test's duration. `test.ps1` prints a failing suite's exit code, its `TIMEOUT:` line and the last lines of its log.

More than twenty control tests need the person's real desktop (focus, the foreground, the pointer), and a run that cannot get
it records a capability skip for each. They live in the `Menu` suite (the described-menu group of them also runs, and skips, in the
nonactivating `NewControls` lane) and in `NativeTextInput`, which `DxUi.ControlTests.exe`
therefore never runs with `--no-activate`. Ordinary affected and Full runs leave these focus-taking suites out.
To run them deliberately, use `./test.ps1 -Interactive -Configuration Debug -Platform x64` (add
`-SkipBuild` after a build; `-Suites MenuResources` or `MenuResourceScaling` adds the menu resource fixtures, and `-Tests` and
`-TestTimeout` work as usual). It runs only the interactive suites, after the checks and the benchmark of every run, under the
interactive desktop lease: it refuses before building anything in a CI job or a process without a desktop, checks the session
(a locked screen, a disconnected session and a screen saver also refuse), and then asks. The dialog says what will happen and for
about how long, its default button is Cancel and it cancels itself after two minutes with no answer, so nothing is taken
unless someone chooses Start. While the suites run a banner at the top of the screen says to keep hands off the keyboard and
mouse, and when they end, fail, hit the watchdog (exit code 124) or are stopped with Ctrl+C, the foreground window, its keyboard
focus and the pointer position are put back and the result is printed (`Restoration: foreground=... focus=... cursor=...`). A
suite that records a skip fails the run, since the run exists to execute what other runs skip. Logs and receipts carry the suffix
`.interactive`. Expect about a minute and a half of checks, then about a minute and a half with the desktop taken in x64 Debug
(a little more in ASan Debug), and run it only when the person at the desktop has agreed to the time. The
[validation contract](../Specs/Testing/Testing_Validation.md) has the details.
The human summary follows the recorded foreground/focus/pointer statuses. Missing or failed restoration never means
an unchanged desktop just because `runMovedSomething` is false. Saved/exit pointer positions do not identify which action moved it.
After the person explicitly approves automatic start and the test time, add
`-InteractiveAutoStart` to `-Interactive`. The visible dialog starts after a 30-second countdown if nobody clicks;
Cancel, Esc, closing the dialog and Ctrl+C stop it. This mode keeps desktop checks and verified restoration and
records `autostarted` separately from a clicked Start, with the actual native policy/countdown checked against the request.

The [approved automatic-start validation](../Measurements/Performance/2026-10-10-profiling/validation/auto-start/README.md)
retains six builds and 69 complete native suite passes, including all four foreground suites in each x64 profile
with zero skips and verified restoration. Its Default before/candidate comparison flags about 14% lower clean
and dirty FPS. Two fixed same-binary controls retain their variability; performance acceptance remains open.

`performance-forms.ps1 -Configuration Release -Platform x64 -Blocks 12 -Seed 20261010` measures a synthetic
eight-field manual/form pair within one candidate. Before timing it requires matching leaf state, UIA metadata,
geometry and populated pixels in five states across standard LTR/above and compact RTL/beside profiles. The
report includes layout/preparation, completed frames, allocation counters, memory and hide/recovery/retirement
observations, with exact native bytes retained beside the stamped receipt. `-SkipBuild` requires a matching v2
attestation. These diagnostics cover their declared form profiles and do not qualify consumer performance, the
paired policy, every 256-field layout or the separate narrow-unit/minimum/convergence correctness cases.
Compare the common `layoutAndPrepareMs` and `completedFrameMs` scopes. `prepareMs` begins at the embedded
preparation call: manual arrangement has already run, while Form arrangement occurs inside that call. It is a
variant-dependent subinterval rather than an equivalent manual/form comparison. Width/validation phase setters
are included in the common intervals and their allocation/cycle counts, before the `prepareMs` subinterval starts.
The [10 October layout evidence](../Measurements/Layout/2026-10-10/README.md) retains all twelve blocks,
three Grid retention/heap diagnostics, the six build logs and 57 passing noninteractive suite/log pairs.
It records the form's bounded additional residency, the original failures and their retests, and the focus
confirmations that timed out. These descriptive results leave policy calibration and consumer qualification open.

For clear/readback attribution, use the separate Default-only
`performance-profile.ps1 -BoundaryTimers Off|On -SkipBuild` diagnostic after an
attested build. It records forward/reverse full, clear-only, composite-only and
readback-only controls, absolute QPC edges and main/process counters. Declare a
finite fresh-process schedule and retain all sidecars, failures and outliers.
Interior timers can alter readiness; omitted-command controls change backend
dependencies and cannot be subtracted into GPU durations. Scheduler attribution
requires an actual aligned trace. This adds no acceptance metric or verdict.

For the distinct-grid scenario or frame-aligned owner-thread CPU counters, explicitly select v3:

```powershell
./performance-profile.ps1 -SkipBuild -BoundaryTimers On -BoundaryScenario MultilineGridDistinct -BoundaryPhase Dirty
```

`BoundaryScenario` also accepts `Default` and `MultilineGrid`; `BoundaryPhase` defaults to `Clean`. V3 keeps 200
warm frames and the same forward/reverse command controls; each dirty window repeats model updates 200–239.
It records an Update-end edge, absolute frame/segment QPC boundaries and cumulative owner-thread CPU/cycle
readings surrounding each frame. Separate QPC query brackets expose probe cost. CPU intervals include probe
overhead, coarse CPU deltas may be zero, and cycles are not elapsed time. Timers Off keeps CPU probes but clears
interior edges, so it does not isolate CPU-query observer effects. Compare all intervals on the same ranked
frame; independent segment percentiles do not attribute a frame tail. The scene, fixed extra warmup and CPU
probes make these diagnostic observations separate from canonical acceptance. Retain all native bytes and
sidecars, and declare the complete serial fresh-process schedule before running it.

The [source-bound diagnostic collection and qualification](../Measurements/ControlDiagnostics_2026-10-28/README.md)
retains all 34 processes and the local six-profile/three-runtime evidence. It observes blocking readback dominating
Default-WARP clean composite tails and higher composite costs with CallingThread WARP. It does not establish
GPU duration, a quiet host, stable canonical controls or performance acceptance. Pure Prepare starts at
`updateEndQpc` in both phases; the preceding Clean interval is marker/no-op work.

Hosted paired artifacts also retain the original measured native outputs and
attestations. `Tools/Watch-BenchmarkHost.ps1` records continuous cumulative host
CPU and process CPU/memory observations before the study starts through its end.
Inspect gaps, observer collection cost and inaccessible processes; this is not
a scheduler trace or a dedicated-host claim. Download artifacts before their
14-day expiry. Compiler/SDK hashes do not by themselves retain those original
bytes. The [shared policy-review proposal](../Specs/Plans/Done/ConsumerUiQualification_2026-10-11.md#pr-89-calibration-contribution-and-policy-review-proposal-20-october-2026)
keeps that closure limit and independent approval explicit.

Use `gallery.ps1 -PublishDocs` after visual/control changes and review every generated sheet. Native x64 Release
qualification retains the gallery as an internal artifact. Include locally generated documentation in an ordinary
pull request; DxUi has no hosted SDK or gallery publication workflow. Full IME, touch and screen-reader adoption
checks remain explicit manual gates.

[Formatting CI](../.github/workflows/format.yml) checks each PR and uploads a patch when formatting drifts. The explicit
Commit PR formatting action verifies the open same-repository PR head, pushes only selected formatting changes by
ordinary fast-forward, and explicitly requests fresh compiler-free CI, CodeQL and dependency-review checks.
