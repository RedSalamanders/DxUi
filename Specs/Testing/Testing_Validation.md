# Validation and evidence

Local build, native and tooling identities also bind the actual ignored `.ci-engine`
through the shared `Get-CiPinnedEngineInputsIdentity`. The generated checkout must be
ordinary, independent, clean and at `.ci/project.json`'s exact pin before evidence
reuse. Fresh raw engine bytes participate; generated engine `.build` output does not.
This input is separate from product iteration maps, grants no qualification or CI
delegation, and preserves the current local and main gates.

Status: normative intended contract

Direct OLE adapter fixtures run in a dedicated COM worker with an owned neutral thread keyboard state.
Save and restore that worker's complete key bytes; do not inherit Alt from thread creation or change
physical input, another thread, activation or product modifier rules. Explicit modifier-refusal controls
still exercise the actual adapter (including Alt rejecting a same-editor move). No foreground lease is
needed for these direct, windowless calls.
Last reviewed: 2026-10-25

## Paired engine input integrity

Cold historical engine preparation must work from a shallow common-reader
checkout. If its clone lacks the side's exact declared commit, fetch only that
commit from the declared canonical engine repository, then verify and detach at
the original pin. Never advance the side, change the common reader or repair an
existing wrong-pin/dirty/foreign engine. The shallow-history acquisition control
requires access to that exact public GitHub commit; no compiler or benchmark runs.

The paired harness uses the build contract's explicit current reader with each
historical side's own exact actual engine. Both independent clean checkouts and
fresh raw bytes are inputs; equal-size/backdated edits hidden by Git index flags
must change identity or refuse. Frozen study context is reverified before/after
builds and each measurement, including existing-build and preflight paths. Reader
and actual engine identities are retained per side. Generated engine output is
excluded; product iteration maps remain unchanged. No diagnostic reader receipt
can satisfy the default qualification reader's different key.

Cold fixtures cover original pin preservation, exact existing reuse, refusal without
reset of wrong-pin inputs, raw hidden-reader mutation, default/diagnostic separation
and pre-CI sources without an engine. Measurement relevance includes the engine
manifest and generated engine implementation closure. Preserve native paired-study,
SDK, architecture, sanitizer and product gates separately.

## Independent format oracles

Native object admission tests distinguish actual geometry capacity from an
independently unsupported formula in one document. They assert exact diagnostic
kinds and source owners, healthy neighboring semantics, unchanged source/history,
idle attempt counts and supported retries. A native unsupported-operation fixture
also retains that cause across an unrelated source shift. Typed fallback admission
rejects invalid reasons atomically and includes cause changes in publication
identity; held publications remain immutable. Retain source-bound counterexamples
and ordinary native/ASan qualification separately from performance acceptance.

Route-crossing coverage uses signed triangle areas for arbitrary line segments rather than copying the router's
orthogonal coordinate-range comparisons. Independently placed orthogonal/oblique crossings, endpoint contact,
collinear overlap, zero-length legs and disjoint segments qualify the oracle before it checks routed graph
geometry. Preserve the hand-counted source/candidate expectations and exercise every retained route vertex.

CF_HTML coverage compares encoder output against hand-counted UTF-8 wire bytes, including distinct HTML and
fragment offsets and both fragment comments. Decoder coverage includes an immutable upstream producer vector
with SourceURL and separate context/fragment ranges; do not generate every decoder input with the SDK encoder.
Supplement it with multibyte/supplementary scalar boundaries and unchanged-output refusals. The private clipboard
transport checks the requested allocation length, the actual published HGLOBAL bytes and its terminal NUL;
native allocator rounding does not require GlobalSize to equal the requested byte count. These fixtures do not
read or write the desktop clipboard and do not establish physical clipboard interoperability.

Every truncated OpenType MATH prefix owns an exact-size heap allocation. Passing a shorter span over a larger
live array cannot establish ASan over-read coverage. Retain the prefix lengths and original bytes, run the cases
under actual ASan, and verify each nonempty allocation's last byte is addressable while its one-past address
is poisoned through the public ASan query API. The query must never dereference that address. Retain the
larger-array control to show why its shorter span cannot expose the boundary. Keep that oracle-quality proof
separate from product-defect and performance acceptance.

The deterministic adversarial rich-text corpus runs 64 cases per domain with independent MT19937 seeds
`0x4D443031` (Markdown), `0x464C3031` (diagrams) and `0x4D543031` (math). Logs retain each candidate's exact
UTF-16 units before execution. Cooperative parsers exercise zero budgets, actual pending-work cancellation,
immutable old publications and event allowances of 1, 7 and 113 with a 131,072-event termination ceiling.
Check lossless Markdown partitions/forest integrity, typed all-or-nothing refusals, public math AST bounds,
authored diagram endpoints and successful layout invariants. Require actual admitted and declined paths;
deterministic structural checks do not establish semantic equivalence to a reference renderer or performance acceptance.

## Incremental-versus-fresh oracle

Retention, regions and culling can leave stale pixels that no counter sees, so every change that adds or extends a
retained cache, a partial frame or a skipped paint MUST pass the incremental-versus-fresh oracle
(`Tests/Support/Support.Tests.IncrementalParity.h`; native suite `Rendering`, `Controls.Tests.IncrementalParity.cpp`;
embedded `Embedded.Tests.IncrementalParity.h`). Two identical scenes run one seeded mutation script. After every step
the incremental scene draws with what it retained; the fresh scene first calls `DebugDropRetainedStateForTest()` (on
`ControlHost` and `EmbeddedHost`), every registered cache MUST then report 0 entries, and it draws from scratch. Its
build, steps and captures also run with the private fresh-preparation seam (`SetFreshPreparationForTest`), under which
preparation never reuses a previous publication's values (the semantic builder's unchanged blocks), and with paint regions
and culling off (`SetPaintRegionsEnabledForTest(false)`), so a cull that is wrong even in a whole frame differs. The
two frames MUST agree exactly in premultiplied BGRA on WARP, in the bounds, visibility, enabled, focus and hover state of
every control, and in the UI Automation tree (control type, name, automation id, state, value, toggle, expand, selection,
range value, help text and bounding rectangle per element). A failure names the script, seed, step, first differing
pixel and the deepest control under it, and how to replay that seed alone (`DXUI_PARITY_SEED`; natively
`--suite=Rendering --test=<name>`, embedded `--test-incremental-parity`). Seeds are checked in beside each script.
Scripts cover text, bounds, visibility, hover, focus, press, captured drags, typing, keys, wheel scrolling, theme, DPI 96,
144 and 192, left-to-right and right-to-left flow, density, the `ComboBox` popup, the frozen animation clock (caret,
tooltip delay), detaching a hovered control and rich-document edits. A per-pixel channel tolerance is allowed only where an
item's gate declares one.

Every retained cache registers with the drop hook as one row of `src/Controls/DxUi.RetainedCaches.cpp`: a name, an
entries count and a drop from the same row, or an exemption with its reason. A test populates every row its scenes
exercise and requires 0 entries after the drop; `Tools/tests/Test-RetainedCacheRegistry.ps1` refuses an underscore member
whose name contains `cache` or `cached` that the registry does not name, so a retained cache SHOULD carry such a name.
Time is the host's frozen animation clock (`DebugSetAnimationClockForTest` natively, `AdvanceAnimation` embedded). Oracle
scenes pin `OverlayMaterial::Solid` by default (`ParityTheme`); since W5.12 a blurred in-window popup blurs the view's own
surface, which both scenes share; the `combo-popup-acrylic` script (the `ComboBox` list under `Acrylic` over content that
changes behind it) runs in both hosts. Other effects run at the library's own optimization mode in both scenes. The negative control injects a stale `Label` layout
through a private test seam (`src/Support/RetainedCaches.Tests.Hooks.h`, declared in no public header) and MUST yield a
nonzero BGRA difference at that label.

A step ends with its input complete: the native scene dispatches the `WM_MOUSELEAVE` that Windows posts after a
synthesized move (the host tracks the leave, and the real cursor is never over the off-screen window) before the step
returns, so a capture's time-bounded pump never decides whether a scene still shows a hover.

The embedded oracle reads the view's surface texture (`EmbeddedHost::DebugReadSurfaceForTest`). The native oracle reads the
back buffer of a full frame (`DebugCaptureBitmap`), which equals the presented frame only while every native frame is full.
A partial native frame leaves older pixels outside its dirty rectangle in the back buffer until `Present1`, so partial-frame
scripts MUST read the presented image of the presented-frame truth test (`W0.6`) through the reader seam in
`Controls.Tests.IncrementalParity.cpp`; until it exists, the oracle does not qualify native partial frames.

### Frame verifier

