# Window hosting

Status: normative intended contract
Last reviewed: 2026-11-07

The [C++ failure policy](../Core/Core_FailureHandling.md) governs allocation, callback and paint failures.
API 5 implements that protocol. Source-specific qualification is recorded with the
[failure policy](../Core/Core_FailureHandling.md); earlier functional receipts do not prove the new host fatal/dump contract.

The application may report known occlusion through
`ControlHost::SetNativePresentationVisible(false)` on the attachment owner thread.
The signal defaults to true for each attachment. False immediately stops the host's
animation wakes, holds its frame schedule (later requests join it) and suppresses native
invalidation, preparation and rendering, including explicit initial frames.
Restoring true requests a full frame and resumes the held schedule without
activating the window. It changes presentation only, preserving the logical tree,
input, source and accessibility state. The method returns S_FALSE for an unchanged
signal, E_UNEXPECTED for an unattached or embedded host and RPC_E_WRONG_THREAD for
a different caller thread. Embedded applications retain `EmbeddedHost::SetVisible`.

The application owns the visibility decision and its event source; DxUi installs
no global window hooks and does not poll other windows. Both native presentation
modes use flip-model swap chains, for which DXGI_STATUS_OCCLUDED is not a usable occlusion signal. The historical proposal to infer arbitrary window coverage
from Present or DXGI occlusion notifications is not this contract; see
[Microsoft's status documentation](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/dxgi-status).
This is measured on the Windows 11 baseline: on 25H2, flip-sequential and flip-discard swap chains returned `S_OK`
from `Present` and from `DXGI_PRESENT_TEST` while their window was shown, minimized, cloaked, hidden, or covered by
a child or another window, while a blt-model control returned `DXGI_STATUS_OCCLUDED` when minimized; RedXe records
the status arriving when one of its own native child windows covered its swap chain
([flip-model occlusion record](../../Measurements/FlipModelOcclusion_2026-11-19/README.md)). This holds for every
Direct3D host in the RedSalamanders applications, not only for DxUi.

Implemented capabilities are listed in [capabilities.json](../../capabilities.json); requirements for pending
targets are acceptance contracts, not claims of current support.

The WindowHost adapter owns HWND integration and its own swap-chain presentation only in window-host mode.
It uses the same retained control implementation as embedded mode, with a separate scheduling/presentation adapter.
Device loss, resize, zero-size suspension, DPI, focus and teardown have explicit contracts and regression tests.
For a child-HWND attachment, the application MUST forward ancestor position
changes after movement through `NotifyTextInputLayoutChanged(GetFocusControl())`
on the attachment owner thread. A parent's move does not deliver the child's
`WM_MOVE`, but changes the screen coordinates exposed to text services. DxUi
does not hook ancestors; the public notification ignores a control that is not
the active text-input owner. Documented forwarding does not by itself qualify
physical IME candidate-window placement.
Its message/timer/animation resources stop or quiesce when hidden and are destroyed by their owning runtime.
Diagnostic bitmap capture stages the completed frame after EndDraw and does not present it ([frame pacing](#frame-pacing)).
The one-argument capture keeps refusing hidden hosts; an explicit `allowHidden` overload supports owned,
deterministic harness capture without showing, activating or reading the desktop. Consecutive captures must
reflect current control state on their first frame, including caption hover at simulated DPI.
Changing non-text logical focus on a hidden or zero-size host never activates its HWND; visible, positively sized
hosts retain the requested native-transfer policy. See the [input contract](../UI/UI_InputAndAccessibility.md).
The wheel message supplies its Shift, Control and primary-button state. The host takes Alt from its focused
native input queue or from its own modifier state when it has no native focus. Hidden fixtures can deliver
both wheel and key messages to their owned host without changing desktop keyboard state.

The window host chooses its text antialias mode from the user's font-smoothing setting and binds its monitor's DirectWrite
rendering parameters. `WM_SETTINGCHANGE` re-reads the setting (one existing case also refreshes wheel lines) and repaints
when the text state changed; `WM_DPICHANGED`, `WM_DPICHANGED_AFTERPARENT` and a `WM_MOVE` onto another monitor read the
parameters again. A changed text state applies to a full frame. Rules and measurements are in
[theme and typography](../UI/UI_ThemeAndTypography.md#text-antialiasing-and-rendering-parameters).

A control Tick result requests continued scheduling, independently of pixel invalidation. The native animation
dispatcher does not invalidate the window merely because a control needs another tick. Controls explicitly
invalidate visual changes, including completion; focused editors repaint when the caret blink phase changes.

### Frame schedule

Status: implemented (performance and motion plan item W3.1, 14 November 2026) for both hosts.

Each `ControlHost` keeps one schedule of per-control requests and ticks only the controls holding a due request; no
wake walks the tree. A request is `Continuous` (`RequestAnimation(control)`: the next frame, and every frame while the
control's `Tick` returns true), `Deadline` (`RequestAnimationAt(control, dueTickMs)`: one `Tick` when the animation clock
reaches the time, nothing before) or `Once` (one tick on the next frame; the rich editor restarts its caret blink with it; a deadline already passed is due at the next wake). A control holds at most one
request: every frame wins over the next frame, which wins over a deadline, and a new deadline replaces the previous one; `CancelAnimation(control)` withdraws it. Whatever a scheduled `Tick` returns, true asks
for the next frame. The tooltip layer waits for deadlines of its own ([tooltip deadlines](#tooltip-deadlines)). Every library control asks for its own ticks:
transitions, phase loops and scrolling (`Button`, `ProgressBar`, `ThroughputGraph`, `Slider`, `PageHost`, `Tree`,
`Grid`, scrollbars, the menu popup's slider, the rich editor's middle-button scrolling) request `Continuous`; the carets
of `TextField`, editable `ComboBox` and `RichTextEditor` hold one `Deadline` per phase flip, armed by the host's caret
clock (below), and none on blur.

Compatibility: `RequestAnimation()` without a control, and an embedded root installation (one discovery tick), tick
every visible control once (`Panel` and `PageHost` leave their children to that walk while the host dispatches); each
control whose `Tick` returns true then holds a `Continuous` request of its own. A derived control should call
`RequestAnimation(*this)` or `RequestAnimationAt(*this, due)` instead. `Panel::Tick` and `PageHost::Tick` called directly
still walk their children. Work counters separate the two walks (`tickLegacyTreeWalks`, `tickDiscoveryWalks`); the
library's own controls never cause a legacy walk.

Native wakes: one dispatcher per UI thread runs one periodic timer at the existing cadence only while some host of the
thread holds a `Continuous` request and is not paced (a paced host takes its every-frame wakes from its swap chain; see
[frame pacing](#frame-pacing)), otherwise one `SetCoalescableTimer`
one-shot for the earliest deadline across the thread's hosts, armed one system tick late so its wake sees the deadline
due, and nothing when nothing waits. A deadline wake ticks the due controls and renders only if one invalidated. The
first periodic tick after idle starts the timeline at the real time it runs; no phantom frame is added. Every wake and
every deadline uses one monotonic clock (`GetAnimationTickMs`): the periodic timeline while the periodic timer runs,
otherwise uptime less what the timeline lost to its hitch clamp, so starting or stopping the periodic timer never moves
the clock and a caret keeps its phase. A minimized or `SetNativePresentationVisible(false)` host holds its schedule,
`Continuous` requests included, and receives no wakes; a host whose own window is hidden (or in a `WM_SETREDRAW` FALSE
block) stops after at most one wake that observes it. Any sign that it is visible again resumes it: `WM_SHOWWINDOW`,
`WM_SIZE` restored, `WM_WINDOWPOSCHANGED` with `SWP_SHOWWINDOW`, `WM_SETREDRAW` TRUE, a `WM_PAINT`, or any change to its
schedule made while it is visible. A host hidden only through an ancestor (a minimized top-level, a hidden parent, a
parent's redraw block) receives none of these, so while it holds requests it looks once a second whether it is visible
again, ticking nothing meanwhile. On show, deadlines that came due meanwhile fire once at the first wake. A host hidden
by one of its own `Tick`s holds what that wake had not yet done.

A hidden control, or a control below a hidden one, keeps its request: it is neither ticked nor counted in the next wake
(it costs no wake) until it is shown, and from its show it is ticked again, so a transition left part-way lands or
resumes with no further input; a library control's visual motion is ticked before the frame that shows it paints, and is
also held while it is outside every viewport ([unseen motion](#unseen-motion)). A control that leaves a host while holding a request is ticked once by the host it joins.
One wake ticks a control at most once (a control the compatibility walk ticked is not ticked again for its request); a
control cancelled, forgotten or moved earlier in the same wake is not ticked, and a control cancelled or moved during
its own `Tick` does not re-arm by returning true. A `Tick` that runs a modal loop gets the dispatcher's nested wakes
refused (about one per periodic interval) until it returns. `Tick` called on a control that is in no host, or in another
host, requests nothing. Schedule calls (`RequestAnimation`, `RequestAnimationAt`, `CancelAnimation`) belong to the
attachment's owner thread: from another thread they change nothing and set `ERROR_INVALID_THREAD_ID`.

Lifetime: a request keeps the control's address beside its lifetime token and is used only while the token is alive
and the control still names the host. `ForgetControl` removes a control's request when it leaves the host (removal,
move to another host, root replacement), including from the snapshot of a wake in progress; detaching or closing a host
(a popup) drops its schedule. A wake works on a snapshot, so a `Tick` may re-arm, remove itself, a
sibling or the root, hide or destroy its host; a host destroyed or detached during its wake is not touched again.
Hover, capture and double-click observers remain pruned by the existing interaction-state validation before dispatch,
which addresses them only by comparison and lifetime token.

Embedded hosting owns no timer: the schedule is published as the view's
[animation request](Rendering_EmbeddedD3D11.md) (`None`, `Continuous` or a `Deadline` on the application's clock,
API revision 6), and `AdvanceAnimation` ticks only the due requests. The clock rules of the [embedded contract](Rendering_EmbeddedD3D11.md) are unchanged; a hidden view holds
its requests on a timeline that does not count the hidden time. When the schedule empties outside a wake (a blurred
caret, a cancelled or forgotten request), the next request is a new start: it wakes the application and the next
advance sets the timeline's baseline instead of counting the idle time.

### Unseen motion

Status: implemented (performance and motion plan item W3.4, 25 November 2026) for both hosts.

Motion nobody can see costs no frames. A library control's pure visual motion is a tagged request of the
[frame schedule](#frame-schedule): a transition names the time it settles, a loop never settles. Tagged, on both hosts:
the indeterminate `ProgressBar` (a loop), `Slider` value and hover, press and touch transitions, `ThroughputGraph` value
transitions, the hover and focus transitions and the disclosure chevron of `Button`, `Toggle`, `Checkbox` and
`RadioButton`, `Tree` chevrons and expansion slides, `Grid` spinners, busy headers and sort glyph (a loop), and the
scrollbar transitions of `Tree` and `Grid`. Only an exact library class is tagged (a derived class may override `Tick`), and
only a `Tick` that changes pixels and runs no application code: model reads that the control's `Paint` also makes are the
one exception (`Grid`). Each tagged class states its own motion: whether it loops, and when the transition it has in flight
settles. The schedule asks it whenever a `Tick` of it asks for more, at a wake and in the compatibility walk of the whole tree
(an anonymous `RequestAnimation()`, an embedded root's discovery tick), so such a walk never turns tagged motion into a
plain request: a tree installed with `SetRoot` holds its unseen motion from its first advance, and a held control stays
held. Untagged, and ticked as before whether seen or not: application controls, `PageHost` slides (the
slide's end destroys the outgoing page, application controls included), carets (their [clock](#caret-clock) is unchanged),
the rich editor's middle-button scrolling (it moves content and calls back), the menu popup's slider and the tooltip layer
(its fade lands when the host is hidden, [tooltip deadlines](#tooltip-deadlines)).

Seen: a control is seen unless it is known not to be: it and every ancestor are visible, and its own painted extent (bounds
plus declared reach, [painted extent](../UI/UI_ControlsAndLayout.md#painted-extent)), mapped through its ancestors' scroll
offsets and clipped by every `ScrollPanel` viewport above it and by the view, is not empty. Unknown is seen: an undeclared
control or ancestor, an unbounded reach, a `PageHost` in transition (both of its pages, for the whole slide), an unresolved
control or a view of no size. The test is the paint region's own mapping, independent of the paint-region switch, so turning
regions off changes painting, never scheduling. It is O(depth) per motion request and runs when a request starts, and again
for every motion request only when a revision that can change it moved: a control's bounds, visibility or parent (the
interaction revision), a scroll offset, page transition, size or scale (the hit revision), the tree or a declared reach (the
paint topology) or the view's size. Between such changes no frame and no wake tests anything.

While its control is unseen or hidden, tagged motion is held: a transition wakes the host once, at its settle time, and that
one `Tick` lands it (one invalidation, which adds nothing to the paint region of an unseen control), so whatever its landing
does happens when it would have; a loop wakes nothing. A host whose only motion is held requests nothing: a native host leaves
its dispatcher and pacer, an embedded view reports `None`. "Loops" and "next settle time" are separate facts: a control
that loops and has a transition in flight is still woken once at the transition's settle time, since that `Tick` releases
what the transition holds (a `Tree`'s removed rows). A `Tick` that asks for more when its control states neither has landed:
that residue is held, wakes nothing, is ticked when seen, and gives way to the next transition's settle time, so it never
hides a later transition's deadline. A loop stopped while held keeps the phase the clock gives it when it stops: paused or
disabled, at that moment; put out of motion (reduced motion turned on), at the next wake, when a seen loop stops too: a
change of reduced motion while any motion is held walks the visible tree once at that wake, which ticks each held loop
(it stays held), and the walk after motion returns starts it again from the phase it stopped at. A loop below a hidden
control is not walked: put out of motion and back while hidden, it shows the phase the clock gives it as if it had run all
along. A loop re-seeded at a clock earlier than its phase offset keeps its phase; and a retargeted scrollbar
transition starts from where the clock puts it, as `Button` and `Slider` transitions do.

Catch-up: tagged motion is computed from its start on the host's animation clock, not accumulated from the ticks it received,
so a loop resumes in phase and a transition is where the clock puts it, finished or part way, never back at its start. When
held motion is shown again by something other than its own change (a scroll, a reselected `TabControl` page, an ancestor or
the host shown), the frame that shows it ticks it first, at the frame's animation time, after the frame's layout and before
its paint region is taken: never one frame late. Preparing or rendering a frame may so advance held library motion to the
frame's time; nothing else runs in it. A catch-up `Tick` that leaves layout pending is laid out once more, never in a loop
(`frame.catchUpLayoutRepeats`, 0 for the library's motion). What the shown motion asks for next reaches the scheduler from the
same frame: a native host joins its dispatcher or pacer for the next frame; an embedded view asks its application for the
next preparation and reports the request, with the baseline rule of the [embedded contract](Rendering_EmbeddedD3D11.md). A
capture renders through the same frame, so whatever it shows is caught up; an unseen control is culled from it. A native
host that presents no frame (minimized, hidden, hidden through an ancestor, presentation off) holds its whole schedule, so a
capture of it catches nothing up and shows what it last ticked. Its motion is held as a control's outside every viewport
is, one rule for the four cases: no `Tick` and no wake for it while it cannot be seen (a host hidden only through an
ancestor keeps its once-a-second look, which ticks nothing), and the first frame it presents after
the show ticks every due motion request it shows before it paints, so every loop shows the phase the clock gives it and
every transition that ended meanwhile shows its end (the window's own visibility is in no revision of the seen test, so
that frame tests every motion request once). A wake that runs before that frame ticks them at its own time instead.

Inside a `Tree`, a chevron whose row the last paint did not draw (collapsed away, or scrolled out of the Tree's viewport)
keeps no frames: one that is still turning asks one tick at its settle, which lands it unseen; the paint that draws its row
again before that asks for its frames again.

Hosts: a native host's "visible" is the [frame schedule](#frame-schedule)'s (minimized, hidden, hidden through an ancestor
or `SetNativePresentationVisible(false)` hold everything, and a settle that comes due meanwhile fires once on show); a window
covered by another window is seen. An embedded view is visible while `SetVisible(true)` and sized. The native clock runs while
nothing is requested, so a loop shown again is in phase with one that ticked all along; an embedded view's clock is its
timeline, which advances by no tick while nothing is requested but follows the application's clock at any stamp, so the
preparation that shows again a loop that was the view's only motion catches it up to the phase the application's clock gives,
unless a baseline is pending ([embedded contract](Rendering_EmbeddedD3D11.md), rules 6 and 7), when it continues from where
the timeline stood. The frame that shows held motion again also catches it up when the host's own window was hidden only
through an ancestor: the catch-up reads the window's visibility at that frame, not the latch the schedule keeps until its next
wake.

Work counters: `frame.tickHeldUnseen` (motion requests found unseen), `frame.tickCatchUps` (catch-up ticks before a frame
paints), `frame.motionSeenRefreshes` (tests of every motion request after a revision moved), `frame.catchUpLayoutRepeats`.

### Frame pacing

Status: implemented (performance and motion plan item W3.6, 23 November 2026) for the native host. The embedded host is
unchanged: the application owns its time and scheduling.

A native host creates its swap chain, in both presentation modes, with `DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT`
at a maximum frame latency of 1, and passes the same flags to every `ResizeBuffers` (DXGI refuses a waitable chain's
`ResizeBuffers` without its flag with `E_INVALIDARG`). Device flags and the mandatory `DXGI_SCALING_STRETCH` of composition
chains are unchanged. A chain that refuses the flag, or that offers no waitable object, is created and presented unpaced as
before (`frame.pacerUnavailable`).

The waitable object behaves as a semaphore. Observed on WARP and on hardware, for window and composition chains, shown and
hidden (`TestFramePacingWaitableSemanticsOnWarp`): it starts with one unit; every retired present returns one unit;
`ResizeBuffers` adds and removes none, so a unit held across a resize stays valid; a present made without taking a unit does
not block under latency 1 but queues, and later returns a unit of its own, one more than the host waited for. The host
therefore never presents without a unit. A unit the host holds is its credit:

- The credit is taken when a unit is taken: from the chain's first unit when the chain is created, without waiting when no
  wait is armed (`WaitForSingleObject` with a zero timeout), or by the thread-pool wait below. Only a present that returned
  `S_OK` spends it; any other result keeps it, never more than one credit. A failure queued nothing (on WARP, `Present1`
  refused with `DXGI_ERROR_INVALID_CALL` leaves the chain's present count unchanged), so no unit will come back for it. A
  success status such as `DXGI_STATUS_OCCLUDED` may or may not have queued a frame, and the two errors are not equal: a
  credit spent on a frame that returns no unit would leave the window never painting again, exactly where that status
  appears (a minimized window, a locked session), while a credit kept for a frame that did queue leaves one unit too many.
  That unit is absorbed: one credit and one queued frame account for the only unit a latency-1 chain has, so a unit found in
  the object while the credit is held is an excess one; it is taken and dropped before the next present
  (`frame.pacerExcessUnits`), and the queue is back within its bound one frame later at most. The host presents the next requested frame at once in every case (`TestFramePacingFailedPresentKeepsTheCredit`,
  `TestFramePacingSuccessStatusKeepsTheCredit`, through a private seam that makes a present report another result).
  Flip chains on the supported baseline never return `DXGI_STATUS_OCCLUDED`. The test supplies the queued frame's
  retirement unit through a test-owned semaphore. The host treats the occluded status like any other non-`S_OK` result:
  a frame that had to be full (after a buffer reset) stays owed until a present returns
  `S_OK`. A device loss releases the chain and the credit with it. Releasing or recreating the chain drops it.
  `ResizeBuffers` keeps it.
- Nothing waits on the object while the credit is held, so nothing can wait for a unit that no present will return.
- Every present is made with a credit; a present without one is counted (`frame.presentsWithoutCredit`) and does not happen
  on any path of the host.
- Only the attachment owner thread reads or writes the credit.
- A deferred paint always has a wake: an armed wait (which may already have queued a message or recovery paint) or the paced frame rendering it
  now. A path that takes the credit while a paint is deferred (a synchronous render, a test seam) or keeps it after a failed
  present hands the deferred region back to the window's update region, where the next `WM_PAINT` renders it with that
  credit. Debug builds check this after each pacer transition (`frame.pacerInvariantViolations` stays 0).

When a frame is wanted (an every-frame request of the [frame schedule](#frame-schedule), or a paint that found no credit) and
no credit is held, the host arms one thread-pool wait on the object (`SetThreadpoolWait`, re-armed per frame) in the process
default pool; DxUi starts no thread and polls nothing. The wait's callback reads the request identity it was armed for,
records that the request was signaled and posts one paced-frame message to the host window through the posted-payload
helper, with the identity in `wParam`. If the window's queue refuses the post, the callback records the missed request and
requests an internal paint with a separate wake flag. The next `WM_PAINT` processes that request through the same signaled
or timed-out path. It paints only if the window also has an update region.
The callback touches no host and owns no heap payload. A message that outlives its request owns
nothing and is recognized by its identity. Identities come from one process-wide counter and are never reused; a message
whose identity is not the armed request (cancelled, an earlier chain, an earlier attachment of the same HWND) is ignored and
counted (`frame.pacerStaleFrames`). Cancelling a wait sets it to nothing and then waits for its callbacks without cancelling
pending ones, so a unit a satisfied wait took becomes the credit instead of being lost. Teardown always cancels the wait,
drains its callbacks and closes the handle before the chain is released (`frame.pacerTeardownOrderViolations` stays 0); the
pacer is destroyed before the chain on every path, a destructor on a foreign thread included. Every drain (a cancel, a chain
release, a test seam, the pacer's destructor) passes through one function, which at process exit
(`wil::ProcessShutdownInProgress`), when the pool's threads are gone, abandons the wait without waiting for its callbacks.

A paced-frame message with its credit is one frame: while the schedule asks for every frame the host samples the animation
time and runs the scheduled wake, then renders the paints it deferred and whatever the wake invalidated through its own
`WM_PAINT`, which presents. A wake that presents nothing keeps the credit and ticks again one refresh period later from a
one-shot timer on the host window (`wakes.pacerTimer`), never from a wait. While a paced host holds an every-frame request it
does not ask the dispatcher for its periodic timer; deadlines due meanwhile are served by its frames, and the dispatcher's
deadline timer serves them otherwise. A host whose animation clock is a test's keeps the dispatcher.

Every native render waits for a credit first or defers to the paced frame, so none blocks in `Present`:

- `WM_PAINT` (and with it every resize, `UpdateWindow` and `RedrawWindow(RDW_UPDATENOW)`) renders at once when it holds or can
  take a credit without waiting; otherwise it validates the region, keeps its union, arms the wait and returns. The deferred
  region is rendered by the next paced frame, at most one refresh interval later on a composing desktop, together with
  anything invalidated meanwhile, so later invalidations are never presented before earlier ones. Neither `WM_PAINT` nor
  `WM_SIZE` ever waits. A frame presented after a resize has the size the window has when it renders.
- `RenderInitialFrameForShow` (the first frame before a show) waits at most 250 ms for a credit, because its caller shows the
  window next. A new chain already holds its first unit, so a first frame never waits.
- A frame `RenderInitialFrameForShow` presented (`S_OK`) is shown without a second render while it is current: nothing
  invalidated the host since the render began (host invalidations, and a menu popup's own `InvalidateRect`, advance one
  epoch), and the chain, client size and DPI are those it rendered with. The window's next show then raises no visibility
  invalidation, and its first `WM_PAINT` validates the update region without rendering (`frame.showPaintsValidated`), taking
  no credit and deferring nothing; any render, hide or other paint ends that state, so a window hidden and shown again later
  paints as before. A popup opened this way (`MenuPopup`, W2.4) renders once per open: its first frame spends the new
  chain's initial unit, and after the open the pacer holds no deferred region and no armed wait. A change between that render
  and the show (an invalidation, a size or a DPI change) renders exactly once more, at the show's paint or the next paced
  frame. `MenuPopup` no longer invalidates its window after the show (`Controls.Tests.PopupShow.cpp`).
- A diagnostic capture (`DebugCaptureBitmap`) renders and reads the back buffer and does not present: it neither takes nor
  needs a credit. A test render whose caller reads the presented result (`DebugRenderDirtyRectForTest`) waits at most 250 ms.
- A bounded wait that finds no credit does not present (`frame.pacerSynchronousTimeouts`); the frame is deferred.
- Text services and UI Automation learn of prepared content (new text extents) after its pixels were presented. A render
  that presented nothing for want of a credit publishes nothing; its deferred paint publishes when it presents. The one
  exception is a stalled compositor: the first wait timeout that finds the frame still deferred publishes its prepared
  content before its pixels are presented, so a client waits at most one timeout (250 ms) for it rather than until the
  display composes again. That order is acceptable only there, since a stalled compositor displays nothing. A capture,
  which never presents, publishes as a capture did before frame pacing.
- Latency bound: since no path presents without a credit (a synchronous render that finds none defers, a capture never
  presents), at most one frame is ever queued behind the one being shown, and the object never holds a spare unit that
  would let a later frame queue a second one. `TestFramePacingSynchronousRendersBuildNoLatency` presents twenty bounded-wait
  renders and twenty captures back to back and then finds no spare unit while a frame is in flight.
- A deferred region is the paint's `rcPaint`, or the whole client area when `rcPaint` is empty (a window on no monitor
  receives an empty `rcPaint` for a full invalidation, which a render treats as a full frame).

A stalled compositor (display off, a locked or disconnected session, a remote session that stops composing) returns no unit.
The wait then times out after 250 ms: the timeout presents nothing, the frame stays deferred and the wait is armed again, so a
pending frame costs at most one wake per timeout period (`frame.pacerWaitTimeouts`) and nothing pending costs nothing.

Time: a paced frame's animation sample is the compositor's predicted present time, not an averaged delta. The host reads the
statistics of the frame the compositor is composing (`DCompositionGetFrameId(COMPOSITION_FRAME_ID_CONFIRMED)` and
`DCompositionGetStatistics`: `targetTime`, `framePeriod`; a `COMPOSITION_FRAME_ID_CREATED` frame has no statistics yet, so its
call fails) and samples the first target time after now; the phase is not tuned beyond that until hardware evidence asks for
it. On the development workstation (120 Hz, hardware adapter, `FX11`, under load) every paced frame sampled its target
exactly, and DXGI's frame statistics showed the frame displayed a near-constant two refresh periods after the target it was
sampled for (537 of 599 matched presents; [receipt](../../Measurements/PerformanceAndMotion_2026-11-13/W3.6/README.md)). The
offset is constant, and motion needs uniformly spaced samples rather than samples at the displayed time, so the phase stays
the first target after now. The hardware gate (sample within 1 ms of the target in at least 99% of paced frames, at 60 and
144 Hz) is judged by `TestFramePacingSampleTimeIsTargetTimeOnHardware` when `DXUI_W36_HARDWARE_GATE=1` (the hardware slot);
ordinary runs on a shared machine only record the evidence. The sample advances the UI thread's one animation timeline
(`GetAnimationTickMs`), with the existing 50 ms hitch clamp; the first paced frame after idle starts from the real time, and
the timeline never reads less than a value it gave out, so a timeline up to one frame ahead of uptime holds the idle clock
until uptime catches up, and between paced frames the clock runs on at real time. Paced and periodic advances honor that
published floor and carry the fractional millisecond in the accumulator so later samples continue at the same rate. Caret blinks and tooltip delays stay
deadlines on that timeline. When the statistics are unavailable (or report no period) the frame samples the current time
(`frame.pacerStatsFallbacks`). A target is valid only after now and at most three refresh periods ahead (the confirmed frame
targets the next vertical blank, the compositor composes at most one frame ahead of it, and one period absorbs the gap
between the clock read and the statistics read), with a period of at most 100 ms; a frame whose target lies beyond that
samples the current time and is counted (`frame.pacerTargetsOutOfRange`), so the hitch clamp still shortens a real hitch's
step while the timeline's anchor never lies more than three periods ahead of real time. Statistics are read for every frame,
so a change of the compositor clock's refresh rate is followed at the next frame. They are the compositor's global
statistics (`DCompositionGetStatistics`; per-target statistics are not read): a window on a display whose refresh rate
differs from the compositor clock's samples its animation time, and times its skip timer, on the compositor clock's targets
and period, not on its own display's vertical blanks (not verified on a second display). Each paced frame writes a `FramePaced` trace event with its target, its sample, the period and
whether it was clamped ([trace provider](../Core/Core_PerformanceAndResources.md#trace-provider)).

Idle and hidden: the pacer arms only for a deferred paint or while a visible, unsuspended host holds an every-frame request.
Leaving the every-frame request, `SetNativePresentationVisible(false)`, minimizing, detaching and releasing the chain cancel
and drain the wait and kill the skip timer before returning, so a host with nothing armed receives no paced wake. A window
hidden without a schedule change is observed hidden by at most one frame, as the frame schedule says.

Popups: the menu modal loop takes a popup's paced-frame message as early as its `WM_PAINT`, so popup feedback never waits
behind ordinary owner traffic.

Message loops: the paced frame is a message posted to the host's own window and the skip timer a `WM_TIMER` with a timer
procedure, so any loop that dispatches the window's messages keeps a paced host painting, a foreign one included (the
system's size/move, menu and drag loops, a plain `GetMessage`/`DispatchMessage` loop); the host has no idle step a loop must
run (`TestFramePacingForeignMessagePumpKeepsPainting`).

Gate evidence on WARP (WindowHost suite, `Controls.Tests.FramePacing.cpp`): 0 pacer wakes with nothing armed on `FX1`
read-only; ten consecutive ticks that skip `Present` run with at most one wake per refresh period and present the next frame
with the held credit; `FX10`'s window sweep presents only with a credit and creates one chain (0 `ResizeBuffers` failures);
stale messages are rejected after cancel, chain recreation and re-attachment; a stalled compositor presents nothing; a detach
fuzz holds the teardown order under ASan; a failed present keeps the credit; an out-of-range target does not hold the
timeline; a deferred paint keeps its wake through the credit seam; cancelling a just-signaled wait keeps its unit; a foreign
message loop keeps a paced host painting; a render that presented nothing publishes nothing. The hardware clause, the sample equal to the frame's `targetTime` within the
clock's 1 ms in at least 99% of `FX11`'s paced frames at 60 and 144 Hz, is `TestFramePacingSampleTimeIsTargetTimeOnHardware`.

### Pointer-move pacing

Status: implemented (performance and motion plan item W3.7, 25 November 2026) for the native host. The embedded host is
unchanged: the application owns input pacing, and nested input already coalesces to one wake
([embedded contract](Rendering_EmbeddedD3D11.md)). Keyboard input is never coalesced.

A paced native host (see [frame pacing](#frame-pacing)) dispatches a client `WM_MOUSEMOVE` (hover, `OnMouseMove`, the
supplemental tooltip target) at most once per presented frame, without delaying an idle window:

- A move that arrives while the host holds its frame-latency credit, or can take one without waiting, and owes no frame is
  dispatched at once. The frame it asks for renders at the next `WM_PAINT`, as soon as the window retrieves it, and presents
  at the next vertical blank; nothing waits for a paced frame, a timer or an animation tick.
- A move that arrives while a frame is in flight (no credit, or a wait already armed) is kept: the host stores the latest
  position, merges later moves into it and arms the pacer's wait. The next paced frame dispatches it first, before the
  schedule's wake runs any `Tick` and before the frame renders.
- A move that arrives while the credit is held but the previous dispatched move's frame has not rendered yet (`WM_PAINT`
  ranks below input) first renders that owed frame with the credit (`frame.pointerMoveOwedRenders`), then waits for the next
  frame as above. It never renders from inside a handler that pumps: while a render of this host is on the stack (a paint
  walk, the initial root-child batch), during a paced frame or a tick wake, or while another handler of this host runs (the
  host counts its nested `HandleMessage` frames), the move is kept with a wake instead.
- A move that changes nothing visible leaves no frame owed. The next move is then dispatched at once too, so a run of such
  moves makes several dispatches and no frame: each costs one hit test and no paint. Those dispatches are counted apart
  (`frame.pointerMovesNoFrame`). The guarantee is therefore at most one frame-owing pointer-move dispatch per
  presented frame from moves alone, and none waits while the credit is held and no frame is owed. An event of the list
  below that falls between two frames (other input, a scheduled wake) dispatches the pending move early; a move that
  arrives after it, before that frame retires, is dispatched at the next paced frame, so two frame-owing dispatches can
  precede one present. That keeps the order of events and costs one more hit test and hover update.
- A host that is unpaced (`frame.pacerUnavailable`, or no frame-latency object), hidden, zero-sized or not presenting
  dispatches every move at once: it has no frame to wait for.

A pending move always has a wake, the same invariant as a deferred paint (`frame.pacerInvariantViolations` stays 0): the
armed wait, the paced frame dispatching it now, or a posted `WindowHost.PointerMoveFlush` message. That message is posted
when the move cannot wait on the chain: the credit is held while the host may not render, or the chain that owned the wait
was released (a resize, a device loss). It carries an identity from the pacer's process-wide counter, never a pointer; one
that arrives after the move was dispatched, after a detach or a re-attachment of the same window, or for a window already
destroyed dispatches nothing (`frame.pointerFlushesStale`). If the message cannot be posted, the move is dispatched at once.
Bounds: a paced visible host dispatches a pending move at the next retired frame (within one refresh interval on a composing
desktop) or, under a stalled compositor (display off, a locked or disconnected session, a suspended schedule), at the pacer's
first wait timeout, 250 ms, without presenting. An unpaced or hidden host waits 0. A move is never lost and never waits for
unrelated input. Detach drops a pending move rather than dispatching it into a tree being torn down.

Before they are handled, these dispatch a pending move, so every handler sees the latest position and the order of events
is kept: every mouse button down, up and double click, both wheels, `WM_MOUSEHOVER`, `WM_MOUSELEAVE`, `WM_NCMOUSEMOVE`,
`WM_NCMOUSELEAVE`, non-client button downs, `WM_CONTEXTMENU`, `WM_CAPTURECHANGED`, `WM_CANCELMODE`, every key and character
message (`WM_KEYFIRST` to `WM_KEYLAST`), IME composition messages and `WM_IME_CHAR`, `WM_SETFOCUS`, `WM_KILLFOCUS`,
`WM_ACTIVATE`, `WM_ACTIVATEAPP`, `WM_ENTERMENULOOP`, `WM_ENTERSIZEMOVE`, `WM_SHOWWINDOW` hiding, `WM_SIZE` minimizing,
pointer, touch and gesture messages, the paced frame, a pacer wait timeout, every scheduled wake (`RunScheduledTicks`, so a
deadline wake's `Tick` and the tooltip's resolution read the latest position), and every synchronous render whose caller
reads the result (`RenderInitialFrameForShow`, `DebugRenderDirtyRectForTest`, `DebugCaptureBitmap`, and
`DebugWaitForFrameCreditForTest` once it holds the credit).

`WM_SETCURSOR` does not dispatch a pending move. Windows sends it before every uncaptured move, so flushing there would end
coalescing. Its cursor query is answered at its own point (the delivery's `WM_NCHITTEST` point), with its own hit test, and
every control's cursor depends only on that point and on state that changes under capture, when Windows sends no cursor
query. The cursor therefore always follows the latest point, while the hover state may lag it by less than a frame. For the
same reason, reads of hover state (`Control::IsHovered`, `DebugGetHoveredControl`) and programmatic capture
(`CaptureMouse`, `ReleaseMouseCapture`) dispatch nothing: a read runs no control callback, and a move dispatched after a
capture reaches the captured control as a move arriving after it would.

A held move keeps the hit result of its cursor query (W2.9, [pointer hit result](../UI/UI_InputAndAccessibility.md#pointer-hit-result)):
it is dispatched in its own pointer event with that result, so one walk still serves its cursor query, hover and dispatch
unless its point or a revision changed in between; merged moves keep the latest move's result. The owed frame a move renders
first does not drop the result either. `TestPointerHitHeldMoveReusesItsCursorQuery` (Rendering suite) checks a held, a merged
and a revised move, and `TestPointerHitRealInputReusesTheCursorQuery` (Menu suite) the real pointer.

Trace: an `InputDispatched` event ([trace provider](../Core/Core_PerformanceAndResources.md#trace-provider)) names each
pointer-move dispatch, the first and the latest move it absorbed with their arrival times, the number of moves and whether it
left a frame owed. Input to present for a coalesced dispatch is judged from the first move it absorbed, so the wait this
pacing adds while a frame is in flight is counted.

Gate evidence on WARP (WindowHost suite, `Controls.Tests.PointerPacing.cpp`, through the pacer's test-owned frame-latency
object): an idle move is dispatched and presented without any wake; moves posted to a non-activated window while a frame is
in flight make one dispatch per presented frame at the latest position (also read from the trace); a second move renders the
owed frame first; a pending move is dispatched before the paced frame's `Tick`; each flushing message dispatches the pending
move before its own handling; a button down sees the latest position; the cursor follows the latest point of a coalesced
sequence; unpaced and hidden hosts dispatch at once and a stalled one at the first wait timeout; moves delivered from inside a
control callback and from inside a render cause no nested render and are dispatched afterwards; a flush survives a device loss
and is ignored after a detach or a destroy; keys are not coalesced. The hardware clause (input to present within one refresh
interval at p99, at 60 and 144 Hz) is `TestPointerPacingInputToPresentOnHardware`, judged with `DXUI_W37_HARDWARE_GATE=1`.
Menu popups route their pointer moves through the menu controller first; the same host rule applies only to what it leaves to
the popup host, inside the modal menu loop that only the focus-taking suites exercise.

### Caret clock

Status: implemented (performance and motion plan item W3.2, 15 November 2026) for both hosts.

Each `ControlHost` has one caret clock. It owns the blink phase of the host's one focused caret owner (`TextField`,
editable `ComboBox`, `RichTextEditor`): the owner tells it when it gains focus or input happens (restart), when it
loses focus (stop), forwards its scheduled `Tick`, and asks it at paint whether the caret is shown. A restart shows the
caret at once and, while the caret blinks, arms the owner's `Deadline` one period later; each flip is one `Tick` that
invalidates once and arms the next flip, counted from the restart, so a late wake never shifts the phase. Input is a
keystroke, a selection move, a click, a text-input import (IME composition update or commit) and a text or selection the
application sets while the owner is focused. Focus that moves between two caret owners in one frame leaves only the new
owner's deadline; a host with no focused caret owner schedules nothing for a caret.

The period is the user's caret blink time (`GetCaretBlinkTime`; `INFINITE` is a steady caret; 530 ms when it cannot be
read). Blinking stops `SPI_GETCARETTIMEOUT` after the latest restart (5 s when it cannot be read; 0 or `INFINITE` never
stops) with the caret shown: the flip that shows it is the last, and nothing wakes until input, which restarts blinking,
as Windows' own caret does. A steady caret is shown and schedules nothing: a read-only `TextField` or `RichTextEditor`
(the [controls contract](../UI/UI_ControlsAndLayout.md) draws its caret), `INFINITE`, and reduced motion (the theme's
`reducedMotion`, which `SetTheme` applies at once). The settings are read, never changed: at a host's first caret and
again by `RefreshUserSettings` ([user settings](#user-settings)). A changed setting, or a change of reduced
motion, shows a focused caret and restarts it in the new mode. `DebugSetCaretBlinkSettingsForTest` replaces both settings
for one host, so tests never touch the user's.

A hidden or minimized host wakes nothing (above); when it is shown, a focused caret is shown at once and restarts its
phase, replacing the flip it held. A host hidden only through an ancestor (a hidden or minimized parent, a parent's redraw
block) receives no message when the ancestor shows again: the first wake that finds its window visible (at most one
look later) resumes the same way before it ticks anything. A window that loses focus blurs its focused control, which stops the caret; focus that
returns restarts it. A popup that does not take focus (the `ComboBox` list) leaves the caret blinking. A caret owner
hidden while focused keeps its deadline without waking (above) and, shown again, is ticked once and continues its
phase from the latest restart. A focused owner that draws no caret holds no deadline either: a disabled `TextField`, editable
`ComboBox` or `RichTextEditor` (enabling it again restarts the blink) and a `RichTextEditor` navigating semantic elements
with the keyboard, and an owner with empty bounds (given an area while focused, its caret shows and blinks from then
on). An owner below a disabled ancestor keeps its own enabled state and still draws and blinks its caret until the host
drops its focus at its next message. A device loss leaves the phase and its
deadline alone. `GetFrameScheduleWake` therefore reports `None` for a steady caret, a read-only field and a timed-out
caret, and exactly one `Deadline` per phase otherwise. Every flip still repaints the whole window or surface: the host
cannot invalidate only the caret yet (`FX1` records one preparation per flip). The Win32 system caret
(`CreateCaret`, used for IME and accessibility positioning) and UI Automation are unaffected: they follow the caret's
position, not its blink.

### Tooltip deadlines

Status: implemented (performance and motion plan item W3.3, 15 November 2026) for both hosts.

The host's tooltip layer waits for at most one deadline: the show of a pending tooltip (`SetTooltipDelayed`, after the
show delay) or the hide of a shown one (5,000 ms after it shows, or the delay a pointer leave passes to
`BeginTooltipHideDelay`). The deadline is read from the layer whenever the schedule is computed, so it is armed by
entering a waiting mode and gone with leaving it: a pointer leave during the delay, a replacement by another control's
tooltip, a tracking `SetTooltip`, `ClearTooltip` (a click, the host's mouse leave, a re-resolved supplemental target),
a capture change, an inspection, detach. Every such change tells the dispatcher, so no stale wake remains; a
wake reaching a time the layer no longer waits for does nothing. The layer's `Tick` returns false: nothing about a
tooltip moves between its deadlines, and the layer is never ticked between them. A native host therefore wakes once to
show a tooltip and once to hide it, and runs no periodic timer for it; an embedded host's request is that deadline while
it is pending, as for any deadline, and `AdvanceAnimation` before it ticks nothing and walks nothing for the tooltip.
Only the tooltip's picture fades (below): while it moves the schedule asks for every frame, and once it has landed it
asks for nothing again. A Ctrl change over a rich title resolves the supplemental
tooltip at the next wake. The layer is host-owned, not a request of the control schedule: within a wake its deadline is
read after every control's `Tick`, so a `Tick` that dismisses, replaces or re-arms the tooltip is honoured in the same
wake, and detach clears the layer after leaving the dispatcher, so nothing fires after detach. A `TooltipLayer` placed in
a control tree instead requests its deadlines from its host with `RequestAnimationAt`: `SetTooltipDelayed` the show it
schedules, `BeginHideDelay` the hide, and `Tick` the next one. Since the host holds a hidden control's request without ticking
it, such a layer stays visible, painting nothing, while its show waits (a hidden one is shown for it, a frame of its own bounds
that paints nothing) and hides again when the show is withdrawn. Every one of its calls that changes what it draws repaints
the tooltip it showed and the one it shows (while it has text its reach is unbounded, so these are whole frames), and a call
that changes nothing it draws asks for no frame.

The host's tooltip fades (W5.4, third slice): its picture fades in at a show and out at a hide under `curve.fade`
(140 ms) through the motion core, on both hosts. The state does not wait for the picture: `HasTooltip`,
`GetTooltipText`, the delays and deadlines, the inspection, hit testing, hover, focus and UI Automation change at once.
A hide keeps the hidden tooltip's text, layout and rectangle in a block the layer holds only while a fade moves, and
releases them when the fade lands. A show during a fade-out, or a hide during a fade-in, continues from the opacity
shown; new text while the tooltip shows replaces it at once at the opacity shown (no cross-fade); a show of new text
while the old one fades out drops the old picture and fades the new one in from the opacity shown. While the picture
moves, the schedule asks for every frame (a native host's paced frames, an embedded host's every-frame request), and
each such wake advances the fade (`frame.tooltipFadeTicks`, beside `tooltipDeadlineTicks`, which counts deadlines
only) and repaints the tooltip's rectangle as a paint region, drawn at its opacity through a layer without a keyed
brush, so a fade frame allocates nothing once warm; the show's and the hide's own frames repaint the view as before.
Once it lands, the tooltip asks for no tick and no wake. Under reduced motion, on a host that presents no frame at
the change, at the end of an inspection, at a DPI change, on a hidden host (every path that drops a pending show,
below) and at detach the fade lands at once; a theme change does not land it (each frame draws the current theme's
colours). It fades in High Contrast too, as the removed child's fade of the layout transition does. A `TooltipLayer`
placed in a control tree does not fade: it shows and hides at once.

A host that is hidden (`SetNativePresentationVisible(false)`, minimized, its window hidden as observed at a wake, or an
embedded view's `SetVisible(false)`) drops a tooltip still waiting to show, since the pointer that asked for it is no
longer known when the host returns; a shown tooltip's hide is held like any deadline and hides it at the first wake after
the show (an embedded view's timeline does not count the hidden time). The same paths land a fade in flight.

A tooltip never outlives its target. While one is pending or shown under a hovered control or a supplemental target
(a control's `SetTooltipText`, or a rich title, found by the host's hit test), every change that can retire or alter
the target marks it stale and tells the dispatcher: `SetVisible` and `SetEnabled` on any control (the target or an
ancestor), a control leaving or joining the host (removal, re-parenting, root replacement, a removed tab page),
`SetTooltipText`, and a model owner's data or geometry change (`Grid` and `Tree` `SetModel`, `NotifyDataChanged`, row
height and bounds). The mark is due at once, so one wake follows and resolves the hover again at the resting pointer,
as a pointer move there would: hover pruning drops a hovered control that is gone, hidden or disabled (clearing its
tooltip), the hovered control's `OnMouseMove` lets a control that sets its own tooltip (`Grid`, `Tree`, `TabControl`)
recompute it for the row or tab now under the pointer, and the supplemental target is resolved again (a changed text
clears the tooltip and schedules the new one with the full show delay; an unchanged target keeps it as it is). Under
mouse capture only the supplemental target is resolved, so nothing is sent to the captured control. On an embedded host
the change makes the schedule's earliest deadline due now (the animation request becomes a deadline already reached, and
the view calls `requestPreparation` because that is sooner than the request it last reported) and the next
`AdvanceAnimation` resolves it. The mark is a flag beside the layer's one deadline, not a second deadline; with no tooltip pending or shown
these setters mark nothing and cause no wake. The target is otherwise resolved again only at the supplemental tooltip's
own deadlines, so a target moved without a data or geometry change of its owner (a plain `SetBounds`, a scroll offset)
is noticed at the next deadline or pointer move. Work counters record the marks (`tooltipTargetMarks`) and the wakes
that resolved the target (`tooltipTargetValidations`).
The show delay is the user's mouse hover time (`SPI_GETMOUSEHOVERTIME`, read and never changed) clamped to 100-2,500 ms,
500 ms when the system reports none. Each host reads it once, when it first schedules a tooltip, and again on
`RefreshUserSettings` ([user settings](#user-settings)). The next tooltip scheduled waits for the refreshed delay.
Tests replace the setting through `DebugSetTooltipHoverTimeForTest`. Work counters record the layer's ticks
(`tooltipDeadlineTicks`) and the shows dropped while hidden (`tooltipShowsDropped`).

### User settings

Status: implemented (performance and motion plan item W3.5, 15 November 2026) for both hosts.

A host keeps three user settings it reads, never changes: the caret blink time and caret timeout
([caret clock](#caret-clock)) and the mouse hover time ([tooltip deadlines](#tooltip-deadlines)). One public call,
`ControlHost::RefreshUserSettings()`, re-reads all three, so a caller cannot refresh one and leave another stale. A
window host calls it itself when its window receives `WM_SETTINGCHANGE`. Windows broadcasts that message to top-level
windows only: a host attached to a child window (`WS_CHILD`) receives it only when the application forwards it, and an
embedded view has no window at all. For both, the application calls `RefreshUserSettings()` (or forwards
`WM_SETTINGCHANGE` to the child host's `HandleMessage`) when its top-level window receives `WM_SETTINGCHANGE`; until then
the host keeps the values it read first. DxUi never polls the settings. Lines per wheel notch and the font-smoothing mode
are process-wide reads with their own rules (a window host refreshes them on `WM_SETTINGCHANGE`; an embedded view reads
the wheel setting at each wheel event and takes ClearType parameters from `SetTextRenderingMonitor`).

Hit queries revalidate root lifetime and current ownership before dispatch. Root replacement or retirement during
painting aborts that frame before capture or presentation; the next update applies the current root's bounds before
painting it. A checked native `PrepareContent` failure is isolated to that control: healthy siblings can still
prepare and present. The failed control keeps unavailable content, preserves source, paints only safe prior
geometry/chrome, and is excluded from the pending-work aggregate. Report once for that failed episode; unrelated
invalidation does not retry it. An explicit content/bounds request or resource/typography epoch change permits
another preparation. Unrelated intrinsic-layout continuations do not retry the failure. Native resource and
typography retirement rearms controls through the canonical content-cancellation pass; initial resource creation
precedes native content preparation. A reentrant explicit request remains newer pending work. Captured gestures crossing failed
or pending content are cancelled before matching Up dispatch. The embedded host retains its checked HRESULT
return contract and does not compose a failed preparation. An unexpected paint/input exception, including bad_alloc, requires the host fatal diagnostic
path; it must not be turned into a skipped frame or a consumed message followed by continued operation.
Failure-site context must survive the handoff. These boundaries do not qualify whole-host destruction inside a callback.
After application/TSF pretranslation, native pumps call `DispatchKeyboardMessage` before Windows translation.
Its exact attached-HWND Return/Space path dispatches once through the real window procedure, then translates only
an explicitly permitted character still owned by the original live text control. Commands, failed callbacks and
retired owners cannot produce text for a successor. Other HWNDs, child HWNDs, system keys and IME-owned keys retain
their existing path. The detailed permission and reentrancy rules belong to
[input and accessibility](../UI/UI_InputAndAccessibility.md); forwarding `HandleMessage` alone does not establish
this pretranslation boundary.
The same frame-abort rule applies to page and model geometry replacement. Incoming page bounds deferred during
paint are synchronized before rendering in the next Update, even if the containing root bounds did not change.
Supported child extraction, clearing, reparenting, visibility and enabled-state changes also invalidate an in-flight
frame under an unchanged root. Attachment changes schedule a corrective native paint; the next capture or update
renders the current tree. Delegate replacement from a model getter cannot publish a partially painted frame.

Attach runs on a same-process HWND's owner thread. One host owns an HWND, and one host has at most one attachment.
Repeating Attach is idempotent only for the same HWND, presentation mode and batch-initial-children option; a repeated force-WARP request also requires the existing shared pool to be WARP. A default force-WARP option inherits the current pool policy. Changing HWND, mode or batch option requires Detach first; an incompatible explicit WARP request fails.
Attach attempted synchronously from a teardown callback fails with `ERROR_BUSY`; a later attachment after Detach
returns remains supported. Teardown cannot acquire a new HWND or resurrect focus or a native text-input session.
A rejected attachment preserves the existing host, accessibility peers, payloads and shared-resource accounting.
`AttachOptions::forceWarp` chooses software rendering before the owner thread's native graphics pool is in use.
Default attachments inherit that pool's policy, including native peers/menus. A forced request incompatible with
an attached/default-created pool fails with `ERROR_INVALID_STATE`; it never replaces peers' resources. Matching
repeated attachments are idempotent. Device loss retains the selected policy; the final attachment releases it (the pool's
devices may be kept past it, as [Shared device stack](#shared-device-stack) states, but not its policy).
Only an attachment creates or holds the owner thread's graphics pool. A host that is not attached and only measures or
lays out text (`GetWriteFactory`, `GetTextFormat`) borrows the process-shared DirectWrite factory, the same object
attached hosts use, and creates no device or pool, so after it a forced-WARP or default attachment on that thread
succeeds in either order.
This additive option supports deterministic native validation and leaves the default hardware/fallback path intact.

The owner thread's graphics pool creates its device on the default adapter, then WARP; it does not pick the adapter
of each window's monitor, as the RedXe and RedPrism renderers do. This difference is by design. Every host attached
on one thread shares that device with its Direct2D device, factories and native peers and menus, and a window may
move between monitors of different adapters at any time. A monitor-matched device would split the pool into one
device per adapter and move a window's device-dependent resources each time it crosses adapters. A window host
presents only invalidated frames, so the cross-adapter copy Windows makes for a window on another adapter's monitor
costs one copy per presented frame, not per display refresh. A real-time host that owns its device and presents from
the idle side of its loop chooses the monitor's adapter instead.
The pool and each host retain device, presentation and rendering-parameter COM interfaces with
`wil::com_ptr_nothrow`. Native setup and recovery check each operation's HRESULT at its call boundary.
`CreateD3D11DeviceWithWarpFallback` places each `D3D11CreateDevice` attempt inside the
audited synchronous native-call boundary. A C++ exception handled within the native
implementation may return its original HRESULT; an escaping exception remains fatal.
Hardware/WARP ordering, empty outputs on failure and the optional missing-debug-layer
retry are unchanged. The allowance covers neither application callbacks nor the whole
graphics setup. Deterministic factory injection is a private test seam, not a public API.
The host registry is bounded to 128 concurrent attachments. Exhaustion fails with a diagnostic and recovers when
an attachment is released; it never replaces an existing owner.

Native ControlHost/WindowHost is supported inside the same DxUi.lib; its messages, animation dispatcher and
resource helpers are library-owned. RedSalamander's application migration remains a later independent plan.

DxUi's private window messages are registered by name with `RegisterWindowMessageW`, as
`RedSalamanders.DxUi.<Component>.<Purpose>.v<N>` (`src/Support/WindowMessages.h`), never as `WM_USER` or `WM_APP`
offsets. Their values come from 0xC000–0xFFFF, which no application message on a shared window can take: DxUi reserves
no `WM_APP` value, and an application never needs one of DxUi's values. A host window procedure forwards every message,
registered ones included, to `HandleMessage`, which consumes only DxUi's own. Each message is registered once, when it
is first needed, and senders and receivers compare that cached value; a message whose parameters change takes the next
version. A failed registration yields 0, which is `WM_NULL`: it is never posted or sent, no receiver matches it, and
each sender then behaves as it does when its post or send fails. An application that drives a modal menu's menu-bar
hover calls `ContextMenu::PostMenuBarHover`. The WindowHost and Menu suites check that every message is registered,
distinct and nonzero, and that application messages at the former `WM_APP` values reach the window procedure while
DxUi neither consumes nor acts on them.

Private heap payloads use the existing bounded registry. A receiver must match the token, destination HWND,
message protocol and payload type before taking ownership; mismatches leave the genuine request available.
Payload type identity is the address of private writable per-type storage, independent of the deleter function address:
link-time identical-code folding may give distinct deleter instantiations the same executable address. The deleter
remains solely for destruction. These tokens and type identities are private to one linked DxUi module and do not
establish ownership or type identity across independently linked DLL boundaries.
Registry exhaustion is a reported failure and freeing an entry permits a retry. Accessibility menu Invoke
returns the failed post's HRESULT instead of claiming that an unqueued action succeeded. A dispatch timeout
cancels work that is still pending; an action already taken by the owner can finish after the caller times out.
Late results use owned request state and cannot write into the departed caller's stack.

The native menu and animation-dispatcher window classes use the instance of the module containing their
window procedure. An executable and independently linked DLLs may each use DxUi.lib in one process;
they must not route another module's native messages or silently lose its animation subscriptions.
The external consumer fixture verifies actual animation ticks, both class/procedure module identities,
menu invocation and repeated use across one executable and two DLLs using only a POD result ABI.
The fixture joins its UI thread before unloading its DLLs; it does not qualify unload with live native UI.

The module's UI-thread animation dispatcher keeps its message-only HWND warm while any native host remains
attached. Detaching one host must preserve sibling subscriptions and the shared idle cache. The final attachment
releases that cache after retiring its controls and subscriptions, while the process failure reporter and module
are still available. If final detachment occurs inside a timer callback, window destruction waits until that
callback and pending subscription bookkeeping finish. An idle dispatcher must not retain a window until TLS
destruction after host uninstallation. Embedded hosting does not acquire this native timer or window.
A native host is subscribed to the dispatcher exactly while its schedule waits for something, through one function that
joins, reschedules and leaves, and `Detach` leaves unconditionally, so no subscription outlives its host or its need.
Requests made before `Attach` reach the dispatcher when it succeeds. A host detached after its thread's dispatcher was
destroyed (a static host destroyed after the thread's thread-local objects at process exit) finds no dispatcher and has
nothing to leave; it never touches the destroyed one. If a window nevertheless survives until thread-local destruction (an application that
leaves a host attached when its thread ends), the dispatcher drops its subscribers without calling them and stops its
timers first; its window procedure handles its own teardown messages, and any timer message that arrives without an
active failure registration, by allocation-free, callback-free cleanup without entering DxUi work (a timer it stops
that way is recorded as stopped, so a later subscriber arms it again), so an ordinary thread or process exit never
reports a missing failure host.
An animation request from a native detachment callback is ignored; focus/capture retirement cannot create
a replacement subscription after that host has relinquished its original subscription.

Debug builds request the optional D3D11 SDK layer. If device creation returns DXGI_ERROR_SDK_COMPONENT_MISSING,
retry once with only D3D11_CREATE_DEVICE_DEBUG removed, retaining BGRA support and hardware/WARP policy. Other
errors keep their normal failure behavior. This handles the [documented optional debug-layer failure](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-d3d11createdevice)
without preventing ordinary control rendering and text layout. Native tests report the raw WARP debug-layer probe
and require the host to initialize with or without that SDK component.

For a native flip-model swap chain, the first back-buffer contents are undefined. WindowHost creates or resizes the
chain with a pending full-frame presentation, so an initial partial WM_PAINT is rendered and presented as a full frame.
The pending state clears only when every enabled initial root-child Flush, EndDraw, and Present return S_OK; an
occluded status or any failure keeps the next render full. EmbeddedHost does not own or present a swap chain and
is unaffected by this rule.
A render that cannot recreate what it presents with (the device, the swap chain, its back buffer or target bitmap, or a
`ResizeBuffers`) while its window is visible and sized, and a render that loses the device, leave no update region
behind, so nothing else would paint the window again. WindowHost therefore arms one one-shot retry on its own HWND
(a timer whose procedure invalidates the window; never a periodic timer) and backs off: the first retry waits one
frame (16 ms), each further failure or loss before a successful present doubles the wait, up to 1 s (16, 32, 64, 128,
256, 512, 1,000, 1,000 ms ...). A successful `Present` disarms a pending retry and returns the next wait to one frame;
detachment disarms it. A hidden window's retry invalidates nothing, and its show paints. EmbeddedHost keeps no timer:
`Prepare` returns the failure, the view stays dirty and requests no preparation of its own, and the application
decides when to prepare again ([embedded contract](Rendering_EmbeddedD3D11.md)). `DebugSetRecoveryRetryClockForTest`
drives the schedule from a test clock.
Solid-color brushes are device-context resources: a swap-chain resize or a new target bitmap keeps the host's brush
cache, and only a device change (`DiscardDeviceResources`, a shared-device generation change) clears it.
### Partial present

Plan item `W4.9`. A window host paints and presents the [paint region](../Core/Core_PerformanceAndResources.md#paint-region)
of plan item `W4.10`. An attributed invalidation gives the window's update region the region's rectangles (the whole client
area when the region is full; one pixel when nothing visible joined it, so the frame still runs); an unattributed one
(`Invalidate`) invalidates the whole client area as before. `WM_PAINT` reads the update region before `BeginPaint` validates
it and folds its rectangles (up to 16, else its bounding box) into the paint region, so a frame repaints what DxUi changed and
what Windows added (uncovering, `RedrawWindow`, `InvalidateRect` by anyone) together; an empty or unreadable update region with
an empty paint region (a window off every monitor, whose damage Windows can clip away) repaints the whole window. A paint the
pacer defers keeps its rectangles in the paint region, and the paced frame gives them back to the update region, so deferral
never widens the region. The frame clears and repaints each rectangle, clamped to the back buffer and skipped when empty,
under an aliased axis-aligned clip (its edges are whole pixels, so the clip covers exactly those pixels at any scale), culls
the tree against it, and passes exactly those rectangles to `Present1` as dirty rectangles. HWND swap chains clear to the
theme background rounded to the target's 8-bit channels, so both clipped and whole clears start from the same pixels.
Composition swap chains clear to transparent black. A rectangle that meets a drawing
whose pixels depend on the clip grows to it first (the paint region's rule). A region frame of k rectangles walks the tree k
times (culling visits every child it tests in each walk): on `FX12`'s 10,000-control form, 8 scattered rectangles cost 80,080
culled visits and 29 `Paint` executions against 10,010 and 180 for a whole frame, and on `FX5` 236 and 32 against 91 and 91
(`TestPartialPresentScatteredRectanglesWalkTheTreeOncePerRectangle`). Which of the two is faster is not judged: a visit and an
execution do not cost the same, and the counters cannot say by how much.

What the buffer holds (observed, below, and as the [DXGI 1.2 presentation model](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/dxgi-1-2-presentation-improvements)
states): with the host's two flip-sequential buffers the buffer drawn into holds the frame before last, complete except in the
rectangles the last frame presented, and `Present1` copies those, outside this frame's, from the last frame. DxUi therefore
assumes nothing about pixels outside the rectangles it presents: it never reads them and never draws there. An application can
rely on this rule: the next native frame is whole (cleared and painted entirely, presented with `Present`) after a new swap
chain (the first frame), a `ResizeBuffers` or a recreation, a device loss, a DPI change, a changed text antialias mode or
rendering parameters, a show after a hide, a restore from minimized and `SetNativePresentationVisible(true)`, any present that
did not return `S_OK` (including `DXGI_STATUS_OCCLUDED`), any render that drew into the back buffer and
presented nothing (no frame credit, a draw that failed or was aborted because the tree changed under it), an unattributed
invalidations, a paint region above half the window, and a frame in which text newly escaped its control or a rectangle cut a
clip-dependent drawing (that frame stops iterating remaining dirty rectangles as soon as its current clip ends and repaints
whole at once; `frame.pixelsPainted` sums the dirty-rectangle pixels painted before fallback plus the whole fallback frame's
pixels). Dropping deferred paced damage while hidden or redraw-suppressed (`WM_SETREDRAW(FALSE)`, parent hide, or paced wake
while not effectively visible) likewise marks `WholeFrame::kShown` and marks the paint region full so restore without a
matching `WM_SHOWWINDOW(TRUE)` repaints whole before any smaller invalidation can shrink the region. A frame whose caller
reads the whole target is whole itself
(`DebugCaptureBitmap`, and so would be a future own-surface blur); it presents nothing, and when its whole draw completes the
buffer holds the current state outside the paint region, so it gives that region back to the next presented frame, which may
still be partial (a draw that does not complete forces the next frame whole). A frame takes the whole-frame requirement it
starts with, and only its own whole `S_OK` present meets it; a requirement raised while it runs (a nested message pump
delivering a DPI change or a show during a paint) is the next frame's. A failed `Present1` that is not a device loss
keeps the frame credit (frame pacing) and invalidates the window, so the next paint, with that credit, is whole; a failed whole
present only forces the next frame whole. A consumer that draws into the host's swap chain itself is outside this contract:
DxUi neither reads nor preserves what it drew, and only a whole frame (`Invalidate`) repaints over it; a consumer that calls
`RedrawWindow` or `InvalidateRect` gets the rectangles it invalidated repainted, and the whole window for a null rectangle.
An HWND present that succeeds with `DXGI_STATUS_OCCLUDED` resets the device-recovery backoff, so the next loss starts at
one frame. A pending composition content commit keeps the backoff until that commit succeeds.
The scroll rectangle (`DXGI_PRESENT_PARAMETERS::pScrollRect`) is not used: the present parameters are built in one place, where
it would join the dirty rectangles. Work counters: `frame.presentsPartial`, `frame.presentDirtyRects`, `frame.presentPixels`
and a `frame.wholeFrames…` counter per reason above. A whole frame counts once, under the first reason recorded for it: a
window hidden and shown with `SetWindowPos` receives no `WM_SHOWWINDOW`, and the chain its hide released ([video
memory](#video-memory)) is made again, so its whole frame counts under the buffer reset (`frame.wholeFramesBufferReset`),
while `ShowWindow` records the show first (`frame.wholeFramesShown`).

**The duty to invalidate.** A control must invalidate every change it makes to what it shows, whoever makes the change: an
input handler, a setter, a `Request…` method, a UI Automation pattern method or a model notification. Before partial present
a missed invalidation was repaired by the next frame, which was whole; now the next frame repaints only its own rectangles,
and outside them the window goes on showing the earlier pixels until a rectangle or a whole frame covers them. The window
frame verifier of the Debug test programs reports such a pixel in the first region frame presented after the change while it
knows the image the window presents, and the test that made it fails. It does not see two cases: a change inside the extent of
content that is animating from the animation clock (below), and a change followed only by frames presented while it did not
know the presented image (after an unread present, until the next whole frame). The converse also holds: a call that changes
nothing a control shows asks for no frame (a selected `Tree` item or `Grid` row selected again, a `Grid`'s own column layout
applied again, an absent code tokenizer cleared again).

The window frame verifier (test programs only, on the switch of the embedded one; [validation](../Testing/Testing_Validation.md#frame-verifier))
checks every region frame before it presents: the scene painted whole with regions and culling off into a scratch target
equals the back buffer inside the rectangles, and outside them the back buffer equals what it held before the frame drew. It
also checks outside the rectangles that the image the frame will present equals that whole frame (the duty to invalidate): by
the buffer history above, that image is, outside this frame's rectangles, the previous presented image where the previous
present updated (all of it after a whole frame) and the back buffer as this frame found it elsewhere (which after a capture
between frames is the capture's whole draw). It knows the previous presented image while it has read every presented frame of
the window since a whole one (it reads the back buffer of each whole frame while it is on); a new, resized or recreated chain,
a present that did not return `S_OK` and the first frames of a window, which are whole, start it again, so a region frame
before it knows nothing is checked inside only. Content that draws from the animation clock is not stale between its own
frames: the reference paints it at the frame's time while the screen shows its last tick (a `Grid`'s busy header spinner). So a
control whose paint reads the clock in the reference paint while it holds a request on the host's frame schedule has its own
extent recorded as time-dependent for that frame, and a difference of the outside check inside it is skipped and counted
(`GetWindowFrameCheckTotalsForTest`), never reported; a missed invalidation inside the extent of animating content is
therefore not seen by the outside check, and one outside it in the same frame still is
(`TestPartialPresentVerifierSkipsContentAnimatingFromTheClock`). It keeps that whole frame, and a test compares the presented
image with it after the present. The verifier never changes what a frame presents, and its reference paint asks nothing of the
run: the invalidations, schedule requests and whole-frame requirements a `Paint` raises while it runs (a show delivered by a
message pump the paint runs) are dropped and counted. A verified frame and its reference
are painted at one clock reading: from the frame's first reading of the host's animation clock (`GetAnimationTickMs`, which
between paced samples otherwise runs on at real time) until its reference is painted, the clock holds at that reading, unless a
test clock already holds it. The hold takes no reading of its own: reading a paced clock raises its floor, so an earlier read
would move the clock where an unverified frame does not. The one difference left: a later reading in the same frame (a
catch-up tick, a control's `Paint` placing its motion) returns the first reading where an unverified frame would read a later
time. The hold is keyed by host and restored on every exit from the frame, so another host's frame inside it reads its own clock.

A partial frame redraws only its dirty rectangles and presents them with `Present1`; the presented frame stays correct
because the runtime copies the previous frame's updated areas into the buffer being presented, and only a reader of the
back buffer before `Present` (a debug capture) can see older content outside the rectangles.
This is observed, not assumed. `TestPartialPresentBufferHistoryOnWarp` and `...OnHardware` (WindowHost suite) present a full
frame and then four partial frames over four disjoint rectangles: before each `Present` the back buffer is the frame before
last, stale exactly in the rectangle the previous frame repainted, and after each the presented image has 0 differences. `TestWindowHostPresentedFrameAfterPartialPresentsIsCurrentOnWarp` and
`...OnHardware` (WindowHost suite) present a full frame, a partial frame over rectangle A and one over an overlapping
rectangle B through `DebugRenderDirtyRectForTest`, and read the image the compositor shows with the non-activating
presented-image capture (`Tests/Support/Support.Tests.PresentedWindowCapture.h`). In both presentation modes, on WARP
and on the default hardware adapter, the presented image after B has 0 BGRA differences from a full render of the same
state, outside B included, while the back buffer read before B's `Present`
(`DebugRenderDirtyRectForTest(rect, capture)`) still holds frame 0's A-only pixels, two frames old. A negative control
whose dirty rectangle misses a change shows exactly the missed pixels, so the capture reads presented content, not the
model. A machine without a hardware adapter reports the hardware case as a capability skip. The capture is a test
harness, not a library API: `DwmFlush`, then `PrintWindow(PW_CLIENTONLY | PW_RENDERFULLCONTENT)` of a per-monitor-aware
window placed off-screen at the bottom of the z-order, answering PrintWindow's own `WM_PAINT` so the host neither renders
nor presents during the read; the [receipt](../../Measurements/PerformanceAndMotion_2026-11-13/W0.6/README.md) records the
adapters, driver and captures.
The incremental-versus-fresh oracle therefore reads only full native frames (`DebugCaptureBitmap`) until the
presented-frame truth test supplies a presented-image reader; `DebugDropRetainedStateForTest` drops every registered
retained cache of the host and its controls and invalidates the window ([validation](../Testing/Testing_Validation.md#incremental-versus-fresh-oracle)).
The [trace provider](../Core/Core_PerformanceAndResources.md#trace-provider) observes a `WindowHost` on its own thread:
each mouse, wheel, key and character message the window procedure receives writes one input-received event, the first
invalidation after each render pass one frame-requested event with its reason (invalidate, visibility, recovery or
continuation), each render pass prepare begin and end events, each `Present` or `Present1` one present event, and each
`WM_PAINT` a wake. Nothing is written, and no host state changes, while no session or test sink listens.
`AttachOptions::batchInitialRootChildren` is an opt-in native swap-chain rendering policy, defaulting to false. While
the initial draw remains pending after swap-chain creation or resize, a full frame may flush after each visible
direct child of a root `Panel`, with at most eight intermediate Flush boundaries in addition to the final EndDraw
submission. Remaining children,
overlays, and tooltips keep their existing order. Nested panels do not submit.
Successful Flush and EndDraw consume this initial-draw policy even when Present reports occlusion, so hidden warm
frames never repeat the intermediate submissions while full presentation remains pending. Partial frames do not
submit. The option does not apply to embedded hosts. A failed Flush stops further submissions, still pairs BeginDraw
with EndDraw, suppresses capture and presentation, and leaves the initial draw and full-frame state pending; a
device-loss result follows the existing resource reset and recovery path. The device-loss classifier accepts
`D2DERR_RECREATE_TARGET`, `DXGI_ERROR_DEVICE_REMOVED`, `DXGI_ERROR_DEVICE_RESET`, `DXGI_ERROR_DEVICE_HUNG` and
`DXGI_ERROR_DRIVER_INTERNAL_ERROR`. An EndDraw failure also keeps the initial draw pending.
Root replacement, supported retained-tree/interaction mutation, and reentrant rendering end the current batch sequence.
The default-off behavior remains the ordinary single EndDraw path.

For `HwndSwapChain` hosts, the thread's shared graphics state maintains a reference-counted map keyed by the host's
top-level owner (`GetAncestor(hwnd, GA_ROOT)`), creating one dedicated `IDXGIFactory2` via `CreateDXGIFactory2(0, ...)` per
top-level window and releasing it when the last host for that top-level window detaches or when shared device resources reset.
Each `HwndSwapChain` is created on its top-level window's dedicated factory and calls `MakeWindowAssociation(topLevelHwnd,
DXGI_MWA_NO_ALT_ENTER)` once per top-level factory so sibling `WS_CHILD` hosts under one top-level owner share the
policy while distinct top-level windows cannot overwrite each other's association. A device-loss association failure
(`IsDeviceLossHResult`) discards the new swap chain and enters device-loss recovery; a recoverable non-device-loss
association refusal logs a warning and keeps the usable swap chain. A composition swap chain uses the adapter's factory
and needs no window association.

The native menu modal loop processes pointer/keyboard input and pending paints for its own popup windows before
ordinary posted owner-window traffic. Input feedback cannot depend on the entire owner queue becoming empty.
An idle menu still blocks on messages; this policy adds no timer, polling or synchronous repaint during dispatch.
Each `PeekMessageW` first runs the handlers of messages other threads sent to the menu's thread. Such a handler can open
or close a submenu while the loop walks the popup chain, so the loop indexes the chain afresh for every peek and holds no
popup across the call. A popup that closed is not peeked, and none is read after it was freed.
The existing owner-message-flood test retains its hover/invocation deadline and verifies visible feedback.
Because capture suppresses `WM_SETCURSOR`, the menu sets the cursor from each delivered pointer move (arrow over its
popups, the same-thread window under the pointer choosing its own outside them) and reads the pointer only once when
it takes or moves capture and once when it closes; see the [input and accessibility contract](../UI/UI_InputAndAccessibility.md).

An asynchronous menu controller must also close its interaction and native popup chain during
thread-local/CRT destruction when its caller leaves a menu open. Mark finalization before releasing
capture or destroying windows: their synchronous messages must not recursively delete a host whose
destructor is active. This fallback does not invoke an application completion callback. The separate
`MenuExitLifetime` process suite exits with a live captured menu to exercise this boundary under ASan;
ordinary owner-window scope cleanup does not cover it.

WM_DPICHANGED can arrive synchronously inside a window operation, for example while a new popup moves
to a monitor with another DPI. A failed described-menu reflow there only dismisses the session, so no
command can run. Asynchronous finalization, including the completion callback, is posted and runs after
that operation unwinds; a running session ignores a stale request. Popup creation that observes the
dismissed session fails without showing or activating the popup. For the root created by `ShowAsync`,
that call reports failure and never fires its callback; a dismissed submenu or root switch finalizes
through the posted request or the modal loop.

A native host's animation clock, `GetAnimationTickMs`, is the current UI-thread dispatcher timeline, not the last tick
of an idle individual host. Transitions and tooltip show/hide deadlines ([tooltip deadlines](#tooltip-deadlines)) stamp it, so a resumed host neither shows nor
hides a newly scheduled tooltip at once because its previous tick is stale, nor holds a transition still because the
dispatcher lost a stall beyond its hitch clamp. An embedded host's clock is its own timeline
([embedded D3D11](Rendering_EmbeddedD3D11.md)).

### Shared device stack

Native hosts and popups on one thread share that thread's native device stack: the D3D11 device and immediate context, the
DXGI factory, the Direct2D factory and device, the DirectWrite factory and the DirectComposition device. An attachment
creates it when the thread has none; the last native detach releases it, unless at least one `EmbeddedHost` is attached
on the thread (W2.4, budget `G10`). Then the stack is kept, so the next native popup the application opens (a menu)
creates no device. A kept stack is released when the last such `EmbeddedHost` detaches and no native host is attached, at
thread exit (not during process shutdown, which leaves graphics objects to `ExitProcess`), and by its retained-resource
drop (registry row `SharedDeviceStack.retained`, which counts it only while no native host uses it and releases it only
then), and by `ReleaseRetainedNativeDeviceStack()`, which an application calls on the thread to give the memory back (it does nothing while a native host is attached).

It is also released after it has been idle (developer's decision of 1 December 2026): 30 seconds after the last native
attachment on the thread went while the stack stayed kept, if no native attachment registered since, DxUi releases exactly
what `ReleaseRetainedNativeDeviceStack()` releases. The idle time is an internal constant, not a setting. The deadline is one
one-shot timer of the thread's native wake source (the dispatcher's message-only window, the one that wakes native hosts
for their deadlines), armed when the last native attachment goes and the stack stays kept, and cancelled when a native
attachment registers, by `ReleaseRetainedNativeDeviceStack()` and the retained-resource drop, when the last `EmbeddedHost`
of the thread detaches or is destroyed, and at thread exit. It is never periodic: with no kept stack, and once the deadline
has fired or been cancelled, nothing is armed and the thread has no wake from it. It runs on the stack's thread through that
thread's message dispatch, so a native attachment made on the thread before it runs (even one the firing itself causes)
holds the stack and it releases nothing; it runs no callback after its owner is gone. A thread that dispatches no messages
never runs it and keeps the stack as without the idle release, until one of the other releases above. Consequences: native
popups closer together than the idle time still create no device (`G10` keeps its meaning for them); the first popup after
an idle release creates one stack again, and its first frame takes about 105 ms on the hardware measured against about
1.5 ms on a kept stack (W2.4's probe; about 101 ms against 5 to 6 ms in DxUi, from the attach with window creation to the
first frame rendered for the show). Nothing listens for a device loss while the stack is idle: a kept stack whose
device was removed is released at the idle deadline at the latest, and the next native attachment that finds it before then
replaces it, so the session after a device loss creates exactly one stack; one made under the other device policy
(`forceWarp`) is replaced too, as if there were none, since the final attachment released that policy. Nothing is created early: a thread that never attaches a
native host never has a stack. At most one stack exists per thread. The stack stays native-host state: an `EmbeddedHost`
never draws its surface with it, and its own `ReplaceDevice` does not affect it
([embedded D3D11](Rendering_EmbeddedD3D11.md#graphics-and-lifetime)). What a kept stack costs and saves is in the
[performance contract](../Core/Core_PerformanceAndResources.md#retained-native-device-stack). Tests:
`Controls.Tests.SharedDeviceStack.cpp` (WindowHost suite).

### Video memory

Plan item `W9.2`. A native host owns its swap chain, its back-buffer target, its Direct2D device context and, in
`CompositionSwapChain` mode, its DirectComposition target and visual. It shares the thread's
[shared device stack](#shared-device-stack) with every other native host and popup on the thread. That stack is DxUi's own
device: no application resource lives on it. It is the only device DxUi ever trims. An application's device is never
trimmed (see [embedded D3D11](Rendering_EmbeddedD3D11.md#video-memory)).

When a host's own window is minimized (`WM_SIZE` with `SIZE_MINIMIZED`) or really hidden (`WM_WINDOWPOSCHANGED` with
`SWP_HIDEWINDOW` and the window no longer visible), the host gives its video memory back, in this order:

1. In `CompositionSwapChain` mode its visual's content is set to none and committed, so the visual no longer keeps the
   chain alive.
2. It releases its chain, target and frame pacer, as a zero-size host does. Its Direct2D device context and brushes stay.
   On a hide, after detaching the target and retiring the pacer, it asks DXGI to shrink larger buffers to 1x1 with the
   original chain flags. This returns the full-size allocation when the first flip has yet to reach the compositor.
   The host releases the chain even if the resize fails. It makes no extra present, compositor wait or recovery wake.
3. It submits the chain's destruction with a `Flush` of the shared stack's immediate context after the release, on every
   path: Direct3D destroys a released object only at a flush, and the flush inside the release runs before the chain is
   released. When step 4 runs, its `Flush` is that flush and none is added.
4. If no native host of the thread still holds a swap chain (every window minimized, hidden or closed, no popup open), it
   trims the shared stack: `ClearState` and `Flush` on the stack's immediate context, then `IDXGIDevice3::Trim`. It
   makes no `ID2D1Device::ClearResources`: Direct2D's caches stay, within the stack's 32 MiB texture cap (below). A
   visible host or an open popup on the thread keeps the stack untrimmed; the host then makes step 3's `Flush` alone,
   with no `ClearState` and no `Trim`. What a popup retains (W2.4) holds its own references and survives the trim; the
   stack itself is kept.

Between steps 2 and 3 (plan item `W10.1`), the motions of the host's tree that hold a picture made for them land: a
`PageHost` transition (its snapshots and their device context), a `TabControl` page change (the picture of the page that
left), a panel's layout glide (the pictures of its removed children) and a `Tree` collapse (its ghost). Each lands through
the landing its control makes when it is itself hidden, and nothing else of the tree changes: a hidden window retires no
text layout, cell layout or measure for this. So the flush and trim of steps 3 and 4 return the pictures' memory too
(up to the page snapshot budget, 16 MiB, per transition), and the first frame after the show draws those motions at rest,
as the first tick after the show would have landed them. The host finds the holders first, by one walk of its tree that
calls nothing; a landing can then run application code (a `PageHost` detaches the page that left), so each holder is
landed only while it lives and is still in this host, none once the host has lost its root, and a host destroyed or
detached meanwhile does nothing more of the release. The walk enters the content of an `Expander` whose collapse is in
flight, which is no logical child any more and is still painted. `SetNativePresentationVisible(false)` lands them the same way, at the
call. The landing asks for no frame or wake while the window is unseen. A window with no such motion pays the walk alone.
Not covered: a window whose release does not run (hidden only through an ancestor, a redraw block, a host already released
in this unseen spell, the test switch that keeps memory) keeps a picture until its show, as before; a motion started while
the window is unseen makes no picture.

In `CompositionSwapChain` mode these steps may return nothing until the window's next show. DirectComposition may
still hold the chain after the commit of step 1, so the release, the flush and the trim leave its buffers allocated, and
they are freed when the next show gives the visual a new chain. One measurement (Release build, AMD Radeon, Windows 11
build 26300, a 1920x1080 window): a minimized or hidden window kept the chain's 10,485,760 B through the release, the
trim and 30 compositor frames; a Debug build on the same machine, and a Release build on another Radeon, returned them at
once. DxUi does not wait for the commit before the release (`WaitForCommitCompletion` blocked the UI thread 46.6 ms in
that measurement, at every minimize or hide) and does not wake while the window is unseen to release later. What this
mode promises for each hide or minimize: the host holds no swap chain while unseen; the process's video memory while
unseen is not above its level just before that hide or minimize; after the show or restore it is back at the level
before the window's first hide or minimize, plus the one-time step the device takes at the first (below), so the spells do
not add up. `HwndSwapChain` mode, the default, is not affected: its steps return the chain's memory while the window is
unseen.

In both modes the trim of step 4 leaves no growth: on the AMD Radeon measured (driver of December 2026, Windows 11 build
26300), the first hide or minimize of the FX13 window, shown again, leaves 503,808 B once and the next 40 leave nothing;
on the NVIDIA RTX 5080 of the same machine the first ends 49,152 B below the level before it and the next 19 leave
nothing (below).
The trim made `ID2D1Device::ClearResources(0)` until 19 December 2026, and that call is why it no longer does. On that
hardware, Release and Debug builds, every `ClearResources` of the shared stack followed by a shown frame left 2,097,152 B
of local video memory (2,600,960 B the first time), and private bytes grew about as much: 40 hides or minimizes, each
shown again, left 84,389,888 B in each mode, and only the release of the stack's device gave it back. The same call and
frame on a shown window, with no unseen spell, left the same 2,097,152 B. The Direct3D 11 debug layer's and DXGI's live
objects kept the same count by type from the first spell to the fortieth, so it is held below the Direct3D 11 runtime.
It needed a `Checkbox` or a `Toggle` with its text in the window (a `Label`, a `Button`, a `TextField`, a `Slider`, a
`ProgressBar` and a `Checkbox` without text left nothing), and it did not show on an `EmbeddedHost` drawing the FX13
view on a device of that adapter, nor on one on the NVIDIA RTX 5080 of the same machine (a window host cannot choose its adapter). A clear that spares what was used
lately (`ClearResources(1000)`, `5000`, `30000`) grew the same way when the window had drawn nothing for longer than
that time before the hide. What the trim gives up: on a 1920x1080 scene that fills Direct2D's caches (text in 8 families
and 16 sizes, 40 gradients, a Gaussian blur, a shadow effect and the library's transient surface with and without its
blurred backdrop), the level while hidden is 18,845,696 B without the clear and was 15,962,112 B with it: the clear
returned 2,883,584 B there, and never more than the 32 MiB texture cap (`kNativeDirect2DTextureMemoryBytes`) on any
scene. On the FX13 window on that Radeon the level while unseen is the same with and without it. WARP reports no video
memory and its private bytes show no growth either way.

On the NVIDIA GeForce RTX 5080 of the same machine (the default adapter there since 20 December 2026, driver of December
2026; the same FX13 window at 1920x1080 and the same source), neither Radeon figure holds. The clear left nothing behind:
over 6 and over 20 minimizes or hides, each shown again, in both modes, the first show ends 49,152 B below the level
before the first spell and each later one leaves nothing, alike with a `ClearResources(0)`, flush and trim after each
minimize or hide and without it (Release, one run each). And what the trim gives up is measurable: minimized or hidden,
that window holds 9,478,144 B without the clear and 9,216,000 B with it, which is what the closed window leaves, so the
clear returned 262,144 B of Direct2D's caches of that window while unseen (Release and Debug). The video memory tests
compare an unseen window with its closed window after a Direct2D clear made by the test, exactly, and before it within
1 MiB for what Direct2D's caches of that window keep.

A minimize gives the memory back inside its `WM_SIZE`. A hide gives it back one message later: it posts the host a
message of its own (`RedSalamanders.DxUi.WindowHost.HiddenRelease.v1`), and the steps above run when the window receives
it, if the host is still attached to that window and the window is still hidden. `DestroyWindow` hides a shown window
before `WM_DESTROY`, and DXGI ends the process with a fast fail inside `ResizeBuffers` on an `HwndSwapChain` whose window
is being destroyed (seen on Windows 11, on WARP and on hardware adapters). A destroyed window never receives the message,
and `WM_DESTROY` and a detach cancel it, so a window destroyed while shown, or hidden and destroyed before its next
message, releases its chain at its detach (`WM_NCDESTROY` included), without the shrink. A show before the message
(`WM_WINDOWPOSCHANGED` with `SWP_SHOWWINDOW`) cancels the release and keeps the chain, even if a redraw block on the
window, or a hide or redraw block of an ancestor, makes the window read as not visible when the message arrives; the next
hide posts a release of its own. A frame that `RenderInitialFrameForShow` presents while the window is still hidden
cancels it too, so that frame is still ready at the show; a window whose show then never comes keeps its chain until its
next hide, as it does when the frame is rendered after the release. A minimize meanwhile releases at once and the message
then does nothing; the hides of one unseen spell post one message; a hide made inside a frame is posted when that frame
ends (below). The price: a hidden window's chain stays allocated until its thread dispatches that message. DxUi installs
no hook on the application's thread for this. Two shows cancel nothing: a child window shown under a hidden parent, which
gets no `SWP_SHOWWINDOW`, and a show made inside the same frame as the hide, whose release is posted only when the frame
ends. There the window's visibility, at the message and at the frame's end, decides as before.

What is left: the message still reaches a window being destroyed when a handler pumps messages (a modal dialog, a
message box, a menu or drag loop, any `PeekMessage` with `PM_REMOVE`) after the hide `DestroyWindow` sends and before
the window's `WM_DESTROY`: in the application's handling of that hide's `WM_WINDOWPOSCHANGED`, of the activation
messages `DestroyWindow` sends between the two (`WM_NCACTIVATE`, `WM_ACTIVATE`, `WM_KILLFOCUS`, `WM_ACTIVATEAPP`), or, for
a child host hidden just before an ancestor is destroyed, in that ancestor's `WM_DESTROY` handler, which runs before the
child's. The shrink then runs on a window being destroyed, as before this rule.

A host releases once for each time it is unseen: a host that has released stays released, and a hide of an already
minimized window, a show that leaves it minimized and a repeated hide release, flush and trim nothing, until the host has a
swap chain again. Every flush is on DxUi's own context, never on an application's device.

A release whose step 4 was skipped because another host of the thread held a chain is owed that trim. When the last host
of the thread holding a chain lets it go by closing (its detach, `WM_NCDESTROY` included) while an owed host is still
minimized or hidden, the trim is made then, once for every owed host. A host shown again (a new chain) or a trim made
meanwhile settles what it was owed; a process-exit detach trims nothing.

Nothing a message delivered while the host is inside its frame does takes away what that frame uses. The frame is in
flight from the moment its resources are ensured until its render returns; a message can reach the host meanwhile through
anything the frame re-enters (a control's `Paint` that hides, minimizes, resizes or destroys its own window, a sent
message, a nested message pump). As with a whole-frame requirement raised while a frame runs (it is the next frame's), what
such a message asks for is recorded and carried out when the frame has ended: the unseen release (only if the window is
still minimized or hidden then; a hide's release is then posted, as any hide's is, since a frame can end inside a nested
message pump), the discard of the chain and target (a zero size, a detach, a device loss), the discard of
the device resources (a detach, a device loss) and the target a DPI change lets go. While any of these is owed, the frame
ends without presenting, as a frame whose tree changed under its paint does, so it never presents through a chain that no
longer exists and the next frame is whole. A detach during the frame also keeps the tree that frame paints until it ends. A
render asked for during the frame (a nested `WM_PAINT`, a capture) begins no second frame on the same target: its region is
invalidated again when the frame ends and painted by a frame of its own. Only a frame drawing an initial root-child batch is
abandoned by such a render: as stated for that batching, it submits no further batch, publishes no capture and presents
nothing, and the next whole frame starts a new batch sequence; any other frame goes on and presents. While the frame is in
flight `EnsureSizeDependentResources` neither creates, resizes nor discards anything. After a hide or minimize made inside a frame
the window holds what any hide or minimize holds, and the show presents a whole frame.

Before W9.2 a minimized window's chain was already released (its client area is 0x0, so the zero-size rule applied), but
its destruction was never submitted: the `Flush` after the release is what returns it (whatever the trim then does). DxUi releases the
chain and what Direct2D caches without a reference. What stays is the device's own: a D3D11 device that has presented
keeps a floor of local video memory until it is destroyed, whatever the window size. The floor depends on the adapter and
its driver, and DxUi promises no figure for it (the receipt records the hardware measured; WARP reports 0). Releasing
the stack's Direct2D device too would return only Direct2D's last share (measured: 135,168 B).

Not built (option A of W9.2): destroying the stack when the last chain goes. It would bring a minimized window to 0, but
every restore would then recreate the stack for every native host and popup of the thread, as after a device loss (W2.4
measured about 105 ms from attach to the first presented frame without a stack against about 1.5 ms with one, on
hardware). The developer decided on 29 November 2026: "Keep the device". The stack therefore stays alive while every window is minimized.

A real hide now holds the host's [frame schedule](#frame-schedule) at once, as a minimize does (before W9.2 a host hidden
with `SW_HIDE` noticed it at its next wake): releasing the chain therefore hands no every-frame request to a timer.

The release runs only on those two messages (a hide's at the message it posts). It arms no timer and no wait, and a
minimized or hidden host still wakes for nothing ([frame schedule](#frame-schedule)). A redraw-blocked window keeps its
chain. `WM_SETREDRAW TRUE` after a redraw block requests a whole repaint so that changes made while redraw was
suppressed reach the window.
A child host whose top-level window is minimized keeps its chain too: it receives no message at the restore, so it
could not present a frame in time. Both are stated limits, measured in the
[receipt](../../Measurements/PerformanceAndMotion_2026-11-13/W9.2/README.md).

The restore (`WM_SIZE` restored or maximized) and the show invalidate the whole window. A show made with `ShowWindow`
sends `WM_SHOWWINDOW`; a show made with `SetWindowPos(SWP_SHOWWINDOW)` sends no `WM_SHOWWINDOW` and is handled through
`WM_WINDOWPOSCHANGED`, which invalidates a window that holds no chain even where the show exposes nothing. The render that
follows creates the chain again at the current client size and DPI and presents a whole frame: a new chain sets the
whole-frame rule (`_forceFullPresentAfterBufferReset`), whatever region the paint names. A hidden window kept its chain
before W9.2, so a show after a hide cost nothing; now it costs a chain creation and a whole frame, and an application that
hides and shows a window often pays that on every show (the receipt measures it). A composition chain becomes its
visual's content, in one commit, after its first `Present` with result `S_OK`. Each chain has its own first-frame and
commit state. A recovery timer for an earlier chain or attachment cannot advance the new one. A commit that fails arms the
[recovery retry](#shared-device-stack) (one frame, doubling to one second); the retry commits again and asks for a frame, so an idle window
does not wait for another invalidation. Until a commit succeeds the visual shows nothing of the new chain (the
diagnostics-only seam that injects the failure makes no `SetContent` and no `Commit`, so a test sees exactly that). A restore to another size, a
DPI change while minimized and a device loss while minimized take the same path. A failed creation at the restore leaves
no chain: an ordinary failure is retried at the next paint, a device loss takes the
[device-loss path](#shared-device-stack) and its recovery retry.

What a restore costs: one swap-chain creation, which a minimized host already paid before W9.2 (a minimized window's
client area is 0x0, so the zero-size rule released the chain), and, after a trim, the Direct2D resources the first frame
creates again. A shown idle window is not trimmed: the measured cost of the next frame is in the receipt.

Direct2D's texture caches on the shared stack are capped at 32 MiB (`ID2D1Device::SetMaximumTextureMemory`): Direct2D
purges its image caches and cached texture allocations once they pass that, instead of at its default. The cap is per
thread's device, not per window: every native host and popup of the thread shares it, so an application with many
windows on one thread shares 32 MiB of Direct2D caches among them. The receipt records the steady-state use of the
heaviest fixtures under it.

`QueryNativeVideoMemory` reports the process's local and non-local usage and budget on the adapter of the calling thread's
stack, for receipts and an application's own budget decisions. A software adapter (WARP) reports zero usage. DxUi
registers for no budget-change notification: it would need a wait armed while the window is idle. Work counters
`memory.swapChainsReleasedUnseen`, `memory.deviceTrims`, `memory.direct2dClears` and `memory.immediateContextFlushes`
count the work. Tests: `Controls.Tests.VideoMemory.cpp` (WindowHost suite).

### Compositor layers

Status: library-internal mechanism, first slice (performance and motion plan item W5.9); no public API, and no control
uses it, so nothing an application sees changes. In `CompositionSwapChain` mode a native host can hold a subtree in a
DirectComposition surface of its own, the content of a child visual of the host's root visual, instead of painting it
into the main surface; the compositor then draws that layer above the main surface
(`src/Controls/DxUi.CompositionLayers.h`). Only a diagnostics test seam promotes a subtree (a child of a `PopupLayer`),
with offset 0 and opacity 1, and the whole layer is painted again in every frame whose paint area meets it. A subtree a
layer cannot show as the main surface would stays in, or goes back to, the main surface: under a `PageHost` transition,
under the device-scale paint of a translated subtree ([render effects](../UI/UI_ControlsAndLayout.md#render-effects)),
which includes the content of a `ScrollPanel` scrolled away from 0 at 125, 150 and 175%, with a blurred backdrop pane or a popup material surface inside it, under an ancestor transform other than a
translation at unit scale, under an open Direct2D layer, or with render effects of its own (a scale, rotation, render
offset, opacity below 1 or clip). A layer sent back by a page transition, an open Direct2D layer, a popup material or a
backdrop pane is never painted again: its visual keeps the picture it showed until it goes (a refused material paint is
never published). A `PageHost` transition stays at its start, where its outgoing page shows the card as the layer does,
until no layer is left under its pages, and then runs its whole length from there. An embedded host and a host in `HwndSwapChain` mode never
create the layers' state, and without it a panel's paint pays one null test. A native host frees the layers' state at the
end of a frame that leaves no layer, no visual removal and no commit waiting (and no device loss to report), so a panel's
paint is back to that one null test once the last layer is gone; a later promotion makes the state again. The layer bytes
the diagnostics report count every layer surface alive: each layer's newest surface, the surface its visual shows until
the commit that shows the newest, and the surfaces of visuals taken out until their removal is committed (the records and
staging textures kept for tests are not counted); the work counter of layer bytes counts the surfaces made and only
grows. Promotion by the controls themselves,
moving and fading a layer in the compositor, and its use by motion are planned work, not built.