Plan item `W4.10`. The oracle checks the scripts written for it; the frame verifier makes every embedded test the oracle of
paint regions and culling. While a test program turns it on (`SetPaintRegionVerificationForTest`, private, in
`src/Support/RetainedCaches.Tests.Hooks.h`), every `EmbeddedHost::Prepare` that painted a region, culled a child or skipped a
viewport clip paints the same scene again at the same time, whole and with regions and culling off, into a scratch surface it
creates and releases on the spot, and compares the two frames exactly in premultiplied BGRA. The reference paint changes
nothing a test reads, with one exception: the work counters, the host's brush, format and text layout caches and their ages,
the paint observer, ink escape, the paint region and the program's allocation counts (through `verificationScopeObserver`) are
as the frame left them, and the invalidations, schedule requests and whole-frame requirements a `Paint` raises while it runs
are dropped and counted (`GetReferencePaintDropsForTest`, `GetReferencePaintDroppedWholeFramesForTest`); the exception is a
`Paint` with a side effect on its own control's state, which runs again in a verified frame. A difference fails the running test at once with the count and bounding box of the differing pixels,
the region's rectangles and the first pixel (`Tests/Support/Support.Tests.FrameVerifier.h`). It is on in every suite of
the Debug and ASan Debug test programs (`DxUi.EmbeddedTests.exe`, and per suite in `DxUi.ControlTests.exe`), which
report `[W4.10-VERIFY] <program or suite>: verified N, mismatches M`; `DXUI_FRAME_VERIFY=report` logs every difference and
runs on, `DXUI_FRAME_VERIFY=0` turns it off. Release builds the hook dormant, and outside a test program the embedded host
owns nothing more. On the same switch, every native frame that paints and presents a region (plan item `W4.9`) is checked
after it drew and before it presents: the back buffer is read before the frame draws and after, the scene is painted whole with
regions and culling off into a scratch texture of the back buffer's format, and inside the region's rectangles the back buffer
must equal that reference while outside them it must equal what it held before (the clip is exact; nothing there was touched).
Outside the rectangles it also predicts the image the frame will present from the swap chain's buffer history (the previous
presented image where the previous present updated, the back buffer as the frame found it elsewhere) and requires it to equal
the reference: a pixel that does not is reported as stale, with the control under it, because something changed what it shows
without an invalidation ([the duty to invalidate](../Rendering/Rendering_Win32Host.md#partial-present)). The report comes in the
first region frame presented after the change while the verifier knows the presented image; a whole frame repaints it and
nothing is reported. To know the previous presented image the verifier reads the back buffer of every whole frame while it is
on, and it starts again after any present that did not return `S_OK`, a frame it did not read or a chain made again: until then
a region frame is checked inside only, and a change followed only by such frames is not seen. Content that draws from the
animation clock is not stale between its own frames: a control whose `Paint` reads the clock in the reference paint while it
holds a request on its host's frame schedule has its own extent recorded as time-dependent for that frame, and a difference of
the outside check there is skipped and counted, never reported, so a missed invalidation inside the extent of animating content
is not seen (`TestPartialPresentVerifierSkipsContentAnimatingFromTheClock`: a `Grid` busy spinner, an indeterminate
`ProgressBar` and a `Slider` value animation report nothing over 24 region frames elsewhere, and a cell changed without an
invalidation in the same frame is still reported). A difference goes to the same observer and the same totals, and fails the
running test like the inside check (`TestPartialPresentVerifierReportsAVisibleChangeWithoutAnInvalidation` is its negative
control). Both verifiers check a frame that differs once more: the frame is painted again as it was (its rectangles, regions
and culling on, asking nothing of the run, as the reference paint) into a scratch copy of the frame, never into what the host
presents, so a verifier never changes what a frame presents (`TestPartialPresentVerifierLeavesThePresentedImageAsWithoutIt`, a
control whose paint shows its previous value, on both hosts), and compared with a new reference. A difference that survives is
a mismatch. A difference gone after the repaint is a failure too, with a report of its own that names its two known causes, a
`Paint` that changes what the next paint draws and a font face and size first used moments before, counted apart
(`GetPaintRegionTransientsForTest`); both test programs print the count per suite (the Embedded program for the whole program)
in their `[W4.9-VERIFY]` line, with the window region frames, the share in which the outside check ran, the frames and pixels
skipped as time-dependent and what reference paints dropped, and fail on a count above zero
(`TestPartialPresentVerifierFailsADifferenceGoneAfterOneRepaint` is its negative control). The font cause was first an
observation: on 30 November 2026 one `TestRichTableMeasurementsAreNeverStale` run under ASan drew some faces
(Arial among them) differently for 0.35 to 0.6 s after a face and size was first used on the machine (plan item `W7.5`), and an
attempt to provoke it with Palatino Linotype at a size chosen afresh for each run never did in its runs. It has since
been reproduced outside the library, with Direct2D and DirectWrite alone, on WARP and on hardware (23 December 2026): of 90
faces at one size, 10 changed once, 93 to 687 ms after their first drawing, in 7 to 160 pixels of a few characters, by at most
40 levels a channel; the same face and size in a new process did not change again, and a new size of the same face did. It can
return later: after many unused sizes of another face were drawn, a sheet that had settled was drawn in the first form again,
which is read as the font cache having dropped the face. It also has a lasting form, which a repaint does not remove: an
earlier frame painted the text in the first form, a region frame that does not repaint that text leaves it there, and the
whole reference draws the settled form, so the outside check reports stale pixels with no control at fault. That failure was
seen in two whole runs of the `Rendering` suite and never made to happen on demand; its two forms were, in two whole paints of
one gallery sheet that differ in exactly its 20 pixels. Such a report is recognised by its pixels: the edges of glyphs, a few
levels a channel, the same pixels at every occurrence. A test that draws a face in verified frames soon after its first use
paints it once first. The gallery's tests do so for their whole sheet: before a verified capture, at each scale, they paint the
sheet with nothing verified, each time on a device stack of its own, until two captures in a row are equal (five at most), and
print how many it took and where two differed; the verified capture alone judges. In two whole Debug runs of the suite with
this in place the first two paints at 144 DPI differed in the same 20 pixels, the third equalled the second, and the verified
capture passed. While a frame is checked
 the host's animation clock holds at
the frame's first reading of it (between paced samples a native clock runs on at real time, and the reference paint comes
after the read-backs, so it would otherwise paint motion at a later time). The reference is kept per window (`GetLastWindowFrameReferenceForTest`)
for the second check, which a test makes after the present with the presented-image capture: the image the compositor shows
equals the reference. The first check costs three full-window read-backs and one whole paint per region frame; the second one
`PrintWindow` per checked present and runs only in the `W4.9` tests (`Controls.Tests.PartialPresent.cpp`). The outside check
adds one read-back of every whole frame presented while the verifier is on. Measured on 30 November 2026 with the outside
check (x64 Debug, a shared, busy machine, so a rough figure; the `W4.9` receipt): over the Rendering, Control, NewControls,
Tree, Grid, WindowHost and Animation suites 798 s with the verifier and 796 s with `DXUI_FRAME_VERIFY=0`; no suite doubles,
and the Control suite grows most, 72.5 s against 41.7 s, in tests that present many whole frames. Whole native frames
are checked by the incremental-versus-fresh oracle, whose fresh scene paints with culling off.

## Earlier review regression contracts

Retained R28 guards must exercise observable behavior rather than repair it from the fixture:

- Grow an actually scrolled Grid/Tree until all authored rows fit, then verify the first body hit/retained scroll.
- Keep an actual captured splitter preview while an unrelated editor returns pending preparation.
- Compare unequal authored RTL Subtle table-column widths; staying inside the viewport alone is insufficient.
  Also compare actual prepared source-text fragments when only columns mirror: retain the same resolved
  paragraph direction (for example, first-strong Latin in both hosts), then verify fragment count, dimensions
  and relative vertical positions. Default host-direction bidi changes and legitimate wrapping must not be
  mistaken for a column-width regression. Outer cell rectangles alone do not prove the text budget.
- Verify the attached host is invalidated by changed busy/sort and Tree selection setters.
- Send a printable native key to a focused read-only RichTextEditor and observe the application's actual fallback.
- Read UIA range rectangles immediately after ScrollIntoView, then prepare content without an explicit caller
  snapshot refresh or bridge Update. A fixture must not supply the provider's missing publication.
- Destroy the previous borrowed Grid model after a normal SetModel return, then use new-model geometry/input.

R28-44's former recoverable bad_alloc proposal is superseded by API 5. An unexpected selection-snapshot allocation
failure terminates through the host fatal protocol; it must never return to a caller that can retire an uninstalled
model. Keep the named fatal-child and ordinary borrowed-model lifetime evidence separate. Do not introduce a
catch-and-continue seam to reproduce the obsolete recovery contract. Preserve original source/artifact identities
and independent counterfactuals before claiming the earlier review is closed.

A private counterfactual changes only a declared production behavior in a frozen,
qualified checkout. Retain the original and changed source hashes, exact operand,
zero-warning build, executed image/PDB and the original failed assertion. A timeout
alone does not demonstrate the intended regression. Restore the exact original
source in all exit paths without overwriting independent edits, rebuild it and run
the ordinary native suite union. Keep these failures separate from the passing
baseline and restored-source results. A historical aggregate pass establishes only
its executed suite results; do not infer directed coverage for individual review IDs.

Native rich-text scrolling coverage MUST query the published visible source
interval after `ScrollIntoView`, before caller preparation, message pumping or
an explicit snapshot refresh. A bounding-rectangle query alone is insufficient:
it may read live editor geometry while the published visible interval is stale.
Keep a passing mutation that failed to recreate the old behavior as an actual
passing experiment; do not count it as negative regression evidence. When
independent publishers protect the same behavior, declare the complete mutation
and preserve every changed original source operand before running it.

## Native tooling path fixtures

The MSVC setup suite executes all fifteen cases through both direct and nested
PowerShell entrypoints. Its overlong-path case must refuse before download,
installer launch and GitHub output publication. Preserve the original failed
long-root aggregate and the independent fail-before/pass-after admission case.

Run-evidence tests preserve independent long Unicode payload/stream and hard-link
checks while staging classic C# resource compilation near the owned scratch root.
The native worker must execute at the actual tested profile path with bytes equal
to the staged image. A path-admission diagnostic is a refusal, not a skipped or
passing ownership test. Keep older unattributed failures separate from a newly
reproduced compiler resource-file failure; no retrospective cause assignment.

## Allocation and unexpected exception coverage

The [failure policy](../Core/Core_FailureHandling.md) separates explicit nonthrowing refusal from unexpected
C++ exceptions, including bad_alloc. API 5 implements this contract; the recorded x64 library qualification is
bound to `f6791b5070efd1fa8dc86601bc9422ae9a321d2e` and its [evidence](../../Measurements/FailurePolicy_2026-11-06/README.md).
Native ARM64 execution, performance-policy qualification and product adoption remain separate. Existing
throwing-allocation recovery sweeps and callback catch-and-continue passes are historical evidence only.

Recovery tests must inject null/native status at a real checked seam, assert the error and unchanged state,
and exercise only the retry permitted by that status contract. Nested construction, shared owners and Debug
STL proxies are part of the tested allocation closure; nothrow object storage alone does not cover constructors.
Unexpected exceptions and unreportable allocation failure require owned child probes asserting nonzero exit,
no continuation, bounded handling, valid dump and the original named failure frame/thread with matching symbols.
Also test missing/returning handlers, recursion, dump-write refusal and concurrent failures. Never trigger real
machine OOM or an interactive consumer crash. Reuse governed roots and the canonical child/evidence runner;
test-only fatal hooks must not leak into ordinary suites, benchmarks or unrelated processes.

These remain runtime acceptance requirements for future changes; the evidence record identifies the probes
executed for the qualified x64 library scope and their limits.
Native ARM64 and consumer-owned crash integration retain their independent execution/acceptance obligations.

For an image reported as `\Device\HarddiskVolumeN\...`, use the Win32 device namespace to open its local PE image.
Keep the same timestamp, size and checksum checks on the resulting file. [Windows path namespaces](https://learn.microsoft.com/en-us/windows/win32/fileio/naming-a-file#windows-namespaces)

Native ARM64 saved-context verification must use PAC-aware `StackWalk2` and its target-attribute callback.
The live-target PAC-mask sentinel is permitted only for the original native child from the verifier's own
machine, checked against the dump architecture and process id while retaining the original process handle.
Never guess a virtual-address mask, strip return-address bits manually, scan raw stack words for the expected
symbol, or replace unwinding with a nonzero-exit assertion. Resolve the newer DbgHelp entry point dynamically;
an unavailable verifier is a failed qualification with an explicit diagnostic, not a product OS-version change.
The exact module/PDB identity, original exception thread/context and named originating frame remain required.
Rejected walks retain their termination reason, initial context registers, observed
PC/SP/frame/return addresses and function-table lookup/miss counts. Native ARM64 also
records each inline-frame context, the last raw function-table entry and PAC-query count. These diagnostics do
not replace a successful named-origin unwind or permit address masking. Independent
negative controls reject the wrong thread/IP and an intentionally absent origin
using the same owned original dump after its actual origin has passed.
Prefer the standard unwind-table walk. If native ARM64 cannot reach the named
origin, a second bounded `StackWalk2` pass MAY use the documented
`SYM_STKWALK_FORCE_FRAMEPTR` mode from an untouched copy of the same saved context
and initial frame. Retain the rejected standard-pass diagnostics and identify the
successful mode. Both passes retain the 256-frame ceiling, original target/PAC
checks and exact named-origin/module/PDB predicates; neither stack scanning nor
manual return-address repair is allowed. Failure of both remains failed qualification.
For `STACKFRAME_EX`, progress includes its opaque `InlineFrameContext`: DbgHelp can
advance an inline frame without changing the physical PC/SP. A PC/SP-only guard
MUST NOT truncate that valid walk. Unchanged PC/SP and inline context still stop the
walk, and the independent 256-frame ceiling remains. This does not relax the saved
context, exact PDB or named-origin predicates.
See the [StackWalk2 contract](https://learn.microsoft.com/en-us/windows/win32/api/dbghelp/nf-dbghelp-stackwalk2)
and [target attributes](https://learn.microsoft.com/en-us/windows/win32/api/dbghelp/nc-dbghelp-pget_target_attribute_value64).

Canonical native evidence retains a profile's `FailureEvidence` even when a filter/watchdog preflight aborts
before the ordinary suite receipt. Preserve prior evidence separately at run start and current evidence on
completion, including failed completion, using verified same-volume directory renames. Current dumps retain
byte-verified copies of their actual linked test executables/PDBs; never pair older dumps with replacement
binaries. Stream images/PDBs directly into a compressed archive and verify every original member's length and
SHA-256; do not stage full uncompressed PDB copies before evidence completion. Profile names are an exact allowlist, parent/file reparse points are refused, and no independently
running native executable is terminated or replaced for collection.

Native text-store fatal callback probes retain the child's activation blocker and use a null-HWND host with
logical focus. They validate the cached target and edit through the real `RequestLock`/`SetText`/notification
path, then require the original callback frame in the fatal dump. An attached HWND requires actual native focus;
showing it without activation does not establish that precondition. Keep healthy attached-window reentry and
real TSF/focus scenarios in their separately approved foreground lease. Headless callback proof is not OS TSF
activation or foreground qualification.

## Build output and tooling process ownership

Build-output checks MUST inspect the exact platform/configuration image path. When a CIM process observation
has no executable path, use direct inspection of that PID. Ignore only a confirmed exit or a PID that no longer
exists; an inaccessible live or uncertain process remains a refusal and diagnostics include its PID. Hold and
dispose the direct process instance without terminating it. Another profile or worktree's known image cannot
block the current profile. Cover missing, live, exited, exit-during-query and denied cases, an actual owned
child's lifetime, and the actual build phase across profiles/workspaces. Earlier refusals lacking PID/creation
identity remain unclassified; a later counterexample does not establish their historical cause.

Tooling-roster timeout coverage uses an actual stalled child and a later successful script under the same
ten-second fixture deadline. It MUST observe the timeout diagnostic, require that only the stalled script
failed, and verify that an independently launched, test-owned process with the same executable name remains
alive. Cleanup terminates only that fixture-owned process. The production roster deadline remains unchanged;
a one-second process-startup race is not a deterministic timeout test.

## Script/color targets and diagnostic counts

Script/color admission coverage must use an actual capable WARP target, an actual WIC target with independently
observed interface support, controlled `E_NOINTERFACE`, and an absent target. WIC targets can expose newer
interfaces; the fixture must not infer legacy capability from the factory method's name. Check exact source,
native admission, colored raster pixels, capability-refused paragraph-local rejection and noncolor script
support. Count actual admission-query attempts across
multiple paragraphs, compatible reuse and a document without scripts. Cancellation and injected native failure
must preserve the previous publication; a later valid request must succeed. Supplied-device coverage measures
warm native drawing allocations separately from geometry preparation. These tests do not establish physical
device or paired-performance acceptance.

Diagnostic scenario summaries derive their counts from the actual iterable or shared execution bound. A
hardcoded summary must not drift from an expanded corpus or imply that an unexecuted case ran. Retained
historical output remains unchanged and is interpreted with its original source inventory and request traces.

## Existing scenario contracts

Native staged-TSF reconciliation tests count the current generation-tagged production dispatch separately from
the rest of the HWND queue. A general pump can also deliver an independent geometry change, whose layout
notification is valid and does not belong to the activation batch. Retain the exact one-text/one-layout assertion
for that reconciliation turn, verify its queued record cannot duplicate the notification, and test a following
queued geometry change separately. A whole-queue counterfactual must expose the old count-boundary error.
Diagnostics are bounded scalar records after each observed boundary; retain cookie/activation identity, counts,
geometry and focus state without publishing desktop identities. These tests do not qualify native ARM64, real IME,
physical input or performance acceptance.

Source-guide, code-language and code-line labels prepare their staged v0
projections through the canonical reference-taking layout access seam. An
internal by-value transfer must not invoke the aggregate's implicit noexcept
move: MSVC Debug container-proxy allocation can fail during that move and terminate before useful failure-site
diagnostics. Source-guide checked-refusal sweeps must exercise the actual nonthrowing seams and verify unchanged
published numbers/marks before permitted recovery. Unexpected thrown failure instead belongs to the isolated
fatal-context/dump oracle above; earlier throw-and-retry sweeps do not satisfy that oracle.

Implemented capabilities are listed in [capabilities.json](../../capabilities.json); requirements for pending
targets are acceptance contracts, not claims of current support.

The Embedded suite registers `TestInteractionLayoutWithoutPaint`: literal hit coordinates/model values and resource
counters independently qualify the optional caller-arranged interaction boundary, rapid gestures without paint,
capture cancellation/continuation, unavailable/full-failure transitions, cross-thread refusal and deferred text/UIA
geometry publication. It preserves every preceding assertion; consumer pin adoption requires actual host tests.

Every supported capability has executable evidence and a truthful status in `capabilities.json`.

Native EditorControls exercise the intrinsic-width words Quantity, Samples and Complete at 75–200
percent font size, including the 520-DIP reproduction at 90 percent. The editor tests compare the
selection and visible caret at a soft wrap and across paragraph and heading boundaries, then check Ctrl
deletion before and after preparation with exact Undo. The code-copy test uses an in-process clipboard
seam to verify refusal, the exact copied payload, the bounded host-clock transition, reduced motion and
stale-action retirement. Accessibility exercises the named Copy code control on native and embedded hosts.

Prepared diagram-label backgrounds have two independent native EditorControls regressions.
`TestNativeDiagramOmitsCodeBackdrop` checks a real diagram raster against a distinct inline-code brush
and uses ordinary inline code as the positive control. `TestNativeDiagramLabelBackdrops` compares actual raster pixels and contrast with independently derived
expectations across diagram families, group/note containment, custom themes and DPI. It also checks that
repeated paint creates no text layouts or semantic preparations. `TestNativeDiagramLabelBrushRetirement`
retains and poisons an old brush after bounded host-cache eviction and a source revision, then requires a
fresh brush and no poisoned pixels without changing the host generation. Keep its unchanged-library
counterfactual failure separately from the corrected pass. Consumer claims require the application's own
exact-pin hidden captures; SDK gallery pixels alone cannot establish consumer rendering.

Documentation gallery fixtures install synthetic tooltip content after queued window messages and cooperative
preparation have settled, then verify the exact visible tooltip text immediately before synchronous capture.
The owned-window leave interleaving must clear the preceding tooltip without activating or moving the desktop.
This verifies fixture ordering; it does not attribute an earlier untraced capture or qualify physical hover input.

M3 Markdown analysis checks every original expected HTML vector: 652 CommonMark
0.31.2 and 672 GFM 0.29-gfm examples, without exclusions. Preserve each GFM
example's declared extension flags; execute its two `disabled` task examples
with task recognition instead of skipping them. The independent test serializer
uses the owned AST and original expected outputs. Nine GFM printed expectations
collapse directly nested redundant strong tags; record this HTML convention
without discarding the source wrappers or changing the original expected data.
Core tests validate a dense, bounded, acyclic inline forest, Unicode/version
boundaries, cancellation, extension request identity and iterative deep nesting.
Both retained hosts run the directed grammar fixtures and reference edit/history
tests. Expanded fault probes must inject every observed admission/inline/extension
allocation, including MSVC Debug proxies. Qualification still requires the normal
native/build/tooling matrix; a focused diagnostic is not full qualification.

The Mermaid parser corpus executes all 342 original fences in the pinned 11.4.1
collection, retaining document and one-based fence identity and the entire body
(including local YAML). It checks finite cooperative completion, exact source,
bounded model endpoints and diagnostic ranges, and absence of partial graphs on
decline. It reports observed outcome counts without promoting those observations
to independent conformance expectations. The separately reviewed 105 flowchart
and 20 family vectors continue to assert their independent semantic outcomes.

The Timeline fixtures exercise ordered, repeated and nonchronological periods,
continuation events, section boundaries, Unicode breaks and exact admission
limits. Native and embedded preparation count DirectWrite layouts and verify
card containment, section spans, painted labels, the axis and event stems.
A malformed fence retains its source beside a valid Timeline. Refused direct
models preserve the published drawing and excessive geometry publishes no cards.

The Copy, Move and operation-state diagrams keep crossing, bend and size budgets with installed
fonts, and require captions, frames and parallel strokes to stay apart. Subgraph, repeated-loop and
over-64-item graphs run in all four directions. The corridor router's own oracles select it
explicitly, because the layered solver would otherwise rearrange those graphs.

The measured F01–F04 flowchart regression checks the authored topology and published native geometry.
In F01, the save-declined return uses its own right-side ports, and the retry return is straight.
Require each return to preserve its label and upward arrow, take the direct Manhattan length between
its selected ports, and avoid crossing or sharing segments with other paths.
In horizontal F02, require at most three proper crossings, a straight entry, a shorter leftward retry, unchanged attachment
and arrow direction, and label rectangles clear of foreign connector segments. Compare every
vertex across small and large work budgets. F03 must have no proper crossings. Its
single and nested enclosures must each preserve the bounds and remain free of crossings.
F04 checks its straight central dependency and zero crossings. Remeasure F01–F04 in TB, BT, LR
and RL. Require zero proper crossings except in F02, which allows three in LR and RL and four in TB
and BT. Forbid shared tracks. Require at least 8 DIPs between parallel strokes that run together for
more than 16 DIPs. Check marker ownership after reordering equal-caption transitions.
The exact dense-join sample
keeps four links and its single proper crossing. Its two outer links run straight with their
arrowheads at the corresponding ports.

For S01, S02 and C01, test both the authored and reflected directions with measured labels.
Require at most 1, 0 and 0 proper intersections and 45, 20 and 22 orthogonal turns respectively.
In both S01 directions leave 20 DIPs between the cancellation bridge, its turns, the arrow and the feed caption.
Count crossings before paint. Reject coincident ports, shared runs, short jogs and unrelated
strokes through captions. In S02 check the straight entry, shutdown from the probe, exit and
final approach under the quiet-interval caption. Inspect the actual Direct2D pixels at the S01
crossing, including the upper arc, open center, short interruption and four continuing strokes.

The math corpus executes all 1,135 rows of the pinned KaTeX 0.16.11 support
table. It uses each row's original rendered math sample when present (995 rows)
and otherwise its unescaped command label (140 rows, explicitly marked as
command-only and potentially missing arguments). These are exhaustive safety
probes for bounded parsing, diagnostic-only rejection and finite preparation of
admitted expressions. Observed counts are reported, never used as independent
support expectations. Directed syntax, atom, SDK metric and raster oracles remain
the evidence for the bounded native profile's actual semantics.

Intrinsic measurement, opt-in Flex and reusable forms run in the nonactivating Controls suite. The form fixtures
cover localized labels at multiple DPI/density/flow/column/placement/width combinations; finite bounds and overflow;
unsupported and growing custom minima; shared text budgets and cache invalidation; exact fractional geometry;
destructive, reentrant and detached callbacks; replacement editors during detach; embedded composition, selection
and focus; and nonactivating native preparation. Accessibility additionally verifies both native and embedded
form property providers and real client-thread property notifications, including weak label lifetime and teardown.
Embedded form tests that read text snapshots after root installation or reflow MUST finish owner-driven preparation
before asserting text geometry. A single successful HRESULT is insufficient because `Prepare` can return `S_FALSE`
while cooperative content work remains pending. Use `PrepareEmbeddedContentForTests` or an equivalent bounded owner
turn loop; do not retry only the text read or assume the first `Prepare` always yields.

An existing manually positioned container must preserve its explicit geometry when these opt-in APIs are added.

Real UIA event checks MUST fail when their bounded quiet wait expires; silently continuing loses the boundary
between actions. A 500 ms quiet interval records observed silence, not a guarantee that no delayed notification
can arrive later. Diagnostic callback times/sequence numbers MUST remain outside semantic event equality and
deduplication. The Grid unchanged-selection regression records both provider emission attempts and client arrivals,
retains the original empty-event assertion, and freezes failure snapshots before diagnostic tree queries pump more
messages. A passing rerun alone does not attribute or erase an earlier intermittent failure.

The embedded Tree badge regression deliberately holds property delivery across several publications to test
per-item coalescing and removed-ID pruning. First deliver both distinct rows' first statuses within the ordinary
3-second notification deadline and finish the bounded quiet wait. Then hold one unrelated row's active event at
the delivery gate before queuing both tested rows' middle/final statuses and removing the unrelated row. Individual
rows enqueue separately: the worker can extract the first row before the next enqueue, so a gate must not assume
one publication's row events form an atomic batch. Assert held silence from a separate event mark. After releasing
the gate, both coalesced final notifications use the existing 20-second UIA client request allowance. Log elapsed
time on slow arrival or timeout; retain exact first/final counts, superseded-value and stale-ID assertions, the
replacement getter and the runner watchdog. The unrelated event extracted before the gate is outside pending-queue
pruning and has no delivery assertion. The preceding ordinary status-only wait also retains its 3-second deadline.
These fixture boundaries change no product notification SLA, focus-event deadline or performance acceptance rule.
Preserve earlier failed runs, including a longer timeout that cannot repair the batch-ordering assumption.

The native IME undo-grouping fixture MUST restore its initial text and undo history after successful attempt
admission and before `SetFocusControl`. A direct edit can survive foreground loss; focusing the same editor does
not initialize it again. Each admitted attempt clears the field with `SetText(L"")` before creating its one earlier
independent typed edit. Original composition notifications, composition undo, earlier-edit undo and late-result
assertions remain required. The synthetic first-loss regression additionally requires exactly two attempts and
an empty third undo with no text or notification change. Its `WS_EX_NOACTIVATE` window is excluded from helper
foreground activation but still requests native thread keyboard focus, so the NativeTextInput lease remains
required. Synthetic retry isolation does not qualify physical IME or product behavior.

The activation helper MUST preserve its 800 ms polling deadline while servicing sent messages through
`MsgWaitForMultipleObjectsEx` and `PeekMessageW` with `PM_NOREMOVE`; queued input remains for its normal pump.
A sent callback can outlast the polling interval, so this deadline is not a hard callback bound. The native
watchdog and existing foreground checks, grants, authorization and bounded attempts remain required.

Menu hover-switch validation retains its 180 ms pointer-only guard and 900 ms explicit-hover discovery guard.
The pending-paint regression must establish a bounded stream of popup paints and observe the requested root
inside the same 900 ms guard. Its unchanged-library counterfactual must retain the failed assertion, queued
hover, active paint backlog and absence of callback entry. Bounded UI/driver trace storage uses the synchronous
borrowed diagnostic sink; records retain phase names, relative times and query outcomes rather than desktop
identities. Capturing a possible failure path does not attribute an earlier untraced occurrence.
Dismissal records distinguish popup activation/cancellation, asynchronous capture loss, outside pointer input,
and Escape/Alt/Tab/F10. Preserve those cause tags in the same bounded test trace without changing either guard.
Interactive Menu fixtures that align the physical pointer call `SetCursorPos` once and fail immediately if it is
refused or the immediate `GetPhysicalCursorPos` read fails. A readable but stale position may converge through
read-only `GetPhysicalCursorPos` polls at 5 ms intervals. Readiness requires two consecutive exact observations,
separated by one poll; any mismatch resets the streak. No poll may begin at or after the observed 100 ms deadline
or after 20 polls; never repeat the warp or accept a nearby point. The observed deadline does not bound time spent
inside an OS call or scheduler delay, and an exact set/read completing at or after it is refused. Require both the
helper's timely two-sample exact physical target and the existing independent caller readback. Preserve
the last confirmed position separately from an accepted pending target so restoration never treats a stale read
as a successful alignment; restore only when the current point still matches a position owned by the fixture.
Retain bounded initial/final readback, poll-count and elapsed-time diagnostics. This synchronization does not
identify which host or desktop action delayed or changed a cursor position.

Keyboard root-switch fixtures require modal-dispatch readiness before posted state probes, using the remainder
of the same five-second discovery budget. They run under the existing bounded foreground-attempt helper with
a fresh owner per admitted attempt; a held behavioral failure and exhausted admission remain failures.
Modal state-probe fixtures establish an owned physical pointer at their menu anchor
before opening each fresh popup, including a retry after simulated foreground loss.
Reuse the scoped pointer fixture and its verified ownership-aware restoration so
an activation gesture outside the popup cannot dismiss it before the readiness
hook is exercised. Readiness, probe deadlines and foreground-loss assertions remain
unchanged.
A stationary-pointer assertion must establish and read back the owned physical cursor at the matching owner
client point. Posting the same virtual coordinate alone does not establish stationarity. Fresh same-point mouse
messages remain covered after keyboard navigation: retain the original 120 ms popup-alive check immediately
after posting, then acknowledge dispatch with the existing state probe and verify unchanged root-switch count
and physical position. Preserve the 800 ms keyboard-state bound. Diagnostics retain owner/cancel context and
pointer/keyboard routes; an earlier untraced cancellation or pointer event remains unassigned.

The stationary root-switch fixture parks on the initial active A header before showing A. Only after A has
completed modal readiness and exposes visible geometry may the fixture align the physical cursor to B.
An acknowledged B move must leave exactly one pointer root switch, including when the alignment itself
already delivered that switch. Keep the subsequent keyboard sequence and stationary-position assertions.

Native-menu dismissal fixtures verify actual focus on the menu-bar host after `FocusFirstItem()` and before
starting a popup-discovery driver. The driver uses one 5 s deadline for visible-popup discovery and the existing
modal-dispatch readiness signal, and requires the dismissal-key post itself to succeed after both are ready. Keep
the existing 800 ms
focus and popup-destruction checks; the 900 ms and 180 ms hover guards are separate. Record bounded foreground,
active-window, focus, capture, popup-discovery and menu-stage flags through the existing trace, without logging
window handles. A trace distinguishes observed stages but does not identify an external input writer.

`performance-forms.ps1` runs the fixed `dxui-form-layout-cost-v1` synthetic fixture. Before timing it requires identical
manual/form leaf state, geometry and captured pixels across five states in two profiles. It reports raw frame and
allocation samples for four interleaved runs per block and lifecycle/recovery observations. The wrapper binds v2
build attestations, the diagnostic source/dispatcher/runner hashes and the before/after execution state, and refuses
stale, malformed or mismatched evidence. This within-candidate diagnostic cannot establish source non-regression,
approve the acceptance policy, waive native platform gates or substitute for consumer harness evidence.

`performance-profile.ps1` runs the separate `dxui-complex-ui-profiling-v1` fixture. It retains fixed 20/100/200-frame
warm-up checkpoints and clean/dirty probe windows, phase-boundary process/main/worker CPU observations, Grid cache
statistics and optional heap totals. All telemetry and JSON output occur outside timed frames; thread inventories
are bounded and record unavailable queries and overflow. Heap traversal time is measured but is not bounded by the
inventory capacity. Heap-off/on reports expose sampling effects; they are different diagnostic profiles, not matched
canonical acceptance runs. The runner requires fresh v2 build attestation, hashes its own fixture/helper/dispatcher
closure, checks identities before and after execution, preserves exact native bytes and limits its owned child to
120 seconds. Structurally missing, malformed, stale or changed reports cannot acquire a valid stamped receipt.
Explicit API-unavailable observations or bounded inventory overflow retain partial telemetry status; provenance
validity does not turn unavailable values into observed zeros or supply performance acceptance. CPU consumption and
allowed affinity do not establish actual processor placement, context-switch delays or attribution to WARP. Retain
failed tracing preflights; unavailable kernel tracing is not evidence of a quiet machine. These diagnostics change
neither the canonical 20-frame warm-up nor the judges, thresholds, exact budgets or required-CI qualification hold.

`performance-timing.ps1` runs the frame timing method of the performance contract. `Tools/tests/Test-FrameTiming.ps1`
covers its statistics (run validation, the six metrics, A/B/B/A session effects, equivalence, the minimum detectable
effect, the noise-floor and clock-resolution classification, comparison verdicts, and the retained-form conversion with
its refusal of any changed value, admission decisions on recorded samples (quiet, loaded elsewhere, loaded on the
sibling, the thread preempted, another process busy on the measured GPU, the original 10% rule), GPU engine deltas,
load placement and the load-sensitivity verdict, and the synthetic load's own child process) and runs the public
runner in isolated children with
a shimmed executable, `powercfg`, build, identity helpers and host observer. Those cases check that weaker
calibration or comparison admissions are refused before any machine change, that the High Performance scheme is
never created or activated through elevation, and that the original scheme is restored and the observer stopped
after success, a failed run and a refused idle preflight. The ordinary `Embedded` suite and its isolated
`--test-frame-timing` entry check the native mechanics on WARP: one sample per frame, separate preparation and
composition cycles, every GPU result read after the next frame was submitted, the frames-and-duration stopping rule,
FX3 replaying its 100 declared wheel notches from a rebuilt scene with every frame preparing work, the quietest-core
choice, and the per-frame running share and interference records. None of these
supplies a timing value or a calibration.

`performance-attribution.ps1` runs the hardware attribution method of the performance contract.
`Tools/tests/Test-FrameAttribution.ps1` covers its case matrix, the timing, phases, sampling and present summaries, the
reading of the decision rule in each region (and the regions it leaves open), and runs the public runner in isolated
children with shimmed executables, `powercfg`, `wpr`, identity helpers and host observer: the power scheme is only read,
a receipt is refused on WARP, with short passes, without a required preflight or without High performance already
active, before any work, and a busy host is refused before any measurement. The ordinary `Embedded` suite and its
isolated `--test-frame-attribution` entry check the native mechanics on WARP. None of these supplies a timing value.

Offline UIA investigation replay MUST check the declared process/test inventory, complete child failure and
truncation flags, exact log bindings, quiet intervals and matching callback/provider snapshot cutoffs. Callback
entry order may differ from completion order; late or in-flight callbacks MUST remain explicit observations.
A quiet interval does not guarantee no later delivery. Provider attempts MUST NOT substitute for semantic event
payloads or delivery success, and partial callback completion MUST NOT be reported as a complete timeline.

The paired setup regression tests MUST cover common benchmark-project options,
changed-project SkipBuild refusal, timestamp byte preservation/restoration/partial
failure, new versus reused roots, complete cross-side identities and preflight
ordering before measurements. On Windows, metadata-only installed-MSBuild regression
coverage MUST evaluate both real catalog projects from identical synthetic layouts with
opposing project/import timestamps. Benchmark-only staging MUST expose the library
profile mismatch; complete catalog staging MUST yield exact full-profile equality.
A changed effective compiler option with fixed timestamps MUST still fail strict
preflight. Retain the evaluated inputs, staging manifest and exact byte/timestamp
restoration results; no native compilation or desktop input is required.
Relocated public-consumer qualification MUST copy
the image-loader sample header, compile all eight rich-text public headers as
first/only includes, and render the rich sample with explicit document metadata.
Missing headers and absent rich capture files fail qualification.

Performance build provenance uses `performance-build-v2`: each side retains its own resolved source/project inventory,
while comparisons require an equal resolved compiler/linker/shader profile and installed tool closure. Both frozen
judges are replayed from the same hashed native reports, including every same-side control. Historical v1 reports
remain diagnostic records; a fresh build is required for v2 qualification.
Default-output incremental reuse additionally requires an exact receipt for the complete intermediate profile inventory
and bytes; altered objects, tracking logs or generated shaders force `Rebuild` despite unchanged timestamps. Final
`SkipBuild` remains independent of disposable cache. Resolved C++/HLSL bytes and owned include trees are attested per side;
selected native tool header/library roots include extensionless and optional inputs. Ignored/external native inputs,
response/path overrides and unsupported cache/header/output arrangements fail closed. Focused provenance fixtures use
real file mutations and production receipt validation, with synthetic discovery/metadata explicitly separated from native
build and policy qualification evidence.

The opt-in `MenuResourceScaling` control suite characterizes described-menu memory
without bitmap capture. It rotates and reverses cases across 32 cycles, varying
0/1/2/4/8/12 descriptions in a fixed twelve-entry menu and comparing plain/described
12/24/48-entry menus. Fixture v5 adds described 12/24/48-entry menus whose captions
all differ, because the native layouts a menu holds can depend on whether captions
repeat (every earlier case repeats one caption in every row). All cases must retain the same window extent; report DPI and
before/rendered/closed process and handle counters. The caller's item vector is
already built at the before sample. Object `sizeof` values exclude native resources
and dynamic allocations. Process-private deltas are not per-entry allocation sizes.
Fixture v2 additionally samples busy/free bytes, entry overhead and region counters
from process heaps using the bounded shared `Tests/Support/Support.Tests.HeapDiagnostic.h` helper.
It records errors per heap, allocates nothing while walking and holds only one heap
lock at a time. These totals exclude non-heap native allocations and cannot identify
call stacks or attribute a native text-layout object's exact cost. Heap sampling is
diagnostic work outside timed rendering; retain v1 separately rather than replacing it.
Release x64 CI retains this diagnostic even if another native suite fails; its
results do not waive that failure or establish before/after source non-regression.
Fixture v4 places a visible, owned parent on one native monitor and records the
actual pixel extent and DPI for every opening. `MenuResources` and
`MenuResourceScaling` require normal foreground menu interaction; `--no-activate`
is rejected. Locally run them with `test.ps1 -Interactive -Suites <Suite>`, which
holds the desktop lease and verifies focus and physical cursor restoration (see
Interactive tests below). A blocked activation path can leave a
temporary 1-by-1 HWND despite correct internal layout, invalidating the measurement.
Do not change the general activation guard or count failed v2/v3 samples as passes.
`MenuTextLayoutResources` separately measures creation, metric computation and
release for twelve primary layouts, twelve secondary layouts, their pairs (what a
described row held before it held one layout) and twelve rows of one formatted
layout each (the label, a spacer paragraph and the description in one layout, which
is what a described row holds now; fixture v2 adds this mode).
It uses the same French strings and Body/Small formats, at a declared 396-DIP
width, with no popup, semantic tree or paint. The 32 rotated cycles distinguish
native layout costs from the rest of a menu; they are not a substitute for actual
menu resource measurements. This opt-in diagnostic remains nonactivating and its
Release CI run retains the common benchmark receipt.
`test.ps1` builds the selected configuration, runs Foundation, Embedded and all inherited control suites and records a JSON receipt with
architecture, configuration, time and executable path under `.build/reports`. Failures propagate as nonzero exits.
Callers MUST judge a PowerShell runner through a fresh process's exit code or invocation success (`$?`)
captured immediately after the script call. Ambient `$LASTEXITCODE` is not a general script-completion status.
`test.ps1` additionally clears it to zero only after all requested suites pass and successful evidence finalization
returns. Suite failures and evidence-finalization exceptions never reach that reset. If evidence finalization also fails while a suite or runner exception is already propagating, the runner reports the finalization error and preserves the original exception; a finalization-only failure remains fatal. Historical in-process calls
can retain the intentional native ASan probe's nonzero result despite successful sealed suite/lease outcomes.
Preserve wrapper failures separately from sealed native outcomes. A reporting-error disposition requires
independent source/invocation proof and exact owner, source, artifact and sealed-payload binding; it MUST
NOT rewrite failed records, hide a real suite/lease failure or claim aggregate wrapper success.
Every invocation also runs the populated complex-UI benchmark through `performance.ps1` and includes FPS/memory
scenarios and the performance receipt path in each suite receipt. `-PerformanceBaseline` requires a matched
comparison and fails for a suspected regression or invalid evidence; no baseline is explicitly `unpaired`.
The opt-in `-ParallelSuites` value is 1–8, defaulting to serial execution. The
canonical runner holds its existing native-artifact lock and before/after captures,
runs build, filter/watchdog checks and performance serially, and then schedules only
non-foreground suite children concurrently. Each has independent raw stdout/stderr,
a combined UTF-8 log and its own receipt; a nonzero child, skip policy violation or
output-drain failure remains a failure. Stream logs retain their original bytes;
the combined log places stdout before stderr and uses UTF-8 or Windows OEM decoding.
Duplicate suite names are refused in parallel mode. Owned children are terminated on
runner failure; foreground suites remain serial under their one restoring lease and
do not overlap the ordinary batch. Specifying this option selects the lower-level
suite runner; `-Full -ParallelSuites 4` explicitly requests the full normal set.
The hosted adapter explicitly selects two ordinary workers for complete Release regression; public/local
defaults and Debug/ASan diagnostic qualification remain serial. Native architecture acceptance is recorded
per campaign and cannot be inferred from local scheduler controls or the earlier serial architecture passes.
`-Interactive` selects the control suites that need the real desktop and runs them under the desktop lease after all of this
(see Interactive tests below); no other option or run reaches the lease.
Use the [performance contract](../Core/Core_PerformanceAndResources.md) for before/after acceptance and regression advice.
Long paired studies use the explicit manual benchmark.yml action; a required passing verdict remains the acceptance gate.
PRs run compiler-free formatting/tooling/security. Main batches retain normal Full native suites and consumer/gallery checks.
The [exact capability allowances](../../Tests/capability-skip-allowlist.json) cover the named hardware-only presentation
cases on GitHub-hosted Windows without a hardware Direct3D adapter, and the two Debug-only layout verifier cases in
hosted Release. The WARP presentation cases remain required. Debug and ASan Debug exercise the layout verifier.
Tools/tests/Test-BenchmarkGate.ps1 still runs in complete local validation and the main tooling phase.
The short WARP benchmark reports completed offscreen throughput, not display refresh or hardware acceptance.
`DxUi.ControlTests.exe --suite=<Suite> --test=<Name>[,<Name>...]` (`test.ps1 -Suites <Suite> -Tests <Name>[,<Name>]`) runs
only the named test functions of the selected suite, so one test iterates in seconds instead of a whole suite in minutes.
Names are exact, case-sensitive function names, and every suite runner registers each of its tests as
`DXUI_RUN_TEST(TestName);`, which checks the filter and prints the test's `[START]`/`[DONE]` markers; a test is never
called directly from a runner. A name that no selected suite registers fails the run (exit code 2, naming it) instead of
passing with nothing run, and the fixture suites without named tests (`MenuResources`, `MenuResourceScaling`,
`MenuTextLayoutResources`, `MenuExitLifetime`, `Gallery`, `ButtonContrast`) reject `--test`. Without the option every
test of a suite runs, in its order. A filtered `test.ps1` run is partial evidence: it still runs the benchmark, but its log
and receipt take a `.filtered` suffix and record the names, so they never replace the receipt of the whole suite.
`Tools/tests/Test-TestFilter.ps1` checks this contract against the built executable in every `test.ps1` run that includes a
control suite, and that no runner calls a test directly.
When a child exits nonzero, this preflight prints its complete captured combined output, original exit,
arguments and actual executable SHA-256 before any caller assertion. A summarized wrapper failure must not
erase the native test's error. The compiler-free `Test-TestFilterOutput.ps1` fixture executes that launcher
with an independently specified failing process; it checks both output streams and the original identity.
This does not weaken native Grid execution, registration equality or failure assertions. A historical failure
whose child output was not retained remains unexplained until independently demonstrated.

Every control test is bounded, so a hung test cannot hold a CI job. On the pull-request run of PR 30 the x64 ASan Debug job
printed nothing for the 35 minutes between starting the Menu suite and the job's 40-minute limit, and its log named no test.
`DXUI_RUN_TEST` arms a watchdog before each test and disarms it after, and the runner arms a fixture suite without named tests
(`MenuResources`, `MenuResourceScaling`, `MenuTextLayoutResources`, `MenuExitLifetime`, `Gallery`, `ButtonContrast`) as one
unit; the three resource fixtures call `NoteDxUiTestProgress` at every sample, so their deadline restarts and bounds a cycle
instead of the whole fixture. One watchdog thread (`Tests/Support/Support.Tests.TestWatchdog.h`) waits for the armed deadline on a condition
variable with a timeout and never polls. A test that outlives its deadline ends the run: the watchdog writes
`TIMEOUT: <TestName> after <N> s` to the stderr handle and terminates the process with exit code 124 (the code of
`timeout(1)`; a failed check exits 1 and a usage error 2). It terminates instead of unwinding because the test thread is stuck
and may hold the locks of the C++ streams, so the line bypasses them and what stdout still buffers is lost; the
`[START]`/`[DONE]` markers and failures are on stderr. The deadline is 300 s per test; `--test-timeout=<seconds>`
(`test.ps1 -TestTimeout <seconds>`) sets it and 0 turns it off, as debugging a test needs. Every run prints its deadline on a
`[WATCHDOG]` line and every `[DONE]` marker carries the duration (`[DONE] <TestName> (1.234 s)`), so a log shows how close a
test came. The number comes from measurement: on 2026-09-30, on the developer's machine while other builds ran, the slowest of
the 816 tests of the 15 non-foreground suites took 2.5 s in x64 Debug (`TestColorPickerMovedBetweenHostsMatchesAFreshOne`),
2.4 s in x64 Release (`TestGridReleasesItsLayoutsWhenItStopsPainting`) and 7.5 s in x64 ASan Debug
(`TestAttachedLargeGroupedGridLongRunScrollingStaysBoundedWithoutResizeChurn`), the slowest suite (Rendering) took 18 s, 17 s and
33 s, and of the fixture suites `Gallery` took 5 s, 4.5 s and 10 s and `ButtonContrast`, `MenuTextLayoutResources` and
`MenuExitLifetime` 3 s at most. That measurement predates the control motion catalog on a window host (suite `Animation`): each
of its rows runs hundreds of frames, each waiting on the swap chain's frame latency, so a row takes 3 to 11 s and one test per
theme took 163 to 275 s in x64 Debug and Release on 2026-12-19, close to the deadline and once past it. The catalog therefore runs in
four parts per theme (`TestControlMotionCatalogOnWindowHostLight1of4` and its siblings; a row belongs to the part of its index in
the catalog modulo four), which took 33 to 80 s each in x64 Debug, Release and ASan Debug, and `TestControlMotionCatalogOnWindowHostPartsCoverEveryRowOnce`
(no window) fails when a theme's parts miss a row or repeat one. A test that nears the deadline is split, never given a longer one.
300 s is forty times the slowest ASan test and about five times a UI Automation client test that waits
out its allowances (20 s to set up, 20 s to end and several 3 s notification waits), and it ends a hung job in five minutes
instead of at the enclosing native-job limit. The foreground suites take the same deadline; the `[DONE]` durations of a foreground run show
how close any of their tests comes. Native CI runs the official `build.ps1` first, then
`test.ps1 -Full -SkipTooling -SkipBuild` against its current canonical v2 attestation. Each stage has a separate
35-minute ceiling on x64 or 65-minute ceiling on ARM64. The early SkipBuild gate verifies source, dependencies,
resolved toolchain and final artifacts before any native desktop probe, filter/watchdog self-check or suite;
a missing, old or stale receipt refuses instead of rebuilding or executing native work. Full still performs its
existing before/after measurement and native checks. Each clean-pin consumer qualification retains its 15-minute
limit except the regular ARM64 Release consumer, which has 20 minutes for cold full-LTCG work and its complete
conformance tail. The annotations-disabled consumers retain 15 minutes. These finite limits include hangs that the
native per-test watchdog cannot reach (Foundation, Embedded, the consumer).
The enclosing ceilings are 90 minutes for x64 Debug/Release, 105 for x64 ASan Debug, 150 for ARM64 Debug, 155 for ARM64 Release
and 165 for ARM64 ASan Debug: both build/Full windows, regular consumer, the separate annotations-disabled consumer
when ASan, and five minutes for setup, resource/gallery work and artifact collection. These are reviewed finite
ceilings, not measured normal durations or performance acceptance. Native watchdogs, all assertions, six standard
consumer qualifications, both annotations-disabled ASan qualifications and failure accounting remain required.
Run 40474717807 / job 122090646802 exhausted the former ARM64 Release 15-minute consumer window after four
distinct full-LTCG links and all twelve EXE/two-DLL module probes. The probes completed at 13 minutes 31 seconds,
leaving 90 seconds. The same source's successful ARM64 Debug post-probe pin-validation phase took 146 seconds
and its build-identity negatives another 17 seconds (x64 Release's whole tail took 8.2 seconds). A comparable
ordinary ARM tail projects about 16 minutes 14 seconds; that projection is not a completed Release receipt.
The narrow 20-minute window preserves every check and keeps the enclosing sum consistent; it does not change
statistical performance bands, native watchdogs or acceptance requirements.
The independent Windows tooling job has a 20-minute ceiling. Its actual run 40485094386 took 14m29s
(6m04s compiler preparation and 7m58s validation) before the metadata-only paired-project regression was added;
that regression adds approximately two minutes of real installed-MSBuild evaluation. The bounded extension avoids
duplicating compiler provisioning in another job. Compiler setup, all tooling and the ASan runtime check remain
required. Ubuntu validation retains 20 minutes, format retains 15, and all native/consumer windows above are unchanged.

`test-consumer.ps1` writes a unique `ConsumerProgress-*.json` under `.build/reports` before cold work. Each negative
case and the restored clean pin record a start, outcome and monotonic duration. External termination leaves
`status=incomplete` and the active case intact; no later final receipt is inferred. Ten distinct successful negative
cases are required before publishing `ExternalConsumer-*.json`; progress becomes completed only after that matching
final receipt exists. Progress is never counted as a final consumer result. The workflow's existing reports upload
retains both incomplete progress and completed receipts after failure. `Tools/ConsumerQualification.psm1` is the
sole writer for this owner-process journal, separately from fixed build-stage timing, and its fixtures cover
interruption, failure, duplicate cases, missing checks and wrong-source final receipts. Initial journal creation is
non-overwriting; later snapshots replace the existing journal atomically. A concurrent polling reader must allow
delete sharing: its open handle may retain a coherent old snapshot while the path names the new one. Use
`File.Replace` for updates with an explicit CLR-null backup argument; PowerShell's ordinary `$null` can bind as an
empty path.

On Windows, update publication may retry only `HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION)` (32) or
`HRESULT_FROM_WIN32(ERROR_UNABLE_TO_REMOVE_REPLACED)` (1175). Before a retry, the existing destination and pending
file must still have their original file identities, lengths and SHA-256 values. Recheck this state immediately
before the next `File.Replace`; recheck the elapsed deadline after those identity/hash reads and refuse a new
replacement when the 250 ms retry-admission window has expired. Allow at most three replacement calls and two
25 ms waits. This is an admission bound, not a hard total-wall-time bound: a synchronous OS replacement or
identity/hash operation cannot be interrupted. Persistent locks, unknown errors, failed identity reads, or any
changed file state fail visibly and never restart the conformance phase body. Publication failures remain errors
and never start or count a conformance phase. The external-timeout fixture's
child writes a readiness payload to a distinct pending path only from inside the phase body, after the module
has published `activePhase`; it closes that file and moves it without replacement to the final marker path.
The parent holds the child after the pending file appears, verifies that this staged file is not readiness,
then releases publication and waits for the final marker within the existing ten-second readiness bound. It
terminates the child and waits within the existing three-second bound, reading the journal only after child
closure so it does not test a mutable path between `Test-Path` and `Open`. A Windows negative control holds
the existing journal without delete sharing: failed active publication must exit nonzero, omit both marker
paths, and leave status, active phase, phase count and completion count unchanged. Each child path gets one
bounded closure wait; if it remains live, its owned fixture is preserved and reported instead of deleted.
Both controls retain bounded stdout/stderr and early-exit diagnostics. The observed original assertion was a
missing progress path at the read site; `TestSupport` removed the fixture on unwind, so the original failure's
initiating cause remains unassigned.
The failed-publication control additionally writes its caught child exception and HRESULT directly into its
owned fixture before redirected stderr, and records early-exit, timed closure and stream-drain observations.
A timeout still fails at the original bounds; the extra evidence does not convert a later exit into success.
After retaining a denied-publication exception and writing its raw diagnostic, this owned negative helper MUST
close its held reader and explicitly exit nonzero. CLI-host rendering of an unhandled PowerShell error is outside
the publication assertion. A successful phase still exits zero and therefore fails the negative control; readiness,
journal immutability, original sharing HRESULT and the existing ten-/three-second bounds remain required.
The retained earlier timeout is not retrospectively assigned a cause by this terminal-path change.
PR #99's retained x64 Release Full step exhausted its combined 35-minute window after 16 ordinary suite receipts;
Accessibility was still in progress and had emitted no native timeout or failure. The observed 18-minute gap
before the MSBuild banner has no measured subphase attribution. Bounded top-level build/gate BEGIN/END/FAIL records
identify Visual Studio discovery, output-use checks, dependency admission, pre-build attestation, MSBuild,
post-build attestation and the SkipBuild gate with UTC and monotonic elapsed milliseconds. They log no new path or
environment values, do not alter operation results or failures, and do not establish a compiler bottleneck or hang.
The split requires fresh complete CI receipts; prior incomplete results remain failures.
PR #89's retained x64 ASan and ARM64 Release runs exceeded the previous 25/45-minute
combined cold-build/provenance/Full windows; ARM64 Release was still compiling before
its first native suite at minute 45. Their incomplete native results remain
failures, while the separately completed consumers retain their own scope. The
new finite windows require fresh complete receipts; no per-test watchdog, assertion,
suite inventory, consumer limit or performance-policy budget is relaxed.
The [source-bound cold-build investigation](../../Measurements/CiBudget/2026-10-11-cold-build/README.md) records PR #73's
three ARM64 Full timeouts: cold compilation plus v2 provenance consumed almost all the prior 25-minute window.
Debug/Release were interrupted before ordinary suites; ASan completed 14 suites before being interrupted in Rendering.
Those incomplete results block integration and cannot become foreground-refusal exceptions.
The [earlier enclosing cancellation](../../Measurements/CiBudget/2026-10-11-arm64-asan/README.md) remains historical evidence,
not a passing consumer qualification. Finite timing allowances do not relax correctness, sanitizer, resource, provenance
or performance-policy gates; fresh complete CI evidence is still required.
`test.ps1` reports a control suite that exits nonzero with its exit code, the `TIMEOUT:` line when the watchdog ended it (also
stored as `timeout` in the suite's receipt) and the last twelve lines of its log (`Tools/SuiteFailure.psm1`), and its final
error carries the first two: `DxUi failed suites: Menu exited with code 124 (TIMEOUT: <TestName> after 300 s)`.
The hidden switch `DxUi.ControlTests.exe --watchdog-self-test[=test|fixture|progress]` is in no suite and reached by no
`test.ps1` run: `test` runs one test that blocks forever on an event nobody sets, `fixture` a fixture suite that does, and
`progress` a fixture that outlives its deadline as a whole but reports progress every second and so ends by itself.
`Tools/tests/Test-TestWatchdog.ps1` runs them (2 s deadline, 3 s for `progress`) and asserts the exit code, the `TIMEOUT:` line,
that the run ended at its deadline and spent almost no CPU waiting; that the same test with `--test-timeout=0` is still hanging
when the script gives up on it after 6 s (the falsification of the rest: every run in the script is bounded, kills only its own
child, and a broken watchdog fails a case instead of hanging the script); the option's defaults and its rejection of malformed
values; and that the log of a redirected run, as `test.ps1` writes it, yields a failure report naming the exit code and the hung
test. `test.ps1` runs it after the build in every run that includes a control suite.
A test process never waits on a dialog. Every native test executable first calls `Tests/Support/Support.Tests.FailureReports.h`.
- In a Debug build, a failed runtime check (an STL range check, a CRT assertion) writes its report to stderr and ends the
  run with exit code 3, instead of opening the CRT's modal Abort/Retry/Ignore box.
- Windows Error Reporting's dialog is suppressed.
- The hidden switch `--failure-report-self-test` fails such a check on purpose. `Test-TestWatchdog.ps1` requires it to end
  within its bound, with exit code 3 and the report among the printed lines, or with exit code 0 in Release, which has no
  such checks.
The foundation suite covers timing edge cases, nested stage restoration, reduced motion and injected diagnostics.

Repository tools are PowerShell 7 scripts with no other runtime; the validators live in `Tools/Validation.psm1` and
the performance comparator in `Tools/PerformanceComparison.psm1`, and `Tools/tests/Invoke-ToolingTests.ps1` runs their
tests. `validate.ps1` is the one validation entry point: it runs the five validators below and the tooling tests, each
in its own process, and reports every failure before it fails. CI's validation job runs it, and `test.ps1` runs the
tooling tests beside its native suites. Every script under `Tools/tests` sets `Set-StrictMode -Version Latest` itself,
as `test.ps1` and `Invoke-ToolingTests.ps1` do, because the scripts they call inherit it: a script that is not strict
itself can pass when run alone and fail under them, and a tooling test requires it. The validators' file scans do not
enter a nested git checkout, a directory other than the scanned root that holds a `.git` file or directory (such as an
agent's worktree under `.claude/worktrees`): another checkout's files are not this tree's, and a half-edited copy
cannot fail it.
Plan evidence anchors: `Tools/tests/Test-PlanAnchors.ps1` (rule in `Tools/tests/PlanAnchors.psm1`) resolves every source
anchor in `Specs/Plans/WIP/*.md` against the checked-out tree and fails on any problem. An anchor is a backticked
`path:12`, `path:12-30` or `path:12, 40-44`; a Markdown link to a file followed directly by a backticked `:12-30`; a
backticked `:12-30` alone, which continues the nearest file named before it in the same list item or paragraph, or, in
a table, the same row; or a bare backticked `40-44` chained by a comma (or ", and") after an anchor, which continues
that anchor's file. A path with a `/` is relative to the repository root and a file name without one names a file
under `src/Controls/`; any other file, `include/DxUi/DxUi.h` included, is written with its directory. Each anchor's
file MUST exist and each line or range MUST lie within it (a reversed range or line 0 fails); a continuation with no
earlier file is unresolved. A symbol is written with an anchor when its backticked span directly precedes the anchor
group, separated only by whitespace or an opening parenthesis (`Name` (`file:12`), `Name` `:12`); it MUST occur, as a
whole identifier and case-sensitively, in one file of that group, or the anchor is reported as drifted with file, line
and symbol. A span is a symbol when it is an identifier, optionally `::`-qualified (its last component is searched)
and optionally followed by `()`, that starts with an upper-case letter or an underscore or is qualified; names
starting lower-case (prose words, Win32 parameter names), all-capital names (Win32 messages and constants, which name
an event rather than the cited code), numbers, units, paths, expressions and plan ids such as `W2.1` or `FX5` are not.
Anchors inside a ticked top-level item (`- [x]`, through its last indented line) describe code before that item
landed and are skipped; fenced code is not read. Seeded fixtures prove failure for a missing file, an out-of-range
line, a drifted symbol and an unresolved continuation, and test the symbol rule itself.
Portable tooling fixtures MUST distinguish raw Windows project spelling from evaluated items on the current host:
each native item identity and full path must resolve to the same existing owned file. Positive closure checks must
complete before negative boundary checks, including mismatched identity/full-path pairs that each name an existing
owned file. Windows-shaped profile normalization remains a separate regression.

Profiling process-control fixtures identify an owned helper by both PID and native creation instance. On Linux,
the creation instance is the boot ID and exact boot-relative `/proc/<pid>/stat` start tick; an absolute .NET
`StartTime` reconstructed in separate processes is not the cross-handle identity. Other hosts retain the exact
UTC creation timestamp. Cleanup acts only on the retained process whose identity was checked. The direct-child
timeout, descendant survival and bounded pipe-drain assertions remain required; no timestamp tolerance or
descendant-tree termination substitutes for them. The [Linux portability packet](../../Measurements/Tooling/2026-10-11-linux-portability/README.md)
retains the original PR failures and same-source before/after fixtures; it does not qualify native performance.
The inherited-pipe fixture separates parent launch/setup from the observed drain phase. A controlled 3.2-second
setup delay must not consume the drain assertion's three-second observation bound; the helper retains its
0.2-second drain budget. Its optional `observedDrainElapsedMs` scalar begins when the helper observes direct
exit or finishes termination handling, not at the kernel exit instant. An exact PID/creation-identity holder
must still be alive when the helper returns, independently of that scalar, and must acknowledge explicit release
with exit zero. A five-second holder failsafe and identity-checked failure cleanup keep the fixture bounded.
Startup delay and an EOF-wait substitution are distinct controlled checks; neither assigns an original untraced failure.
`validate-skills.ps1` runs the pinned engine's guidance contract G1 through G13 for skill packages,
repository guidance, pointers and plan indexes. The engine owns those regression fixtures. `validate-specs.ps1`
checks local links, normative documents and plan indexes; `validate-dependencies.ps1` verifies historical origin
metadata, current ownership paths and the exact pending dependency inventory. Original hashes describe the original
commit only: editing owned source must not fail a hash check. New unresolved includes, missing owned files,
developer-local files, escaping/missing build inputs and a second static-library target are rejected. Supported source may not reach
into a consumer. Validators need no personal Codex installation.

The required native matrix is x64/ARM64 and Debug/Release/ASan Debug. Cross-compilation is not a runtime pass. CI uses explicit
VS 2026 images with separate native ARM64 execution. Record image/compiler identity in build logs. No fixture changes
real audio/camera defaults, user settings or application data.
Interactive menu drivers wait for the popup's modal capture after visibility and use its DPI context. When
asserting a retained painted hover, their physical cursor agrees with the delivered point so OS-generated moves
cannot undo the fixture's input. Restore that cursor only while it still has the test's position; do not overwrite
human movement. Failed hover assertions must report a failure, including outside-dismiss tests.
For a multi-step submenu-retention assertion, establish and verify an opposite sibling as the physical starting
hover before the first asserted sibling transition; align each later root, child and parent point before delivering
its matching synthetic move. Preserve the existing hover and timer predicates and deadlines.
Visual-baseline captures that require an unhovered menu MUST establish modal capture and visible geometry as
separate predicates, then physically park the cursor in the popup outside every item row (since W5.12 the popup
window has no shadow margin: its padding above the first row) under the popup DPI context. Deliver the matching move and verify hover cleared before requesting the bitmap. A synthetic
move alone does not establish the physical pointer state. Pointer-driven coverage MUST also prove that moving the
physical cursor onto an item produces hover before parking clears it; diagnostics report capture, geometry, hover,
the final physical point and the bounded moves sent separately.
Cursor fixtures retain the original and actual aligned positions in physical coordinates,
and restore only while the cursor still has that aligned position. Popup-context alignment
must not apply a second DPI conversion. An outer harness verifies restoration and must not
force the saved cursor position over unexpected movement merely to make the check pass: the
desktop lease of `test.ps1 -Interactive` is that harness, and it reports the position the run left (`cursor.atExit`) beside
the one it restored, so a pointer the fixtures did not put back is shown, never counted as theirs.
A blocking `ContextMenu::Show` runs its modal loop on the owner thread and returns only when the menu closes, and the driver
thread is what closes it, so a driver that fails before it has a popup to dismiss (the popup can come up later than the driver's
wait on a slow runner) once left the owner thread there for good: the test hung where it should have reported the failure the
driver recorded. Every driver in the Menu suite therefore begins with `DismissMenusIfDriverFails`, which does nothing when the
driver succeeded and otherwise keeps closing the popups of its owner for up to eight seconds, stopping early once the ones it
closed are gone; `TestMenuDriverThatFailsBeforeItsPopupComesUpStillClosesTheMenu` (in the described-menu group) has a driver
that fails at once, before its popup exists, and requires the guard to close the
menu that then comes up and the owner thread's `Show` to return, and a source scan in `Tools/tests/Test-TestWatchdog.ps1`
requires the guard first in every driver. A UI Automation client thread a Menu or Accessibility test joins is waited for,
pumping, for as long as its setup was allowed (20 s) and then fails the test, since its teardown may need the pumping thread and
a join does not pump.
Final observations may use the canonical `CheckDxUiTestResult` after their local
fixtures unwind. It records failure without `std::exit`, allowing retained UIA STA
and module teardown to finish through the normal runner return. The runner MUST
return 1 and omit its success footer if any such observation failed; a caller MUST
stop dependent work after a false result. This does not soften immediate `Require`
checks for an invalid fixture. Original abrupt-exit/timeout evidence remains failed.
Cross-thread accessibility probes wait for readiness with the canonical sent-message
wait under the original absolute 500 ms limit. Synchronous setup callbacks may run;
queued provider operations and input remain queued for the ordinary dispatch phase.
The RangeFromPoint probe preserves its 50 ms pending observation and two-second
dispatch limit, retires the actual worker under the existing UIA teardown allowance,
and reports those captured observations through normal fixture unwind. Its withheld
readiness control must miss that same deadline, retire the real provider worker and
still verify the original returned range. A passing repeat never supersedes the
original readiness failure or its subsequent watchdog timeout.
The sent modal-cancellation fixture first places its owner onscreen and verifies that the owner holds the
foreground and thread focus. This makes the explicitly sent deactivation or cancellation message the action
under test; a hidden, inactive owner is not a valid setup for that assertion.

Embedded WARP fixtures cover DPI, dirty/clean/hidden behavior, paint-dirty pointer Down after hover or keyboard
focus, alpha, hostile state, negative origins, device loss,
multi-instance lifetime, failed preparation, surface release on hide and zero extent (`surfaceBytes` 0, exactly one
reallocation, pixel-identical restoration, device replacement while hidden), tick-driven dirtying (idle root, caret
blink phase, indeterminate progress) and brush/text-format cache bounds. Hardware presentation, consumer UIA/IME
bridges and real-touch checks remain adoption gates (`embedded-host-text-uia-bridge`).
Preserve imported baselines with their provenance; rebaseline only after reviewing the intended change.
Performance receipts name source/configuration/hardware and include all preparation, texture/cache and recovery costs.

### Inherited coverage and new evidence

`Specs/SourceImport/test-port.json` accounts for all 941 inherited named test cases: 853 reusable runtime cases retained and
88 excluded with individual reasons. Exclusions are application/test-infrastructure utilities not used by DxUi or
source-text assertions; original cases remain available at the recorded source commit. No failed runtime case may
be reclassified merely to obtain a green build. The posted-payload stress case now fills the library's 128-entry
ceiling, with new saturation, wrong-type and stale-token ownership tests in EmbeddedTests.

[Current source-policy dispositions](SourcePolicyDispositions.json) reconcile all 65 historical source-text
exclusions without rewriting the sealed import record. Four mixed cases regain their runtime portions: ScrollPanel
child removal, TabControl close callbacks, and host pointer/hover callbacks that replace the root. Native ASAN
execution covers stale-pointer use. Each other row names runtime replacements, an explicit retirement of helper
spelling/legacy diagnostics, a reviewed ownership policy, or the consumer-owned guard. A code review is not automated
proof of every allocation/API failure or secure wipe; performance, native and manual gates remain separate.
The validator rejects missing/duplicate dispositions and deleted runtime replacements. Future behavior changes
must update the owning runtime contract and its tests; helper names and statement ordering are not public APIs.

Tests/Controls retains eight original visual baselines. Native suites cover control state/layout, theme, grids/trees,
animation (including slider hover/press easing and keyboard thumb travel), native text and IME events, UIA lifetime and menus. Capability skips are emitted in logs and copied into
receipts, and `test.ps1` prints each under its suite with the test it belongs to (`skipped <Test>: <reason>`), so a CI log
shows which tests a missing capability left unrun; a skip is not proof of that capability, and an interactive run
(`test.ps1 -Interactive`, see below) fails on one. CI defines all six native jobs;
their fresh receipts establish execution results.

Each profile's relocated exact-pin consumer fixture is independent of the native suite's foreground lease and
build output. Its CI steps run after a native-suite failure unless the run is cancelled, including both ASan
annotation variants. A successful consumer fixture cannot erase the preceding native failure or make the aggregate
gate pass. Preserve separate receipts for each result; cancellation or an unrun step supplies no qualification.

The validation workflow runs once per change: for every pull request on its merge ref, for every push to main and by
hand. A push to another branch starts nothing, since its pull request validates the same code; a run started by hand
validates a branch that has none. Its `native-scope` job decides whether the six native jobs run
(`Tools/NativeScope.psm1`): always for a push to main and a manual run, because consumers adopt the main commit whose
latest push run succeeded, and for a pull request unless every path it changes is documentation (Markdown, `Specs`,
`Changes`, `Measurements`, `docs`, `.agents`, `LICENSE` and the formatting and gallery workflows), which the validation
job still checks. Any other path, including one the rules do not name, runs them, and so does a scope job that fails. A
documentation-only pull request reports the native jobs skipped under their unexpanded matrix name, so no required check
names a native job; its merge to main runs all six.
Physical touch, a human IME session and screen-reader interaction are manual adoption checks, not implied by synthetic
messages or a green foundation suite.

Menu fixture discovery shares the process/owner/visibility rule in
`Tests/Controls/Controls.Tests.MenuPopupReadiness.h`: the hidden measurement HWND is not a ready popup.
`Control` exercises hidden initialization, reveal, wrong owner/class and hidden-again/never-ready states on a
private desktop that is never made the input desktop. This deterministic regression requires no foreground lease;
the actual Menu fixtures still require their existing lease and retain their render/scroll assertions and cleanup.

The Grid selection model is held to a copy of its original linear logic. Fixed-seed randomized runs apply thousands of mixed
operations to both and require equal counts, order, anchors and answers after every one, over universes from one id to 5,200
so that selections pass the two sizes at which the model changes how it works: 1,024 ids, up to which `IsSelected` scans the
selection and above which it binary searches the ascending copy, and 4,096 ids, whose room a model gives back when the next
selection needs half of it or less. Focused cases sit on each boundary (membership at every size around 1,024; a selection of
exactly 4,096 ids keeps its room through `Clear` and one of 4,097 gives it back; a range over exactly half of the room gives it
back and one id more reuses it) and a Grid-level case does the same after Ctrl+A, a click and a Shift+click. The room is
asserted through `GridSelectionModel::DebugGetBuffers`, the library's own exact count of both buffers' capacity, so it holds
whatever the allocator keeps. Choosing between the scan and the search cannot change an answer, so no assertion can tell a
limit of 1,023 from 1,024 or a reversed comparison from the right one: the per-call measurement of the
[selection record](../../Measurements/GridSelection/2026-10-01/README.md) does.

EmbeddedTests independently verifies supplied-device rendering and state changes with pixel readback outside the
rendering path, preview/commit/cancel, scaling and resource limits, pool/view isolation and device replacement.
A 1,000-call warmed composition loop intercepts C++ allocation operators and verifies no heap calls, surface
allocations or extra preparations. Its elapsed time is reported, not a machine-independent pass threshold. The complex
benchmark additionally fails a clean round with any C++ allocation and a dirty round above the configuration's
per-frame allocation ceiling recorded in its receipt. Readback and PNG generation are fixture-only operations. The
public standalone consumer must compile without private headers.

The Grid's bounded multiline cells are verified by 16 tests that never compare stored pixels. Each paints a scenario and a
fresh twin on one device (the same cells in a new grid, a short twin of a long value, the unscrolled capture shifted, a
value with a literal ellipsis) and requires them equal, so a difference is a defect whatever the machine's rasterization.
They are `TestGridCopyOfTrimmedMultilineCellsIsExact` and
`TestGridTextLayoutTableStopsAtItsCeilingEvictsTheLeastRecentlyUsedAndHalves` (Grid), eleven `TestGridMultiline...` tests in
`Tests/Controls/Controls.Tests.GridMultilineRendering.h` (Rendering), two multiline-cell tests (Accessibility) and
`TestEmbeddedMultilineGridFrenchCells` (Embedded, read back from a WARP device). `Grid::DebugSetTextLayoutEntryLimit`
lowers the layout tables' 16,384-entry ceiling so a window can reach it; the Grid test drives the real tables at the
production ceiling. Fixtures that move a control between hosts are shared in `Tests/Controls/Controls.Tests.DxUiTestMovedControls.h`. Each
test was also run against a temporary mutation of the library (a switch compiled into a scratch build and never committed) and
fails at the assertion that names the defect. The reviewed table of 33 pairs of a mutant and a test, the x64 Debug, Release
and ASan Debug logs and receipts, and the limits (a pixel test cannot see a cache eviction order or the surrogate guard)
are in [the verification packet](../../Measurements/GridTextOverflow/2026-09-30/verification/README.md). CI's native ARM64
Debug, Release and ASan Debug jobs run the same suites; workflow run 36951713344 passed them with no capability skip.

`validate-test-port.ps1` enforces the original case count, unique origins, explicit exclusion reasons and retained/renamed entrypoints. Tooling regression tests verify that deleting a retained case or its disposition fails.
`test.ps1` also runs the deterministic advisory fixture in `Tools/tests/Test-ConsumerUpdate.ps1`.
It verifies same-pin silence, newer green main, pending/failed/missing/wrong-SHA validation,
divergent/ahead pins, malformed upstream identity and offline behavior without network access.
The exact lock remains byte-identical and each invocation emits at most one notice.

Motion-dependent fixtures explicitly choose an animated theme; reduced-motion fixtures explicitly disable motion.
They never change the user's Windows animation preference. Popup pixel capture waits for the visible final-sized
window so a temporary sizing HWND cannot satisfy visual-baseline readiness. Pixel assertions and original baselines
remain unchanged across runner environments.

The default `MenuExitLifetime` process suite leaves an asynchronous menu open with capture and calls
`std::exit(0)`, so CRT thread-local teardown destroys the live controller. Returning normally fails the suite;
ASan profiles catch reentrant destruction. It needs no foreground input.

The described-menu release fixture (`TestDescribedMenuReleasesItsMemoryWhenItCloses`) opens a 200-row menu twice, holds
eight of its UI Automation row elements past the close and asserts on `DebugGetContextMenuResources`, the library's own
exact counts of live menu popups, row text layouts and menu-popup accessibility records: they rise while the menu is open
and return to their value before it opened once it closed. The count is independent of the renderer and the allocator,
so it holds on a software renderer (WARP, or the Basic Render Driver of a GPU-less runner) and under AddressSanitizer.
The process heap is printed beside it for diagnosis only: a software renderer's surfaces and caches share it and swing by
up to about 3 MB between identical open/close cycles.

A menu without descriptions has the same elements. `TestPlainMenuAccessibilityInvokesAndDisconnects` reads a plain popup's
rows through its provider: a radio row's Toggle state, a disabled command's `IsEnabled` and refused Invoke, an information
row with no Invoke, and a command's exact name, MenuItem role and retained bounds. It then focuses and invokes that command
and asserts that the closed popup returned every record. `TestPlainMenuAccessibilityScrollsFocusedRow` checks that a row
the viewport cuts off is offscreen without a rectangle until UIA focus scrolls it in, and that the first row then is.
`TestMenuNativeFocusSelectsNoRowAndRestoresTheChosenOne` gives a plain and a described popup native focus with nothing
chosen (no row is selected), then again after a Down (the chosen row is UIA's focus again). It is in the described-menu
group and runs only in the interactive Menu lane.

Fixtures that take real focus can lose it to another application: the desktop application hosting a developer's
session took the foreground back 30-95 ms after each test window activated. Windows then sends the window
`WM_ACTIVATEAPP` (FALSE), `WM_ACTIVATE` (inactive) and `WM_KILLFOCUS`, and the host releases its native text session,
TSF document included, as designed, so a fixture that asserts state which only holds while the window keeps the
foreground failed on a takeover it says nothing about. Such a fixture runs its focus-and-pump sequence through
`RunWhileForegroundHeld` (`Tests/Controls/Controls.Tests.DxUiTestHelpers.h`): the harness window counts the `WM_ACTIVATEAPP` (FALSE)
deliveries, the sequence repeats after a takeover (the window re-activates through `TryActivateDxUiTestWindow`; five runs
at most) and the assertions are made on the run that kept the foreground, so they are exactly those of a run without a
thief. An activation-confirmed run in which no application took the foreground is never repeated, so a regression still fails, and each
repeat is logged as `[FOREGROUND] <executable> (process <id>) took the foreground in run <n> of <max>`. When another
application takes the foreground in every run, the fixture records a capability skip naming its executable and process
id. The NativeTextInput fixtures that pump after taking focus (host focus, the TSF document, the system caret, the
key-to-paint scenario) use it, and two deterministic fixtures deliver the takeover as Windows sends it to a window nobody
can activate: the sequence repeats once, and stops after the maximum with the application named.
The IMM eligibility and composition-undo setup fixtures MUST report whether activation succeeded independently
of foreground-loss events. A refused acquisition consumes one of the same five attempts; it MUST NOT count as a
held sequence merely because Windows delivered no loss event. Exhausted activation refusal MUST fail setup,
not produce a capability skip. The existing 800 ms activation limit and attempt count MUST NOT be extended.
Other fixtures retain their existing setup predicates; adding explicit acquisition retries is not permission to
repeat a held sequence whose correctness assertion failed.
The IMM eligibility-transition fixture MUST guard activation, composition START, preview delivery and the policy
transition as one sequence, then assert the original preview/cancellation/notification/session predicates on the
held attempt. A discarded attempt MUST NOT leave read-only/masked state or composition/history in its successor.
Deterministic tests MUST inject loss before and after preview, initial activation refusal without a loss event,
persistent refusal at the existing bound, and a ready sequence whose failed correctness predicate is never retried.
Passive IMM diagnostics are bounded to five attempts and four stages each, with scalar state, lengths/equality
and existing loss counts; no text or new desktop identities, activation, pumping or deadline extension is added
by observation. Setup failure remains distinct from an editor or sanitizer defect.
Foreground-loss counting does not establish initial acquisition. The zero-size NativeTextInput fixture MUST reset
its setup-success observation at the start of each attempt and fail an unmet setup condition when no foreground
loss was observed; an earlier successful attempt cannot authorize a later failed acquisition. This fixture records
at most five attempts and four passive setup stages per attempt, including the activation helper's terminal branch,
native/logical focus, geometry,
session/TSF state and existing counters. These sequential observations do not establish Windows message history,
causal attribution or performance acceptance. Diagnostic collection does not add activation, pumping, retries or
timeout extensions, and the original behavior assertions remain required.
A fixture with several windows, or with windows a later run must not inherit (one UI Automation has never seen), plays
each run with windows of its own through `RunUntilForegroundHeld`, of which `RunWhileForegroundHeld` is the one-window
form. The run reports whether another application took the foreground from any of its windows, and the same rule
decides. The Menu suite's click-activation and reactivation fixtures do so (`PlayActivatingClickTest`). Each attempt
builds its scenario afresh. An expectation that fails records the first failure, with the names the UI Automation
client heard, instead of ending the test, and a wait in an attempt that failed or lost the foreground returns at once.
The attempt that kept the foreground decides, so its first failure fails the test. Under `--foreground-thief`, which
takes the foreground within 95 ms of every activation, these fixtures record the skip after five attempts.

Authorized foreground fixtures use `TryActivateDxUiTestWindow`, which requires actual desktop foreground ownership,
not just the calling thread's active/focus window. If a direct foreground request is refused, it reuses the lease
backend's scoped foreground-thread input attachment, detached before the result is checked. The current-thread
activation blocker refuses this path before any focus request, even if a fixture removed `WS_EX_NOACTIVATE`; the
noninteractive WindowHost regression covers that case. Modal context-menu fixtures establish their owner's foreground
before opening. Desktop availability alone establishes no foreground grant, and failure to acquire it still fails
qualification. Production deactivation/dismissal behavior, skip rules and local desktop consent remain unchanged.

`DxUi.ControlTests.exe --foreground-thief[=<minMs>,<maxMs>]` (default 30,95) reproduces the desktop application: a worker
thread takes the foreground for its own window that long after a window of the process became the foreground window. It
reports how often it did, and says so when no window of the process ever held the foreground (Windows keeps it with the
application the user is working in, so there was nothing to take and no takeover was exercised). It needs real focus, so
`--no-activate` rejects it, and it is an opt-in check that a suite survives a thief, not part of `test.ps1`.
`TestMenuChoosesTheCursorWhenItOpensAndCloses` (Menu) plays its attempts the same way. Its windows
never activate in the nonactivating lane, but its menu activates its popup, and another application that takes the
foreground dismisses the menu as designed, under AddressSanitizer before the test has read the popup. The owner, a
top-level window of the same thread, counts the `WM_ACTIVATEAPP` (FALSE). Every attempt puts the physical cursor back,
a failing one included, and one whose expectation failed prints `[MENU CURSOR]` with how often its owner lost the
foreground and which process holds it.

Tooltip timer fixtures decide nothing by wall-clock time. A native tooltip's show and hide deadlines are on the UI thread's
animation dispatcher clock. A tick moves that clock by the time since the previous tick, but by no more than the dispatcher's
50 ms hitch clamp, so a runner that stalls moves it little. An idle dispatcher instead reads the wall clock and restarts
from it at its first tick. So the hide-delay fixtures keep the dispatcher ticking with a subscription of their own, take
the deadline from its clock, and dispatch one message at a time, so each tick is observed with the state it left. A delay of twice the clamp is certain to have ticks before its deadline, and the tooltip must be
visible after every one of them and hidden after the first tick at or after the deadline. A pointer move one tick into the
delay must keep the tooltip past the old deadline. A ten-second limit only ends a run whose ticks never come.

The passive-tooltip fixture shows its window without activating it, because a host ticks its tooltip only while its window
is visible. It checks the display lifetime before its click, because the click hides the tooltip: mouse-up releases capture,
and losing capture clears the tooltip. It shows the tooltip with a tick past the longest show delay a mouse hover time allows
(2.5 s). The five-second lifetime runs from that tick, so the tooltip must be visible 4,999 ms after it and hidden at 5,000 ms.

Native menu input fixtures wait for a visible popup: the hidden measurement HWND is not ready for input.
Cold creation has a separate five-second setup allowance; owner-message-flood hover and invocation checks
retain their 800 ms deadlines after setup. Capture readiness similarly waits for the final visible surface.
The acrylic metric fixture shares that five-second budget between popup discovery and the existing modal
posted-dispatch acknowledgement before its unchanged 800 ms geometry query. A geometry/probe timeout is not
evidence of failed blur rendering. Its later injected bitmap deliberately isolates rendering; the injected
app-blur flag does not establish production backdrop capture. Keep all visual thresholds and record the last
answered dimensions, render count, DPI and blur flag when a later state probe fails. Hook fields documented as
UI-thread-only are read after driver join, never from the driver's timeout path.
The interactive owner-message-flood fixture aligns the physical cursor with its posted pointer target:
Windows-generated capture moves must describe the same position. It restores the original position only
if the pointer remains at the fixture target, preserving intervening human movement. The 2,000-message
flood, hover/paint assertions and 800 ms hover/invocation bounds remain unchanged.

A menu test that probes a popup living on another thread waits a bounded time for the answer. The probes cover the popup's
state, item rectangles, paint, text and layout, its backdrop, and a bitmap capture.
- **Where the answer goes.** The popup's own thread answers into a dispatch shared by the caller and the probe's payload. The
  popup is never read from the caller's thread.
- **The bounds.** The state probe is posted, so the menu loop answers it ahead of owner traffic, and is bounded at one second.
  The others are sent, answered at the popup thread's next message retrieval, and bounded at three seconds.
- **A popup thread that does not answer.** The probe fails instead of holding its driver, and with it the open menu, until the
  watchdog ends the run.
- **A late answer.** An answer that comes after the caller gave up lands in the shared dispatch, never in the caller's frame.
  A payload that is never taken is freed with its window.
- **The fixtures.** `TestContextMenuDebugStateProbeBoundsWedgedWindowThread` and
  `TestContextMenuDebugCaptureBoundsWedgedWindowThread` wedge the popup thread in a stalled handler. They require each probe
  to fail at its bound, before the release, and the next capture to succeed.
  Before probing, both fixtures require the modal-loop peek acknowledgement within the remainder of the same
  five-second popup-discovery budget. Visibility and a successful sent text lookup alone do not establish readiness
  for a posted state query. `TestContextMenuDebugStateProbeWaitsForModalDispatchAfterVisibleInitialization` holds
  a visible popup at its first modal-loop peek, services sent queries and withholds posted dispatch for 1,200 ms after
  discovery. It retains the healthy-state and deliberate-wedge assertions. Removing only the acknowledgement wait
  must fail the healthy-state assertion; the one-second state and three-second capture bounds stay unchanged.
  Each fixture starts its three-second handler-entry wait at probe preparation after readiness, so slow
  initialization cannot pre-release the deliberate stall. The 1,200/4,000 ms release delays and elapsed bands stay unchanged.
  The state-probe sequence and standard shortcut-column layout sequence MUST run as bounded whole foreground
  attempts with a fresh owner, popup and driver state. Only an observed foreground loss or explicit activation
  refusal admits another attempt; a held behavioral failure MUST reach the original assertion. The existing
  five-attempt policy applies. Controlled regressions MUST cancel a discovered popup after simulated activation
  loss and then require a fresh held attempt to satisfy every original probe/layout assertion.
  `TestContextMenuDebugStateProbeRestartsAfterForegroundLossDuringVisibleInitialization` and
  `TestMenuShortcutLayoutRestartsAfterForegroundLoss` cover the two sequences. Discarded attempts retain bounded
  loss/failure diagnostics. A later pass neither removes the original failure nor attributes an untraced CI failure.
  The shortcut regression waits for actual popup destruction before requiring an unavailable layout query:
  cancelling the modal loop alone can leave a still-live popup able to answer sent layout queries.
- **Diagnosis.** On a timeout, the capture readiness wait also prints its longest probe. About 3,000 ms means the popup thread
  stopped answering. A failed initial healthy-state assertion also reports the answer flag, elapsed time, item count,
  window validity/visibility and owner match, without publishing raw desktop identities.
  The state-probe fixture separately records first-peek entry, popup visibility, discovery acknowledgement and
  the sent-message wait result; its failure trace retains UI, discovery and cleanup ordering. The submenu-retention
  trace also records pointer-alignment entry, cleanup, observed owner foreground loss and cancellation context.
  Cancellation context contains only flags for foreground existence/owner/process and capture owner/popup,
  plus `InSendMessageEx` flags. These observations do not attribute an untraced cancellation or authorize retrying
  a held behavioral failure. The same readiness, hover, timer and elapsed assertions and deadlines still apply.

The delayed submenu-close fixture guards its complete calibration-Show, physical alignment and tested-Show sequence
with fresh `RunUntilForegroundHeld` attempts. It reacquires the owner's actual foreground and focus immediately before
the tested Show, then records the original driver/result predicates until the attempt's foreground observation is known.
Only an observed `WM_ACTIVATEAPP` loss or explicit acquisition refusal admits another attempt, at the existing five-run
bound; a held failure is never retried, and exhaustion fails this fixture. Discarded attempts retain their failure and
passive owner/cancellation trace. The controlled-loss regression delivers synthetic `WM_ACTIVATEAPP` loss through the
existing takeover helper and cancels the first tested popup with `WM_CANCELMODE`, then
requires a fresh held attempt to satisfy the original complete hover/timer/close sequence. Popup discovery, probe and
hover deadlines remain unchanged. This proves wrapper recovery, not that an external application caused the CI failure;
activation cancellation alone does not identify which application or mechanism caused it.

The native disclosure automation client subscribes from its own MTA thread while the owner thread pumps.
Cold client setup (COM, `ElementFromHandle` and property-event subscription) has a separate 20-second
allowance, because hosted x64 runners have exceeded the former 3000 ms bound. Acknowledged expansion, collapse
and unsubscribe keep their 3000 ms deadlines. Every run logs the setup stage, HRESULT, stage durations and
longest owner-thread pump, which separates a stalled provider thread from slow UIA client initialization.
This is a bounded setup allowance, not a root-cause fix.

UI Automation navigation and events are tested with an in-process client, `Tests/Support/Support.Tests.UiaTestClient.h`, which the control and
the embedded suites share, so that a test asserts what a client sees and not what a provider says about itself. The client runs
on an MTA thread of its own, as a screen reader is another process, and the thread that owns the providers pumps its messages
in every wait. It subscribes at a window's element (and its subtree) to the automation events, property changes, structure
changes and, desktop-wide, focus changes a test names, and records each with the name, control type and automation id UI
Automation cached for its sender. It walks the content view with a tree walker (the title bar UI Automation adds to every
window is not part of it): the first and last child, the siblings and the parent of an element, a search of an element's
children, and the elements the Selection, SelectionItem and GridItem patterns name, which it compares as UI Automation does,
by runtime id. A client that does not start, or a request unanswered after 20 s, ends the run with a message; a failed
expectation first prints the tree the client walks and the events it heard, and an event that takes a second or more to arrive
is logged.

The Accessibility suite uses it on an `AttachedHostWindow` for the collapsed semantic root of the
[input and accessibility contract](../UI/UI_InputAndAccessibility.md). A window whose only control is a Tree, a Grid or a masked
TextField is walked and listened to beside the same control in a window with a button, under the same expectations, so that
what a client sees of the control's parts is held to be the same in both: the first and last child and the siblings of the
control's element, a search of its children, the parent of each part, the selection container and containing grid they name,
and the canonical identity of the element (the parent of an item, and its fragment root, is the same COM object the window's
root provider is). The twin with a second control passed before the fix; the single-control tests failed, with no child below
the window's element and with no item event heard while an event raised on the window's element itself was.

The Accessibility suite also holds a window-host element to the control it was created for when the controls are rebuilt under
it. `TestNativeAccessibilityProvidersRejectReplacementAtSamePath` replaces a button and a text field at their paths, by
replacing their children and by replacing the root: every call on the old elements and their text range, their runtime id
included, reports `UIA_E_ELEMENTNOTAVAILABLE` and changes nothing of the replacements, while a fresh element reaches them with a
new runtime id. `TestNativeAccessibilityPostedInvokeRejectsReplacement` and `…PostedSelectRejectsReplacement` queue an action from
another thread (`DebugSetAccessibilityUiActionPostedEventForTest` says when it is queued) and replace the control before the
window's thread runs it: the queued action is refused and reaches neither control. A window whose only control collapses into
its element is held the same way: `TestNativeAccessibilityCollapsedRootRetiresAfterCallbackReplacement` has the button's own
action replace it, after which the retained element invokes nothing and a fresh one invokes the replacement once, and
`TestNativeAccessibilityRootRetiresWhenAControlCollapsesIntoIt` retires a root acquired while the window held no control.
`TestNativeAccessibilityFocusCallbackReplacementStopsOriginalAction` rebuilds the controls from the focus-changed callback that an
element's `SetFocus` or `Invoke` runs: the element reports itself gone, its button's action does not run, and the callback's
focus choice stands. These tests come from the `codex/fileops-ui-qualified` branch; all but the queued `Select` failed against
the library before its port ([plan](../Plans/Done/CodexBranchReview_2026-10-02.md)), as did the Embedded suite's
`TestMultilineCaretViewport`, which renders a multiline field's caret on a WARP surface at 96, 144 and 192 DPI, editable and
read-only, and requires no caret pixel outside the text viewport: on a partly visible bottom line, scrolled above and below the
viewport, and restored.

`TestNativeAccessibilitySelectionDelegateReplacementStopsTheFocus` has a grid's and a tree's selection delegate replace every
control while a UI Automation Select or AddToSelection runs on a row or an item, or SetFocus on a row (which selects it; a tree
item's focus selects silently): the action reports its element gone and nothing is left focused. Before the fix the grid's
own selection went on refreshing the destroyed grid, which crashed the Debug test.
`TestGridSelectionDelegateReplacementStopsTheInput` has the grid's selection delegate replace every control during a click,
a Down key and Ctrl+A. Each control that focuses itself from an
input handler gets the same test from
`RequireFocusReplacementLeavesControlAlone` (`Controls.Tests.DxUiTestHelpers.h`), whose host's focus-changed callback replaces every control
the first time that control gains the focus: a button's press, right press and `Invoke`, a toggle's and a radio button's
mnemonic, a page indicator's, a slider's and a color swatch's press, a menu bar's press and mnemonic, a tab control's tab
press, close press and End key and the removal of the tab that held the focus (the Control suite), a splitter's and a color
picker's press (EditorControls), a combo box's press, double click and context menu (ComboBox), a single-line and a
multiline text field's (TextField), and a grid's and a tree's press and double click (Grid, Tree). A handler that went on
using its destroyed control is caught by AddressSanitizer; every build checks that the replacement happened and left
nothing focused. `TestGridGroupCollapseSelectionDelegateReplacementStopsTheInput` (Grid) has the selection delegate replace
every control while a Left key or a press on a group's header collapses the group of the selected row, and
`TestGridSelectionDelegateReplacementDuringModelChangesStopsTheGrid` while `NotifyDataChanged`, `SetModel`,
`SetSelectionMode` or a checkbox toggle (Space) whose delegate removes the selected row changes the selection.

The accessibility publish that follows a selection is a reentrancy boundary of its own. With a client listening, the
Accessibility suite's `TestTreeSelectionPublishReplacement*`, `TestTreeDataChangedPublishReplacementSkipsSelectionDelegate`,
`TestGridSelectionPublishReplacement*` and `TestGridGroupSelectionPublishReplacementStopsKeyboardHandler` replace the window's
root at the first selection event that publish raises (`UiaTest::SelectionEventInterruption`): a tree's Select,
AddToSelection and RemoveFromSelection requests, press, expander, double click, context menu, release of a click on a
multi-selection, arrow key, type-ahead, Ctrl+A, multi-select change and model reconciliation, and a grid's press, double
click, Down, Ctrl+A and keyboard group collapse, each for a control that fills its window and for its twin beside a button.
The request reports the tree gone, the input stays handled, nothing is focused, captured, activated or invalidated after
the replacement, and the model change calls no selection-set delegate. Each failed against the library before its guard
(AddressSanitizer, or the result, capture or invalidation check), as did the two delegate tests above, except the release
of a click on a multi-selection, which the library already stopped; each of the fourteen guards removed on its own fails
a named test ([plan](../Plans/Done/SelectionPublishLifetime_2026-10-03.md)).

The [selection events](../UI/UI_InputAndAccessibility.md#selection-events) are the library's own, heard from the right sender (an
item or a row, and the control's element for the invalidation of a selection) by a client subscribed to the window, again for a
control that fills its window and for its twin beside a button or a label. A test step drives a change through the window's own
messages (a click with its MK_CONTROL or MK_SHIFT flags, keys with Ctrl held, which need no foreground), a UI Automation request
or the application's setters, and `UiaTest::HearSelectionEvents` returns the different selection events heard for that step once
the stream of events stopped, which the step requires to be exactly what it expects. The steps cover a single-selection tree's
click, Up and setters, its clearing and items that leave it; a grid's click, Down, Ctrl+click, Shift+click, clearing, Ctrl+A,
exactly 20 and 21 changes, rows out of view and a selected row that leaves the model; and a multi-select tree's set (selected,
added, removed, invalidated, 30 selected rows that only moved, and the items that turning multi-select off drops). In both
trees, a selected item that leaves the tree while another becomes the whole selection is heard as that item being selected,
and one that leaves without that is an invalidation. A diagnostics
hook, `DebugSetAccessibilitySelectionEventHookForTest` (`Tests/Support/Support.Tests.SelectionEventInterruption.h`), runs after each selection
event the library raises and stands for what can run while they are raised: hiding the grid, replacing the window's root or
detaching the host there must end the raising after that one event. Each of these tests failed against the library as it was
before single selections and grids raised the events (the client heard nothing, or for the multi-select tree nothing when
multi-select was turned off), and single-point mutants of the change each fail a named step. The text events of a field are the
library's own, raised by its native text-input session as the test drives it. A cell's events, which the library raises none of,
are raised by the test on the cell's element to show that they reach the client through its row. The focus change the host
announces for the item the keyboard reached needs the window to hold the foreground: the Menu suite tests it for a tree and a
grid that fill their window, and records a capability skip where no desktop is available. `test.ps1 -Interactive` runs it, with the
person's agreement (see [Interactive tests](#interactive-tests)).

The embedded suite uses the same client through `Tests/Embedded/Embedded.Tests.EmbeddedUiaBridge.h`, which plays the application: a window
whose provider hosts the window and has the view's root element for its only child, with the view's site adapted to it (the
parent of the view's root and the fragment root of every element in it are that provider) and COM threading, as the view's own
providers have. `Embedded.Tests.EmbeddedUia.h` attaches views whose only control is a Tree and a Grid to it. The client walks from the
application's element through the view's root and the control to its parts and back; hears the events the view raises when it
publishes a change (the control takes the keyboard focus the application reports); and hears the selection events the view
raises itself from `UpdateAccessibility`: a single-selection tree's click, Up, setter and clearing, a grid's click, Ctrl+click,
Shift+click, clearing and Ctrl+A, and a multi-select tree's selected, added, removed and invalidated items, with none for a
publish that changed no selection. Hiding the view or replacing its root while they are raised (the hook again) ends the raising.
The embedded host never collapses its root, so the walk and the multi-select events did not fail before the collapsed-root fix;
they hold the chain a collapsed window host's root must match and prove the client against the embedded providers.

## Interactive tests

The control suites whose contract needs real focus (`Menu`, `NativeTextInput` and the `MenuResources` and `MenuResourceScaling`
fixtures) take the person's foreground window, keyboard focus and pointer, and record a capability skip where a run cannot get them.
`DxUi.ControlTests.exe` rejects `--no-activate` for exactly these four, and `Tools/tests/Test-InteractiveMode.ps1` keeps the list in
`Tools/InteractiveRun.psm1` equal to the runner's. `test.ps1 -Interactive` runs them, with the person's agreement, under the
interactive desktop lease: `DxUi.InteractiveLease.exe` (`Tests/InteractiveLease`; its logic is `Tests/Support/Support.Tests.DesktopLease.h` and
`Tests/Support/Support.Tests.InteractiveLease.h`, which the control tests exercise without a desktop).

- **Selection.** Without `-Suites` the run is `Menu` and `NativeTextInput`; the two fixtures run when they are named. Any other name
  is refused, by name, before anything is built, so the lease holds only what needs the desktop. `-Tests` and `-TestTimeout` work as
  for any run. Every other control suite keeps `--no-activate`. Local foreground suites require `-Interactive`;
  a verified GitHub-hosted Windows job uses the hosted lease below for only its requested foreground suites.
- **Refusal.** A run refuses, before anything is built, in a CI job (`CI`, `GITHUB_ACTIONS`, `TF_BUILD` and the like are set) and in
  a process without an interactive window station (a service, a scheduled task, a remote shell). After the build the lease checks the
  session natively (`DxUi.InteractiveLease.exe --check`, which shows and takes nothing) and checks again when it is about to ask: the
  window station is the visible one, the session is not 0 and is active, the input desktop can be opened and is this process's (a
  locked screen, a secure desktop and a disconnected session fail here), no screen saver runs and the pointer position can be read.
  The reason is printed, the run produces no receipt and nothing was shown or taken.
- **After everything else.** The run does what every `test.ps1` run does before its suites (consumer advisory, tooling tests, runtime
  staging, build, the filter, watchdog and lease self-tests, the benchmark), then takes the desktop for the suites alone, so the
  watchdog contract, which bounds a hung test while the suites hold the desktop, has been proved against this executable first.
  The development machine spends about a minute and a half on that, then about a minute and a half on the lease in x64 Debug
  (`Menu` 43 s and `NativeTextInput` 16 s on 2026-09-30; 54 s and 22 s in ASan Debug), and the person's confirmation in between.
- **Asking.** The lease records the desktop, then shows a dialog that says what will happen, for about how long, and that the
  person's window, focus and pointer are restored afterwards. Its default button is Cancel, so a key pressed by accident as the dialog
  appears cannot start a takeover; Start needs a click or Alt+S. If nobody answers within two minutes the answer is Cancel: nothing
  was taken and the run exits with code 21. Ctrl+C while it asks ends the run as well.
  After the person explicitly agrees to automatic start and the time, `test.ps1 -Interactive -InteractiveAutoStart`
  MAY select an approved automatic countdown. Its visible dialog defaults to Start and starts after 30 seconds without
  a click. Cancel, Esc, closing the dialog and Ctrl+C still prevent launch. The countdown starts when the dialog opens,
  after preflight/build/benchmark work; a terminal answer MUST NOT be replaced by a later timer or button notification.
  `-InteractiveAutoStart` MUST require `-Interactive`; it does not authorize CI, hosted, locked or disconnected desktops.
  Native `--auto-start` MUST require local `--run` and a positive countdown, and MUST reject check/self-test/hosted modes
  before desktop work or result writes. Approved runs MUST recheck input-desktop availability after the countdown or an
  early clicked Start, before showing the warning or starting a child. All ordinary warning, lifetime and restoration
  requirements still apply.
- **During the run.** A banner at the top of the primary monitor, above every window and click-through, says that the tests are
  running and to keep hands off the keyboard and mouse; it also holds the foreground that the child is granted. The session-wide lease
  `Local\DxUi.InteractiveTestRun.v1` makes a second run refuse (exit code 22) instead of queueing behind the first, and the system and
  the display stay awake. Each suite is a child of its own, in a kill-on-close job, with its output in its log. The foreground is
  granted to that child alone and never to any process. Failed creation, configuration or assignment of the owned job refuses
  the still-suspended child before its entrypoint can execute. Teardown terminates only this job and its contained descendants,
  never a process chosen by name. Before job termination it captures and verifies current member handles and waits for those
  handles within one bounded teardown deadline. Job accounting reaching zero does not prove that a process handle is signaled;
  capture or wait failure fails the child result. Membership can change during capture, so this is not an atomic whole-tree
  completion barrier; kill-on-close containment also covers members created during that interval. A child that outlives its bound
  (15 minutes, or three times `-TestTimeout` when that is longer; none with `-TestTimeout 0`) ends with the watchdog's exit code, 124.
  The native self-test verifies both normal-exit and timeout descendant completion against the fixture's PID and
  creation time. Its single defensive descendant cleanup is allowed only after that identity check; source guards
  retain the direct-created-handle restriction elsewhere and the ban on process-name discovery. These source guards
  supplement the required successful behavioral self-test rather than proving process ownership by themselves.
- **Restoring.** The foreground window, then its keyboard focus, then the pointer in physical coordinates, last because activating a
  window can move it. Each is verified by reading the desktop again, never by trusting a call's result (the foreground is asked for
  three times and read back for up to a second each time), and the pointer must land exactly. This happens on every exit path: passing
  suites, a failing suite, the watchdog's 124, a hung child, a child that cannot start, a cancelled or unanswered confirmation, a
  warning that cannot be shown, and Ctrl+C or a closing console. It cannot happen if the lease process itself is killed; its job then
  ends the child. So `test.ps1` starts the lease attached to its console and never reads its output through a pipeline, which
  PowerShell would end with the lease when Ctrl+C stops the run: the lease takes the same Ctrl+C and restores the desktop while
  `test.ps1` waits for it. Windows may refuse to restore a window of a process with higher integrity than the lease (an elevated terminal
  while the lease is not elevated); the report then says `failed`, and the person's window stays where Windows left it.
- The PowerShell launcher MUST start the lease with its current FileSystem provider directory as the child working directory, and MUST
  refuse when the current location is not an existing FileSystem directory. It MUST NOT change the parent process current directory.
  This keeps repository-relative baselines and test artifacts bound to the selected checkout even when the caller's process directory
  differs from its PowerShell location.
- **Reporting.** The line `Restoration: foreground=... focus=... cursor=...` names what became of each part: `unchanged` (the run
  was unchanged when checked), `restored`, `gone` (the window closed during the run), `failed`, `skipped` (the focus of a window
  that could not be made the foreground) or `none` (nothing was recorded). The result also keeps the pointer positions, the one the
  lease captured before confirmation (`cursor.saved`) and the one observed before pointer restoration (`cursor.atExit`).
  `runMovedSomething` reports whether at least one part was successfully restored; false does not establish that the
  desktop was unchanged, because failed/skipped/unrecorded parts can also produce it. Human summaries MUST derive their
  restoration claim from all three statuses, retain failed or unverified outcomes, and avoid inferring which action
  moved the pointer from these positions alone. Exit code 0 without a result supplies no verified restoration evidence.
  A failed pointer restoration MAY include one bounded `cursor.restore.diagnostics` line with the immediate pre-set
  read, `SetPhysicalCursorPos` acceptance and immediately observed error, exact post-set readback, and clip/input/thread
  desktop observations at capture, suite exit and after restoration. The setter's `GetLastError` value is diagnostic
  context only; it does not have a documented error contract. Exact physical readback remains the restoration criterion:
  clip or desktop observations neither excuse a mismatch nor identify its cause. The parser MUST reject repeated,
  missing, unknown or malformed fields in this optional line. Older receipts without it remain readable and do not gain
  inferred diagnostics.
- **Passing.** Every suite exits 0, none records a capability skip (an interactive run exists to run what other runs skip, so a skip
  means the desktop did not provide it) and no part is `failed`. Logs and receipts carry the suffix `.interactive`
  (`.interactive.filtered` with `-Tests`), so they never replace those of the run that records the suite's skips; a receipt records the
  lease: its state, the confirmation, what became of each part, the pointer positions and the window the person had.
  Automatic-mode receipts MUST preserve native `confirmation.autoStart` and `confirmation.seconds`; `autostarted`
  identifies an expired approved countdown, while `started` identifies a clicked Start. The launcher MUST compare the
  returned mode/countdown against the request and fail mismatched or missing automatic metadata.
  Completed approved runs MUST report `started` or `autostarted`, and repeated confirmation
  or policy fields MUST fail automatic-mode validation rather than overwrite contradictory values. Historical ordinary
  receipts without these fields remain readable and establish only their original execution.

Verified GitHub-hosted Windows foreground runs MUST use the same lease's anchor, child-specific foreground grant,
bounded child lifetime and verified restoration. `test.ps1` and `DxUi.InteractiveLease.exe --run-hosted` each independently
require exact `CI=true`, `GITHUB_ACTIONS=true`, `RUNNER_ENVIRONMENT=github-hosted` and `RUNNER_OS=Windows` markers.
Native refusal precedes desktop inspection or mutation. This mode substitutes hosted-runner authorization for the
person-facing confirmation; it retains the desktop probe, mutex, warning anchor, failure/skip checks and restoration.
It does not authorize an ordinary local or self-hosted run. Hosted logs/receipts use `.hosted` and explicitly retain the
lease mode, exit code and restoration results. A child that did not launch writes a failed receipt and replaces any
stale suite log with the current launch failure. Before replacement, the wrapper MUST preserve any existing log's
exact bytes in a uniquely named `.unqualified-<id>.log` sibling, without overwriting earlier retained files. Existing
output may be stale or may have been written after child resume but before a failed foreground grant; it MUST NOT
qualify the current suite or supply its capability skips. The canonical log MUST name the current launch failure and
the separate unqualified output. A retention error MUST stop replacement before destroying the original. Missing
output creates only the current failure marker. Local interactive failures follow the same retention contract;
retained `.log` files remain included in CI log uploads. Desktop availability alone supplies no foreground permission.

Immediately before a hosted ARM64 foreground lease, `test.ps1` MAY prepare the disposable GitHub runner's
first-sign-in desktop only when the exact hosted markers and native ARM64 architecture match. The preparation
MUST inspect the current foreground window and MAY minimize it only when its process is `WWAHost` and
its class is `Windows.UI.Core.CoreWindow`. It MAY then minimize the visible top-level
`UserOOBEWindowClass` broker window that the same first-sign-in flow leaves behind, and MAY suppress
that runner user's first-sign-in privacy prompt.
It MUST NOT terminate WWAHost, UserOOBEBroker or any other independently launched process. If the target is
different or moves during inspection, it MUST leave that window alone. Preparation does not replace the lease's
warning ownership, foreground, child execution, capability-skip or restoration checks.
The lease still records and restores the foreground window and pointer. If that saved window is minimized,
it MUST NOT record the thread's `GUITHREADINFO.hwndFocus` as active keyboard focus: Windows can retain a
stale child HWND for a minimized window that cannot receive keyboard input. A visible foreground window's
focus MUST continue to be recorded, restored and verified; failed restoration remains a failed lease.

The original pre-confirmation snapshot MUST retain one bounded focus capture reason: `no-foreground`,
`no-foreground-thread`, `foreground-minimized`, `query-failed`, `query-returned-null` or `recorded`.
The first three mean the focus query was skipped; the last three distinguish query failure, successful null
focus and successful recorded focus. A failed query MUST retain its immediately read Windows error code;
success and skipped queries MUST record zero, without copying stale last-error state. These facts MUST come
from that snapshot, without a second diagnostic query or a change to the saved restoration target.
The native log and result MUST retain this reason; result keys are `focus.capture.reason` and
`focus.capture.error` (an unsigned 32-bit code, meaningful only for `query-failed`). The diagnostic adds no
window, process or thread identities. Existing raw desktop descriptions remain private evidence.
`test.ps1` MUST copy the shared diagnostic to each child's `lease.focusCapture` (`Reason`, `QueryError`),
while retaining each child's own duration. Repeated, incomplete, unknown or contradictory diagnostic fields
MUST fail result validation. Historical receipts with neither field remain readable but establish no capture
reason. A reason for `none` MUST NOT promote it to verified focus restoration or close qualification.
New completed executions MUST have every protocol field written by the native lease exactly once, including
the confirmation policy/countdown, original foreground description, focus capture diagnostic, all three
restoration states, both pointer observations and the moved flag. Unknown, repeated, malformed or missing
fields and child rows MUST fail validation; historical incomplete receipts remain readable for presentation
only. Receipt and process exits MUST agree and both MUST be zero for success. Every requested child MUST occur
exactly once in plan order with its exact name, `launched=1`, exit zero, and neither timeout nor interruption.
Both public PowerShell lease wrappers validate the result against their original `Runs` through the shared
`Get-DxUiLeaseProblems -ExpectedChildren` contract and return failures in `PolicyProblems`; consumers MUST check
that collection as well as the process exit. A completed-state prefix or a successful child JSON cannot supply
missing lease facts. Numeric codes, flags, finite nonnegative durations and physical pointer coordinates MUST
validate before conversion, without throwing away a corrupt row or overflowing during diagnostic parsing.

Foreground and pointer restoration MUST be `restored` or `unchanged`, with an original target and known original
pointer position. `gone` is a truthful observation that the target disappeared, never verified restoration.
`cursor.atExit` is the observation before restoration, so it may differ from `cursor.saved` or be unreadable;
the native restore operation separately verifies the final pointer position. Never compare that earlier
observation to the saved position as though it were a final readback.
Focus capture failures, unavailable thread identity and unknown capture facts MUST leave the run unqualified.
For `recorded` initial focus, its restoration MUST also be `restored` or `unchanged`. Only successful null-focus
capture or the deliberate minimized-foreground guard permits a truthful `none` focus state; the summary MUST
retain that limitation. A consumer requiring a complete real-focus restoration proof MUST also use
`Get-DxUiLeaseProblems -RequireRecordedFocus`; definitive absence cannot satisfy that gate.
If the native result is missing, the runner's fallback MUST keep capture metadata absent and still write
the failed child receipt under strict mode; it MUST NOT invent a capture reason or throw on missing fields.
Deterministic fake-backend, serialization, parser, presentation and child-receipt tests MUST cover these
branches, immutable capture across confirmation, visible-focus restoration and failed restoration read-back.
Native ARM64 attribution still requires a separately identified hosted observation with those fields;
a complete focus round trip requires an initially visible foreground with recorded focus.

When ordinary warning activation is refused, only this verified hosted mode MAY inject a left click on the warning's
marked activation patch. The native runner MUST recheck all exact hosted markers immediately before input, reject
held mouse buttons and active/unreadable mouse capture before pointer movement and again before button-down,
and verify that the warning owns the point before and after moving the pointer. Capture checks MUST inspect the
foreground thread as well as the lease thread: `GetCapture` alone cannot rule out another thread's capture. The warning
MUST be temporarily clipped to an opaque, nonlayered patch; `HTTRANSPARENT` alone cannot establish pass-through to another thread.
When a hosted shell window has entered the topmost band after the warning was shown, exposing that patch MAY reassert
the warning's topmost position without activation. This never substitutes for the two actual `WindowFromPoint` ownership
checks or authorizes input when another window still covers the patch.
The bounded recovery MUST attempt the matching button-up on every inserted-down path, read back dispatched
down/up messages and released button state, verify actual warning foreground, and restore/read back the original
extended style, layered alpha/color-key attributes and full window region before starting a child. A refused target
retains read-only point/hit-window/geometry/style/region/DPI diagnostics; it sends no input to that foreign window.
Failed insertion, release, activation or restoration
MUST remain a failed lease. Ordinary local activation MUST NOT use this fallback. Private-desktop and fake-operation
checks establish dispatch/cleanup contracts; only fresh hosted execution qualifies the input/foreground hand-off.

Before creating or resuming each hosted child, the runner MUST verify that its warning still owns the foreground.
Within its existing lease, the menu cursor fixture MAY promote only its owned popup
to the topmost band without activation and create an owned topmost obstruction to
exercise that setup deterministically. Create the obstruction before opening the
transient menu; do not introduce another top-level window during its active lifetime.
The native menu-bar host destruction sequence uses the shared bounded
foreground-held runner with a fresh owner, host and driver for each attempt.
Only observed foreground loss or activation refusal permits another attempt;
an activation-confirmed failure with an uninterrupted foreground is asserted once.
Popup, destruction and post-loop lifetime checks remain mandatory. Failure logs
retain activation/destruction results, elapsed time and observed foreground loss.
Failed popup exposure retains the Win32 error and before/after window-liveness
diagnostic. It MUST retain the actual `WindowFromPoint`
ownership checks and arrow/text/arrow cursor assertions. A foreign covering window
still yields the original capability diagnostic and fails an interactive run; no
foreign window may be activated, repositioned or dismissed by this fixture.
If ordinary activation is refused between children, it MAY reuse the same guarded hosted recovery as startup,
including every authorization, capture, point-ownership, balanced-input and patch-restoration check above.
Recovery MUST finish before child launch; failure leaves that child unlaunched with a failed receipt.
An already-held warning requires no input. No warning click is injected after a child resumes. Ordinary local
runs retain their existing ordinary pre-launch activation and bounded child-grant retries, without hosted input.
The native lease self-test MUST cover between-child loss/recovery, no duplicate input while held, ordinary/local
refusal, authorization loss and active capture. These checks do not replace fresh hosted native execution.

`DxUi.InteractiveLease.exe` exits 0 when every suite passed and the desktop is as it was, 1 when a suite failed, 2 for a malformed
command line, 20 when there is no interactive desktop, 21 when the confirmation was cancelled or unanswered, 22 when another run holds
the lease, 23 when the warning could not be shown (the desktop was not taken), 24 when a suite could not be started, 25 when the
suites passed but the desktop could not be given back, 26 when the run was stopped and 27 when the native result
could not be completely written/closed; `Tools/tests/Test-InteractiveMode.ps1` keeps
`Tools/InteractiveRun.psm1`'s table equal to `LeaseExit` in `Tests/Support/Support.Tests.InteractiveLease.h`.
The native writer MUST check buffered output through close and return the result-write failure even if child
execution and restoration succeeded. A partial result MUST remain unqualified when retained as failure evidence.

The `InteractiveLease` control suite (in every `test.ps1` run, with `--no-activate`) restores a desktop built of fake windows, a fake
pointer and a fake foreground, so no window is activated and no pointer moves: untouched, moved, refused, never-sticking and
closed-window foregrounds, a focus a window resets, a pointer an activation moves, and each refusal the desktop check names; and it
runs the whole lease against fake services on every path (declined, unanswered, stopped, a warning that cannot be shown, a child
that cannot start, fails or is ended by the watchdog, a desktop that cannot be restored) and requires the restoration, the release
of the session's lease and of the display after each. Its few tests of the Windows backend only read the desktop, or read a window
the test created and never showed. `DxUi.InteractiveLease.exe --self-test` proves the Windows services without anyone's desktop:
children with their logs, exit codes, bound and stop, the session's lease, and the dialog (every answer, the unanswered one included)
and the warning, which open on a private desktop that is never the input desktop. `Tools/tests/Test-InteractiveLease.ps1` runs it
with `--check` and the usage errors (`test.ps1` runs it after the build in a run that includes the `InteractiveLease` suite, and
before an interactive run takes the desktop), and `Tools/tests/Test-InteractiveMode.ps1` covers the selection, the refusals (two runs of
`test.ps1`, under a CI environment and bounded, end before anything is built), the plan and result files and that `test.ps1` reaches
the lease only through `-Interactive`. What none of them proves is the foreground hand-off on a real desktop: only an interactive run
does, and its receipts are that evidence. The six runs of 2026-09-30 ran under RedSalamander's harness and are evidence for what they
ran, not for this lease.

## Independent library workloads

The described-menu test and `FocusEventClient` use `CUIAutomation8` on a dedicated MTA thread with two-second provider connection and
three-second provider transaction timeouts. Desktop-wide subscription must not give an unrelated provider an
unbounded wait. Setup still has its separate 20-second allowance, and the expected DxUi focus events must arrive
within three seconds; a setup timeout or a missing event fails rather than skips. The described-menu test prints
its setup stage, readiness and HRESULT so a stalled call is distinct from an API failure. Test-window creation
failures print their Win32 error before ending the run.

The PowerShell desktop lease wrapper streams executable progress to the host separately from its structured
return value. Successful and failed children retain their exit codes and result data even when the executable
prints restoration diagnostics.

The complex benchmark uses the same synthetic scene as `DxUi.EmbeddedControls.exe --complex-ui`, with no application
services, settings or checkout. EmbeddedTests covers the sample's slider/progress preview and cancellation binding.
Measurements include the scene, benchmark and graphics-helper hashes. Changed fixture identities cannot establish
before/after library regressions. Consumer adoption evidence is owned by its repository; standalone library receipts
live under Measurements and are linked from docs. The external-consumer check renders both sample modes.


Application text-service tests exercise the production COM store with a bounded fake application adapter:
initial insertion before composition start, changed composition ranges, one final commit, cancellation, callback
disconnection, replacement focus, stale revisions, backward/read-only selection, negative screen coordinates,
clipping, text capacity, nested synchronous rejection and deferred asynchronous lock coalescing. A test-owned
window verifies real TSF document attachment and teardown on an explicit STA. Clipboard tests use private memory,
cover failed-copy cut, stale paste, policy, malformed UTF-16, terminators and the embedded edit capacity.
The production Windows transport is exercised through private clipboard ownership calls with real WIL-owned
HGLOBAL allocations: native Grid copy and TextField paste/cut at 65,535/65,536/65,537/100,000 UTF-16 units, checked
allocation arithmetic, allocation/ownership/publication failure, and one open attempt under contention. Large
valid native payloads must still be rejected by the embedded service without changing the document. The control runner and
its clipboard setup/read helpers share that private backend; system clipboard acceptance is a separate manual check.

Foreground fixtures that create a witness on another thread MUST publish creation readiness or its immediate
registration/creation error before requesting activation. Their readiness wait services synchronous sent messages
without draining queued probes or input, under its original absolute deadline; readiness published after that
deadline fails. Reacquire the owner after pumping client/witness preparation, before authorizing the transfer.
Keep deliberate witness transfers separate from unexpected foreground losses without erasing total loss history.
A held attempt whose behavior predicate fails MUST fail immediately; only setup refusal or observed external
interference uses the existing bounded-attempt policy. These witnesses and their shared focus-event client wait
for actual kernel thread termination while servicing required callbacks; a worker-body completion flag does not
establish completed COM cleanup.
Bounded setup diagnostics retain the failing stage and HRESULT or documented Windows error; they do not add
requests, retries or deadline extensions. A passing repeat does not establish the cause of an earlier failure.

The public text-service sample is also copied into the relocated exact-pin consumer fixture and executed with
--text-input --output. It checks Unicode paste using an injected private clipboard, a real TSF document attachment
on a hidden application-owned window, and revision-checked geometry; it then saves text-consumer.png. This extends
public compilation/link/render proof without changing the user's clipboard or claiming real IME interaction.
Embedded tests cover missing/dirty/stale geometry, 144-DPI DIP output and cancellation before device-loss draft
capture. Native text tests cover insertion flags, capacity prediction, staged NOLAYOUT, prepared notification,
and sink callbacks releasing the final caller reference. The initial optional sample capture is visually reviewed.

## Performance fixtures

Performance evidence for the [performance and motion plan](../Plans/Done/PerformanceAndMotion_2026-11-13.md) runs on
the fixtures `FX1`-`FX14`. Each fixture MUST be defined exactly once, in its own header
`Tests/Embedded/Embedded.Tests.PerformanceFixtureFx<N>.h`, as a `Definition` (id, title, scenario, budgets it proves,
hosts, size and DPI variants, named phases of steps, timed phase, scene sources) and a `Scenario` (build and step), and
listed once in `Embedded.Tests.PerformanceFixtureCatalog.h`. A fixture declared by the plan but not yet built carries no
create function: runners skip it and the receipt command refuses it, so the catalog never claims a fixture it cannot run.
The counter and memory receipt, the hardware timing harness (`performance-timing.ps1 -Fixture FX<N>[@variant]`), the
determinism gate, the incremental-versus-fresh oracle and item gate tests MUST run that definition rather than a
parallel copy of the scene. A fixture header compiles in both test executables and depends only on DxUi and the model.

A step is one action followed by exactly one frame, except in a fixture that declares `settlePreparation`, whose
embedded steps repeat the frame until the host needs no further cooperative preparation. An embedded frame ends with a
flush of the immediate context, as an application's present does, so a software adapter does not hold every frame's
queued work. Steps MUST be deterministic: no real clock (time comes from the
fixture clock, `HostPort::AdvanceTime`), no sleep, no randomness and no dependence on other processes. Every W0.1 work
counter is recorded per step and summarized per phase; the embedded runner adds the C++ allocation sink and the W0.3
memory fields (live tracked bytes from the scene build, retained-resource statistics, process memory, video memory on
hardware, hidden residency), the retained-cache rows and every `G13` memory budget line (W9.1; see
[memory metrics](../Core/Core_PerformanceAndResources.md#g13-budget-lines)). Both runners add a heap walk to each memory
sample (W9.5, `Tests/Support/Support.Tests.HeapWalk.h`; see
[heap retention](../Core/Core_PerformanceAndResources.md#heap-retention)), taken after the run's resource tracker was
swept, with the walk taken before the sweep beside each phase sample. Ordinary samples lock and walk the process heap.
A test may additionally supply a private serialized heap it owns. The probe lists other heaps in `skipped` and leaves their
bytes out of its figures. Low-fragmentation compatibility is diagnostic because the hosted ARM64 replay reported it for a
heap created with `HEAP_NO_SERIALIZE`. Each admitted heap's query, lock, walk and unlock run under a
structured exception handler that catches access faults, and each walk is bounded: a heap whose query, lock or walk faults
(one destroyed under the walk) or whose walk does not end is counted in `faulted` or `bounded`, its figures are dropped,
its lock is released if it was taken, and the other heaps are still walked. The probe's test raises an access violation in
the middle of the walk of a locked heap of its own and shows exactly that. It also checks that the same private heap is skipped
until its owner supplies the handle. What the probe guarantees: the figures of a
walked heap are those of a heap no other thread changed during its walk, and every listed heap is walked, skipped, faulted
or bounded, which each sample states. What it does not: bytes in a skipped heap are in no figure, so a receipt states the
heaps skipped beside every figure; a heap destroyed while it is walked may be read without a fault (its memory reused);
and a heap the system's own heap code finds corrupt ends the process by its fail-fast report, which no handler catches.
Like private bytes and working set, the heap figures
are advisory: the determinism gate never compares them and no counted field depends on them. Warm-up phases settle process
first-use state; they are recorded but not compared.

The W9.5 heap retention gate is judged on the hardware adapter (the developer's decision of 30 November 2026): clause 1 (the
growth of free-but-committed heap bytes after warm-up on `FX9` and `FX3`, 2 MB), the second hide (1 MB) and the idle native
window (at most 10 MB, 10,000,000 B, private above its device stack at 1080p, by the developer's decision of 2 December 2026;
9 MB from 30 November until then). WARP's figures are printed and recorded with the words "recorded, not judged" and carry no
verdict. Those three memory figures are printed verdicts, met or NOT MET, and never fail a suite test: on a shared machine
their margins are 1 % to 25 % of the bounds. What fails a test, the judged receipt command and the suite's gate check is a measurement that is not valid: a heap that
faulted, was bounded or whose walk failed in any walk of the run (the walks taken between two samples included), a change of
the set of skipped heaps during a run, more heaps than the probe lists, or a debugger attached to the process
(`IsDebuggerPresent`).

The determinism gate runs every built fixture twice on each of its hosts at every WARP variant (the embedded host in
the Embedded suite, the window host in the Rendering suite) except a variant declared receipt-only: a full-size scene too
heavy for the ordinary suites, which receipts and the timing harness run and whose consecutive receipt runs are compared
when it is recorded. Every built fixture keeps at least its default variant in the gate and fails with the fixture, variant, host, phase, step and
counter of the first difference. A nondeterministic counter is a defect of the fixture or of the library, never a
reason to exclude the counter.

A step's counters MUST NOT depend on load or on other processes. The window runner therefore drives time only through
the fixture clock (no `WM_TIMER` is dispatched), drains only the messages the host posted to itself and paints with
`UpdateWindow`; it answers every message another thread sends to the fixture window (UI Automation `WM_GETOBJECT`,
setting and theme broadcasts) with `DefWindowProc` without the host, and pins the accessibility build gate to a listening
client for the run, so a desktop client can neither publish a snapshot in the middle of a step nor change whether the
host publishes. Library work that is asynchronous by design (a thread-pool delivery) is completed through a test seam at
a fixed point of the step. When the gate fails it reports, for the differing step and the one before it, every differing
counter and the window messages, ticks, snapshot builds and frame-schedule state present in one run and not the other.
A difference is resolved at its source: a real-time or message-queue leak in the runner, a missing delivery seam, or a
reported library defect when the same inputs produce different work. Retries, counter tolerances and skipped fixtures
are not permitted. The same rule holds for gallery captures: two captures of one sheet in one process MUST be equal
pixel for pixel, and a failure names the differing rectangle and tiles and retains both crops under `.build`.

`performance-fixtures.ps1` writes a fixture's receipt under `Measurements/PerformanceAndMotion_2026-11-13/<FX>/` with
provenance (source commit and dirty flag, build profile, compiler, OS build, adapter and driver or WARP version, display
refresh rates, power plan, host-idle observation, executable and input hashes) and regenerates that directory's README.
It records machine state and never changes it, and it never replaces an existing receipt without `-Replace`. Timing
fields MUST say "not measured" unless they come from a `performance-timing.ps1` calibration or comparison on a hardware
adapter in a quiet window; WARP receipts are counts and memory only. A plan measurement that is real time by nature, such
as `FX13`'s cold start to the first presented frame, is a receipt-only command beside the definition: it reuses the
fixture's scene, stays outside the determinism gate, and its receipt states that it is not a verdict. The fixture-author guide is in
[the test guide](../../Tests/README.md#performance-fixtures).

A fixture whose scene takes the foreground is declared `Definition::interactiveOnly`: only the interactive run executes
it. `FX4` (menus) is one, by the developer's decision of 14 November 2026, because a menu session activates and focuses
its popup, takes capture and shows DWM's backdrop of real screen pixels (W5.12), and menu measurement needs real foreground interaction (see
[interactive tests](#interactive-tests)). Such a fixture has no `Scenario`; its own runner in `DxUi.ControlTests.exe`
records the same per-step counters and receipt. Both determinism gates, both executables' ordinary receipt commands,
`performance-fixtures.ps1` without `-Interactive` and the timing harness MUST skip it with `<id>: interactive, not run`,
never fail on it and never open its windows. Its determinism gate is a test of the `Menu` suite, so it runs only under
`test.ps1 -Interactive`; its receipt is `performance-fixtures.ps1 -Fixture FX4 -Interactive`, one child of the interactive
desktop lease with the lease's refusals (a CI job, no interactive window station, no lease executable, no desktop). The
runner MUST fail without a receipt when activation was blocked (the application window does not take the foreground, or a
popup is 1 by 1 pixels, differs from its layout rectangle or lacks the foreground, focus or capture) or when the person's
input reached the menu, and it never moves the pointer.
## Scoped iteration and qualification

Active native test sources, helpers, fixtures and seams MUST use `<Component>.Tests.Something.h/.cpp`, with the actual component context (`Controls`, `Support`, `Embedded`, etc.). Use the actual component name in every entry. `Tests/native-test-files.json` owns active membership. Historical archived harnesses and sealed reproduction inputs keep their original identity; they do not define new source naming. Rename project entries, includes, current inventories and callers together. DxUi historical source/test origins retain their original identities and map to current paths separately.

Git path discovery and changed-path aggregation MUST preserve exact path identity with ordinal, case-sensitive deduplication and ordering, regardless of the host filesystem's case behavior. Scope-pattern matching remains intentionally case-insensitive.

`Test-Changes.ps1` is the ordinary iteration entrypoint. Its default is affected coverage, including committed changes since a local merge base and independent staged, unstaged, deletion, rename-side and untracked discovery. No ref is fetched. Unknown executable inputs widen coverage; prose alone does not require native tests. Explanations name paths, consumers and fallback reasons. Explicit selectors reject unknown scopes. Affected, filtered and environment-reduced coverage MUST NOT be reported as a full repository pass.

The version 2 manifest owns the suite mappings, native inventory, independent Tooling and Format
commands, instrumentation variables, profile images and interactive obligations. The pinned engine
owns planning, receipts, the profile lease and the local iteration baseline. The baseline is reusable
for 24 hours after an ordinary successful affected run, with identical profile, environment and Git
identity. It retains ordinal Git paths, working-tree byte hashes and index metadata. An explicit base
or scope, Full, PrePush, Force, instrumentation and hosted execution always use their stated scope.
Only ordinary affected success without capability skips can advance the baseline. Changed profile
artifacts select every scope. A run with work revokes its previous baseline before execution.
Foreground obligations are listed from the cumulative branch changes and require a separate run.

Markdown in Tests/Data or Tests/Fixtures is runtime input, including a file named README.md. Unknown
Markdown beside implementation uses the matching executable scope or conservative fallback. The
manifest classifies owned guidance, documentation and archived measurements as prose.

An independent scope may reuse its exact successful receipt across profiles. A native scope requires
the matching scoped receipt and a successful suite report with no capability skips. The runner
archives prior reports before invoking suites and requires fresh reports from that invocation.
Instrumentation suppresses ordinary reuse and publication. Changed inputs, invalid receipts, failure,
interruption and capability skips cannot grant a new reusable success. Tooling fixtures restore the
distinction between unset, empty and nonempty environment values.

For any selected native scope the shared runner builds the whole profile first, then invokes the
required noninteractive suites. Its build receipt binds classified compiled source, options,
environment and profile outputs. The direct native build and test commands separately attest the
selected platform's installed vcpkg content and metadata, evaluated compiler and SDK, native project
coverage and complete profile outputs as specified by [Toolchain and consumer integration](../Build/Build_ToolchainAndConsumption.md#selected-native-target-builds).
Those checks govern direct SkipBuild and the actual suite process. The shared runner holds the same
profile lease across its build and test children. Paired performance studies require their own
source and toolchain evidence.

Use the following commands for six-profile accounting and for a full single-profile run.

```powershell
./Test-Changes.ps1 -Mode PrePush -Explain
./Test-Changes.ps1 -Mode PrePush
./Test-Changes.ps1 -Mode Full -Platform x64 -Configuration Release
```

PrePush runs the three x64 profiles locally and builds the three ARM64 profiles. Native ARM64
runtime evidence requires a matching host and separate Release qualification. Main qualification
retains the full native test adapter, consumer and hosted foreground suites. Compiler-free PR
checks cover static policy and validation. Interactive obligations require their own authorized
desktop evidence.

On 11 October 2026 the developer requested merging the completed S0-S2 library implementation while retaining
S3-S7 and unfinished qualification in indexed WIP. This implementation-only decision permits normal PR integration
after current-source functional, build, tooling and synthetic-consumer results are reviewed. Existing unqualified
performance-policy findings and verified ARM64 foreground refusals before input remain failed/incomplete qualification,
never `ci-gate` success. This decision does not accept measured degradation or authorize other failed correctness,
sanitizer, provenance or deterministic-resource checks. Performance/policy, native ARM64 foreground, physical device/input
and consumer adoption stay open in [the qualification plan](../Plans/Done/ConsumerUiQualification_2026-10-11.md).
Ordinary qualification and main/release acceptance requirements remain unchanged.

`Test-Changes.ps1` prints `INTERACTIVE_NOT_RUN` for the menu, native text-input and menu-resource suites affected by changed sources. Full/PrePush accounting lists those separate suites as well. Run them only through `test.ps1 -Interactive` after the person at the desktop agrees to the time; a noninteractive result or capability allowance does not close that gate.

Each explicit foreground batch enters the shared engine's
`Invoke-CiInteractiveDesktopOperation` with `RequiresInteractiveDesktop=true`
before its existing local or hosted native lease. Root's existing session mutex
precedes the native DxUi mutex, coordinating canonical cross-project callers.
The native harness still owns consent, warning, watchdog and exact foreground,
keyboard-focus and cursor restoration. Missing or gone targets remain failures.
Ordinary noninteractive batches acquire no session admission. Actual call-branch
controls record both native routes without input; the shared engine separately
tests real uniquely named mutexes and exception/recovery behavior.

RedSalamander defers only entries whose complete portable entry contracts equal the PR plan, retaining writers, in-product cases and extra scenarios locally. Its `-NonInteractive` option omits focus-taking entries and records incomplete coverage; it cannot alter an exact Resume. DxUi foreground suites remain explicit `test.ps1 -Interactive` work after agreement to the time. Noninteractive iteration and CI do not claim those manual gates. No screenshot or desktop automation is introduced.

`Tests/test-scopes.json` owns the standalone scope and verified PR-profile mapping; RedSalamander's `Tools/validation-impact.json` and canonical plan continue to own its affected execution. Specific standalone test-source rules use their semantic entry tags, while common support and unknown paths retain conservative fan-out. New source/build/runtime/runner dependencies must extend the relevant manifest and focused regression coverage.

Rich Markdown math, diagram, semantic-document and retained editor implementation changes select `EditorControls`,
`Embedded` and `Accessibility` together. Their focused support headers and generators retain the same integration
consumers; public rich-text header changes also select accessibility. `Tools/tests/Test-ScopedTesting.ps1` independently
checks the affected path mapping, including the owned math compatibility corpus, without widening those known
paths to every suite. This selection remains affected evidence rather than whole-repository qualification.

CI invokes explicit full gates rather than the affected default. The forthcoming PR executes its candidate workflow; a reviewed local workflow digest and the enabled GitHub workflow gate delegation. Workflow edits invalidate that digest until the scope contract is reviewed and updated. RedXe's independent Windows tooling/skill tests execute once in its tooling job. DxUi's tooling has one Windows host qualification and one Linux portability qualification; its MSBuild-only staging fixture executes once on Windows; native runner/watchdog checks stay profile-specific. RedSalamander schedules skip unchanged commits only after successful matching workflow history; manual dispatch and unreadable/failed history execute. Hosted timing investigations still use paired, fixture-matched resource evidence; cached historical observations are not new measurements.

PR delegation MUST account for conditional workflow jobs. DxUi uses the existing NativeScope contract to keep native obligations local when a documentation-only PR skips native CI; always-running Windows/Linux tooling remains covered. Native success identities exclude validator prose while tooling identities include it.


## Test-run retention

[Generated test-run evidence](Testing_RunEvidence.md) owns completed, failed and interrupted run storage, verification and CI collection.

Release ControlTests explicitly enables identical-code folding for the private
posted-payload regression and requires runtime equality of two identical deleter
addresses. Wrong-type Take and Reclaim must still reject and preserve the genuine
payload; correct Take/Reclaim and window drain destroy it exactly once. Debug and
ASan retain those ownership checks without requiring folding. This test-only link
setting does not alter the library, benchmark or consumer linker policies.

The modal timer-ID collision fixture establishes on-screen owner geometry and verified foreground activation before starting either timer. It requires observed popup entry before dispatch assertions. Its independent popup-relative fallback and existing dispatch/dismissal assertions remain mandatory; setup failure is a failure, not a capability skip.

Sent-cancellation menu fixtures pump activation delivery and discard preceding queued mouse input before each popup, then require the owner to remain foreground and focused. Missing popups remain failures, with terminal owner diagnostics; the four sent messages and their existing bounds are unchanged.

PrePush validates changelog state for the candidate commit. Uncommitted, staged or untracked `CHANGELOG.md` or `Changes/` inputs are refused until committed or restored; other dirty source inputs retain their local testing obligations. Explain remains read-only and does not claim a passed gate.

The tooling roster runs each script in a bounded isolated PowerShell child with a fresh native exit status, retains its output, reports both nonzero status and thrown failures, and still runs its remaining scripts. A changelog fold reports each skipped duplicate fragment name while retaining retry idempotence.

Descendant timeout fixtures MUST admit the child/holder relationship before asserting descendant survival or
pipe-drain behavior. Their startup allowance is separate from the unchanged post-exit drain budget. Cover a
deliberately delayed parent, retain the original child diagnostics if holder identity is absent, verify the held
PID and native creation identity, and release that exact holder cooperatively. Fixture startup allowances do
not change the production measurement deadline or authorize terminating independent processes.

The relocated native-module consumer driver emits one machine-readable record of the probes it actually executed and passed. Its owner accepts exactly one well-formed record only with process exit zero and the complete expected twelve successes; missing, duplicated, malformed, partial or inconsistent counts fail. The final consumer receipt copies those observed counts and the completed negative-check count from its progress ledger; completion validates their agreement. A driver success or a hard-coded expected cardinality alone is not an observed-count receipt.

Failure-policy consumer qualification additionally requires the two internally handled native calls, all sixteen
fatal original-context/dump probes and two DLL callback-epilogue checks. The latter subscribe through the canonical
real UIA client to an owned non-activating native host, trigger actual queued structure delivery and park that worker
after its target/failure scope releases. The process owner drains UIA and detaches registration while its STA remains
alive. Dropping the owner's DLL reference must leave the image mapped while the gate is still active; releasing the
gate and verification reference must permit actual unload. The active witness resets on worker exit, so an expired
twenty-second gate cannot establish the pin proof. Gate handles outlive every holder, and uncertain retirement
fails through the live process reporter. These diagnostic hooks are internal fixture seams, not new consumer APIs.

The owned native-module driver configures the canonical no-dialog failure routing before installing its host.
Each fatal child signals a borrowed diagnostic event immediately before fail-fast; the parent records that witness
and monotonic setup/wait durations. The witness proves reaching that call site, not OS completion. A thirty-second
timeout remains a failed probe and attempts a separate live-child hang dump before closing its owned job. This
diagnostic never overwrites the original exception dump or turns a timed-out process into a pass. Its additional
capture time and result are recorded separately. Capture runs on an owned worker with a five-second bound;
failure to finish terminates the parent with its diagnostic context and borrowed handles still alive, rather than
returning while the worker can use them.

`Support.Tests.ChildCrashCapture.h` owns the shared child-output and live-hang capture. Parent drivers use
`STARTUPINFOEX` with an explicit allowlist containing only their owned stdin/stdout/stderr handles. Output files
use `CREATE_NEW`. Generic fatal-child diagnostics retain the child PID, wait, exit, elapsed time, witness values
and output paths, and attempt a separate bounded hang dump before closing a timed-out child's owned job.

The actual impossible throwing-new request proves the C++ new-handler route in ordinary Debug/Release. MSVC
ASan instead owns an allocator-fatal report for that request. Its child receives a short `ASAN_SAVE_DUMPS`
filename in its unique owned working directory and owned fallback temp paths, without changing the parent
environment or replacing sanitizer callbacks. The exact expected file must be verified; a runtime-truncated
absolute name or another emitted path is not a qualifying dump.
Acceptance requires the real trigger/thread witness, terminal exit, sanitizer out-of-memory output, exact saved
dump, its native exception/thread context and matching-image/PDB unwind to `NewHandlerOrigin`. It must not produce
or claim a DxUi host failure record. This is a separate profile result, never a simulated new-handler call.

Dump reading rejects a zero data RVA before adding an address offset. A thread-stack descriptor without file data
falls through to the valid Memory64 stream; a zero Memory64 base cannot become a plausible offset after earlier
ranges. A synthetic fixture covers the positive fallback, nonzero in-range offsets, a zero base and missing data.

The native root-child batch failure fixture explicitly includes a pending CPU-preparation turn. That turn consumes
neither the injected flush failure nor a presentation. A bounded sequence of directed native paints stops at the
first admitted batch before checking its exact flush/presentation counters, so a failed frame's later retry cannot
hide the failure. The subsequent retry and EndDraw-failure checks retain their original exact counter assertions.

## Scoped parallel execution

Test-Changes accepts -ParallelSuites (1–8, default 1), forwards it only to native execution and binds it into native result identity before and after execution. Ordinary test.ps1 calls retain affected routing when this option is present. The hosted Release adapter explicitly selects two ordinary workers; public/local defaults and Debug/ASan diagnostics remain serial. Native architecture acceptance is recorded per actual campaign, while a controlled serial/concurrent performance comparison remains a separate gate. Performance/preflight and foreground lease execution remain serial. Changing the limit invalidates native result reuse; coverage and failure handling are unchanged.

Local native filter/watchdog preflight may reuse an exact successful receipt for at most 24 hours. Identity covers the complete executable source closure (native harness files outside Tools included), installed dependency bytes, profile artifacts, environment and the actual PowerShell host binary. Verification rechecks identity before publishing success and revokes prior success before a fresh attempt. Instrumented attempts cannot publish a reusable result. Full and hosted qualification always execute these probes freshly. Desktop availability, interactive lease checks, performance campaigns and product suites retain their existing execution contracts.
