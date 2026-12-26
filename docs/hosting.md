# Hosting, input and lifetime

The [allocation/exception policy](../Specs/Core/Core_FailureHandling.md) requires explicit checked refusal or
host fatal diagnostics for unexpected C++ exceptions. API 5 implements the runtime and example host; the
[recorded x64 library scope](../Measurements/FailurePolicy_2026-11-06/README.md) is qualified at
`f6791b5070efd1fa8dc86601bc9422ae9a321d2e`. Native ARM64 execution, formal performance-policy qualification and
each application's product integration remain separate. Earlier exception-recovery receipts do not establish
the new fatal-stack/dump behavior.
Returned HRESULT recovery described below applies to checked/native failures, not catch-and-continue on a throw.
DirectWrite may handle a C++ exception internally while lazily formatting a long source line. Prepared layout
metrics isolate that synchronous native call; successful source/caret geometry remains usable and an HRESULT
refusal preserves the previous layout. SDK allocations and escaping native exceptions still use the host fatal
policy. Applications must not add an allowance around their entire preparation or message loop.

Clipboard paste defaults to Unicode text when text and a bitmap coexist. An application that supplies bitmap
handling can opt into `TextClipboardPreference::ImageFirst` through `ControlHost::SetClipboardPreference`
for native controls and `TextInputServices::SetClipboardPreference` for its embedded text service. File lists
retain priority. The choice happens during one clipboard ownership attempt; a declined image preserves the
selection and source. Existing clipboard interfaces remain valid, and a custom transport can implement the
additive `PrioritizedStructuredTextClipboard` interface to choose among its offered formats.
Rendered HTML clipboard coverage uses independent UTF-8 wire vectors, an immutable Chromium producer example
and the actual bytes/NUL in privately owned HGLOBAL storage. These checks leave the desktop clipboard alone;
physical interoperability remains a separate acceptance step. See the [format-oracle contract](../Specs/Testing/Testing_Validation.md#independent-format-oracles).

For a deterministic native software-rendering host, call `Attach(hwnd, {.forceWarp = true})` before creating
other native graphics on that UI thread. Default peers inherit the thread pool's selection. An incompatible
forced request returns false with `ERROR_INVALID_STATE` and preserves existing attachments; detach the last
attachment before selecting another pool policy. An unattached host used only to measure text creates no
native graphics and never blocks that choice. Device replacement preserves WARP. The default option retains
hardware creation with its existing WARP fallback. This option does not create an embedded device or scheduler.

Device creation preserves native HRESULT failures and the existing retry without an unavailable optional debug
layer. The synchronous D3D11 call permits exceptions handled inside the driver; exceptions escaping into DxUi
still enter the host fatal path. No application-wide exception allowance is needed.

`AttachOptions::batchInitialRootChildren` is an opt-in native swap-chain policy (default false).
During an initial full draw after creation or resize, it may flush between visible direct children
of a root `Panel`, up to eight intermediate flushes. Nested panels and embedded hosts do not
use this policy. Remaining children and overlays retain their order. A failed flush suppresses
presentation and remains pending for recovery; see the [native host contract](../Specs/Rendering/Rendering_Win32Host.md).
PageHost's current page participates in Tab traversal and UI Automation, including child patterns, labels and
point hits. Outgoing transition pages are visual-only. Unhandled native keys continue to the application's window
procedure; host animation ticks request further scheduling independently of repainting changed control pixels.

Call `EmbeddedHost::AdvanceAnimation` with your application's milliseconds, from any epoch, when the view's
`GetAnimationRequest()` asks for it (see [input, DPI and animation](#input-dpi-and-animation)). The view's animation
clock, `ControlHost::GetAnimationTickMs()`, advances by the difference between consecutive ticks and stands still while
the view is idle, hidden or zero-sized: the first tick after such a pause, or after a new attachment, only sets the
baseline. Every control stamps its transitions with that clock and `Tick` receives it, so no
application epoch, zero or near the top of the range, changes what a transition shows. Natively the clock is the UI
thread's animation dispatcher timeline, which a paced frame advances to its predicted present time. A custom control stamps its own transitions with `host.GetAnimationTickMs()`;
input timing such as double clicks uses real time, never this clock.

A control asks for its own ticks, and the host ticks only the controls that asked: call `host.RequestAnimation(*this)`
to be ticked on the next frame and on every frame while `Tick` returns true, or `host.RequestAnimationAt(*this, dueTickMs)`
to be ticked once when the animation clock reaches `dueTickMs` (a caret blink, a delay) with nothing woken before, and
`host.CancelAnimation(*this)` when nothing is pending any more. `RequestAnimation()` without a control still works: it
ticks the whole visible tree once, and each control whose `Tick` returns true keeps ticking on its own, but it costs a
walk of the tree, so name the control instead. A native host whose window is hidden or minimized, or whose presentation
the application hid, holds its requests and is not woken; a deadline that passed meanwhile fires once when it is shown.
A hidden control keeps its request without being ticked and is ticked again when shown, so a transition finishes. Call
these methods on the host's owner thread: from another thread they do nothing and set `ERROR_INVALID_THREAD_ID`.
See [window hosting](../Specs/Rendering/Rendering_Win32Host.md#frame-schedule). Carets need none of this: the host's
[caret clock](../Specs/Rendering/Rendering_Win32Host.md#caret-clock) arms one deadline per blink of the focused
`TextField`, editable `ComboBox` or `RichTextEditor`, following the user's blink time, caret timeout and reduced motion.
Device replacement and detach release owned graphics without clearing or flushing the application's immediate
context; composition retains its documented pipeline-binding behavior.

## Embedded view

The application creates a D3D11 device with `D3D11_CREATE_DEVICE_BGRA_SUPPORT`. Call
`GraphicsDevice::Create(device, pool)` and `view.Attach(pool, callbacks)`, checking both HRESULTs. `callbacks.nowTickMs`
(your clock, the one you pass to `AdvanceAnimation`) is required; see [input, DPI and animation](#input-dpi-and-animation).
Share one pool per device generation; each `EmbeddedHost` owns an independent control tree and cached BGRA surface.
All view/pool operations and destruction occur on the UI thread. The pool retains COM references to the supplied
device; the application owns immediate-context scheduling and presentation.

1. Build the tree and apply `view.Controls().SetTheme(...)`. `MakeDefaultThemePalette(true)` selects a dark palette;
   use `false` for light. Apply the application's reduced-motion and high-contrast policy explicitly.
2. Model, input, theme or geometry changes mark the view dirty. A borrowed `requestPreparation` callback requests
   host work. It is coalesced, may retire or replace retained controls, and its context must outlive attachment.
   During mutating input, the wake waits until the outermost dispatch finishes callbacks and cleanup, then runs
   before that dispatch returns. Direct control setters outside input still notify synchronously. Retain the
   owning EmbeddedHost until the call returns; a preparation callback must not destroy or re-enter it.
3. Before scene drawing, call `view.Prepare(widthPixels, heightPixels, dpi)`. It performs changed layout and raster
   work. S_FALSE means already clean, hidden, zero-sized, or that cooperative content preparation remains pending. When NeedsPreparation() is true, honor the next owner-turn request and call Prepare again; do not spin. A failed HRESULT suppresses input/composition until preparation succeeds; handle the failure instead of repeatedly retrying in a tight loop. E_ABORT is the exception: a callback superseded the frame (it replaced the root or changed the tree mid-pass), and the view has already requested another preparation, so skip this frame composition and prepare again on that request. A deterministic content failure returns its failure HRESULT (E_ABORT from content is reported as E_FAIL), stays dirty, and does not schedule an automatic retry; an owner may retry with bounded backoff.
   A surface update also changes the borrowed immediate context, including unbinding PS shader-resource slot 0 and output-merger render targets. Rebind application state after preparation; pipeline mutation is not limited to Composite.
   Optional control visual preparation is separate from content preparation: it may retain bounded visual resources, but it does not mark content geometry changed, publish text-input/UIA geometry, or hold input readiness pending.
   Unfinished optional visuals request another owner turn. `NeedsPreparation()` may
   remain true while `Composite` can already use the current coherent surface;
   native hosts likewise schedule the next visual turn after presenting that frame.
4. Bind the application's render target, then call `view.Composite(context, viewport)`. It binds its required
   pipeline state and draws the prepared texture. It changes D3D state: rebind your state for subsequent drawing.
5. Present through the application. DxUi embedded mode owns no HWND, swap chain, timer, worker or presentation loop.
   Submit the immediate context every frame (Present does it; call `Flush` when you compose offscreen without
   presenting): DxUi never flushes your context, and an unsubmitted software (WARP) context keeps every frame's queued
   work and released surfaces in process memory.
   A view makes one surface for each pixel size it is prepared at and releases the previous one, so a view that goes
   through many sizes (a live resize) hands the driver many released surfaces. Drivers keep internal buffers for later
   rendering, and those count in your process's memory. DxUi does not hold them: hiding a view, detaching it or
   replacing its device does not return them. An application that presents needs nothing more. One that renders views
   without presenting from that process, or that wants the memory back as soon as it goes idle, calls
   [`IDXGIDevice3::Trim`](https://learn.microsoft.com/windows/win32/api/dxgi1_3/nf-dxgi1_3-idxgidevice3-trim) on its
   own device at that moment; the first frames afterwards pay a brief cost. DxUi never trims your device.

The view's surface persists between preparations, so a preparation repaints only what changed since the last one: the
painted extent of each control that was invalidated, moved or changed hover, in at most eight rectangles; a host-level
change (`ControlHost::Invalidate`, theme, DPI, size, tree changes, a device replacement) repaints the whole surface
([paint region](../Specs/Core/Core_PerformanceAndResources.md#paint-region)). `Composite` still draws the whole surface.
A trace session's prepare-end event reports the pixels that preparation repainted, no longer always the whole surface.
Controls you derive declare how far they paint outside their bounds ([controls](controls.md)); until they do, their
changes repaint the whole surface as before.

Clean `Composite` does no allocation, layout, shaping or readback. DPI must be 48..768; the per-view surface limit
is 64 MiB, and because a resize allocates the replacement before releasing the old surface the replacement peak is
at most 128 MiB (`GetStatistics().replacementPeakBytes`). A hidden or zero-sized view holds no surface. Check summed
memory before creating many views. If two simultaneous layouts need distinct hit rectangles or sizes, create two
views sharing the pool and bind both to the same model.

The sample refreshes its text client after accepted input, focus changes and completed preparation, rather than
after every window message. It owns mouse-leave tracking and forwards Leave, and it notifies text services when
its window moves without copying the text again. Its native mouse capture follows the current logical capture,
including capture established by a release callback.

## Input, DPI and animation

Pass view-local physical pixel coordinates to `DispatchPointer`. Convert application screen/client coordinates
through the actual displayed viewport transform, including animation offsets. Pass Move/Down/Up/Wheel/Leave/Cancel
and the appropriate modifiers. Set `pointer.device` to the contact's device so a touch drag gets touch feedback (a
slider's touch halo): for a mouse message your window received, `PointerDeviceFromMessageExtraInfo(GetMessageExtraInfo())`
while you handle it. An event that names no device is the mouse. If your window handles `WM_POINTER*` for touch and pen,
also set `pointer.id` to `GET_POINTERID_WPARAM(wParam)` and, for a pen, its pressure (`POINTER_PEN_INFO::pressure / 1024`),
tilt and barrel button: two contacts down at once then keep separate capture, `Cancel` or `Leave` with an id ends that
contact only, a `Cancel` naming no contact leaves a second contact's gesture alone, and a touch while your pen is in range
is rejected (see [touch and pen contacts](../Specs/UI/UI_InputAndAccessibility.md#touch-and-pen-contacts)). Pointer id 0
names no contact: it is never tracked and acts as the mouse. The host tracks at most 10 contacts at once; an event of a
contact it does not track (one beyond the 10, one whose `Down` it never received, one a `Cancel` ended) reaches no
control and `DispatchPointer` returns false for it, except the `Leave` of the contact whose events gave the hover, which
ends that hover and returns true. A pen `Move` with a nonzero `pressure` or a held button in `modifiers` is in contact:
a pen whose `Down` never arrived does not start hovering. While a contact is pressed as primary, mouse events (id 0)
other than the wheel are consumed and return true, and so is the rest of a mouse press consumed that way, until its `Up`
or `MiddleUp` with no button left in `modifiers`. The embedded host has no long press.
A touch or pen drag pans `ScrollPanel`, `Grid` and `Tree` and flings at the release (see
[scrolling feel](../Specs/UI/UI_InputAndAccessibility.md#scrolling-feel)); the fling's velocity is fitted on the samples'
times. Set `pointer.timeUs` to each sample's time in microseconds on one steady clock (for `WM_POINTER*`,
`POINTER_INFO::PerformanceCount` converted with `QueryPerformanceFrequency`); left at 0, the host stamps the event
with your application clock (the time you last passed to `Tick`, in microseconds), never with the system's. Samples
stamped alike give no fling, so either set `timeUs` or advance your clock between the samples of a drag.
A touch drag on a `Tree` pans and never reorders rows; a pen reorders only with its barrel button pressed or inverted.
A native window host does this itself: it handles `WM_POINTER*` for touch and pen in its client area, so Windows promotes
none of them to mouse messages, and turns a touch held still for 800 ms into a right click when it lifts. Pass MiddleDown/MiddleUp too: the release reaches the control
(`OnMouseMiddleUp`), and a captured primary drag that the control let a middle press join keeps its capture until the
last of the two buttons is up. A paint-dirty view still accepts hit-tested pointer gestures while its geometry is
coherent; Prepare before composition, and after bounds, tree, visibility or enabled changes that bump the interaction
revision. Pending intrinsic layout does not bump it. Keys, characters and text-service calls go to the focused control
between preparations too; a hidden or suspended view, one never prepared, or one a failed callback suspended until its
next preparation refuses them. A host that arranges all live bounds itself can instead call
`PrepareInteraction(widthPixels, heightPixels, dpi)` between gestures, at the last successfully painted extent/DPI.
It acknowledges input geometry without painting or publishing text/UIA bounds. Pixels stay dirty for the next
frame's full `Prepare`. Initial/failed preparation, hide/zero extent, device replacement and a changed size/DPI still
require full preparation. Do not acknowledge a partial layout or geometry that only painting computes. Cancel on capture loss.

Embedded structure and control-property notifications are coalesced and delivered from an MTA through COM-marshalled
STA providers. Keep pumping the application's owner thread while a client reads or invokes a control. A held event
callback does not block `UpdateAccessibility`; pending property changes preserve the first old and latest new value.
`LabeledBy` relationship values are marshalled with the sender and resolve only their original live label identity.
These notification batches hold no prepared Tree row snapshots. Source admission and final-release scheduling remain
the consumer's responsibility; native library fixtures do not qualify a product's source budget or screen reader.
Captured drag continuation may update a draft between paints. Moving, removing, hiding or disabling the captured
control or its ancestors cancels capture; arranging only a sibling preserves it when its bounds and availability
are unchanged. A view resize or DPI change still requires full preparation and cancels capture.
This also applies to a child dragged through nested ScrollPanels: hiding or disabling the actual child or an
ancestor cancels its draft once, even while the panel holding host capture stays interactive.

Use `DispatchKey` and `DispatchCharacter` for basic keyboard/character input. Forward
`VK_PACKET` key-down/key-up and each translated UTF-16 `WM_CHAR` unit unchanged and in order; a supplementary
scalar can have a separate packet transition for each unit. Editors buffer the lead privately across packet and
bare modifier keys, then publish one complete scalar. Navigation/editing commands still cancel a pending lead.
For a raw Win32 pump, dispatch a Return/Space keydown once with an `EmbeddedKeyDispatchReceipt`, then call `ShouldTranslateCharacter(receipt)` before
`TranslateMessage`. Translate only when it returns true; send the resulting `WM_CHAR` through the bare
`DispatchCharacter` overload. This preserves the OS keyboard layout and prevents a handled command from producing an
editor character. The query is non-consuming and validates the original view, root, focus owner and permission at the
time of the query.

If a transport can retain the exact key/character association itself, pass that keydown's receipt to the correlated
`DispatchCharacter` overload instead. Keep a separate receipt per keydown (including repeats) and retain it across
key-up. The correlated overload consumes a matching stale character without retargeting; a foreign or mismatched
attempt is rejected and leaves the receipt available for its correct view/character. Do not retry a rejected
correlated character through the bare overload. A false return does not prove a matching receipt remains
unconsumed: the receipt is reset before `OnChar`, which may return false. Before a transport begins passing
correlated receipts, repair and test that post-consumption outcome so it reports the character handled and cannot
cause a fallback or duplicate delivery. An unexpected exception from `OnChar` takes the host fatal diagnostic path;
it cannot be repaired or retried by the transport. The bare overload remains independent committed text input and is
appropriate for standalone characters, including Unicode and IME paths that are not translated from Return or Space.
An explicitly accepted editor Return and an unhandled text-input key can still insert once into the same focused owner.
Nested key dispatches must use distinct receipt objects. Reusing one object for overlapping calls invalidates its
association when the outer call completes, so neither call can authorize a delayed character through that object.
The embedded API is not a complete IME, text-store or UI Automation bridge: the consumer must supply the integrations
described in [input and accessibility](../Specs/UI/UI_InputAndAccessibility.md). Native ControlHost has separate HWND services.

`GetAnimationRequest()` says when the view next needs your clock, and `AdvanceAnimation(nowTickMs)` ticks what is due
and returns the next request (API revision 6). The view owns no timer: you decide when to call. A request is one of:

- `None`: nothing to advance. Sleep until input, your own model changes or the `requestPreparation` callback.
- `Continuous`: advance on every frame you present (a transition, an indeterminate progress bar).
- `Deadline`: advance once when your clock reaches `dueTickMs`, which is on the clock you pass to `AdvanceAnimation`. It
  may already have passed (advance at once); it is 0 for the first advance after a pause, which only takes the
  baseline. An advance before it ticks nothing and returns the same deadline. A deadline your clock can never reach
  (it is at the end of its range) is reported as `None`, so no loop spins on it.

Attach the view with your clock: `EmbeddedCallbacks::nowTickMs` returns your current milliseconds, on the same clock you
pass to `AdvanceAnimation` (`Attach` refuses a view without it). Between advances the view reads it wherever it takes a
time stamp (a keystroke restarting the caret, a pointer resting on a tooltip target, a transition started from input or
a setter), so a stamp is never older than the call that takes it, whichever loop you run; a read never moves time back
and never crosses the baseline a pause leaves for the next advance. Keep it cheap and do not call into the view from it.

The view remembers the request it last reported, from `GetAnimationRequest` or `AdvanceAnimation`, and calls
`requestPreparation` when it needs you sooner (something after nothing, every frame after a deadline, an earlier
deadline): sleeping until the last request you read is therefore always safe, and the callback is the one thing that
can wake you early. Read the request after that callback; reading costs nothing (no tree walk, no tick). A call that
can only make your request later or `None` (hiding the view, a cancel) needs no callback: sleeping on the old request
then costs at most one wake that ticks nothing, which reading the request after your own call avoids. Inside an
advance, a callback that advance raises sees the due requests being ticked: use the request `AdvanceAnimation` returns.

Motion nobody can see costs you nothing: a library control scrolled out of every viewport, or hidden, holds its motion. A
transition then asks for one deadline, when it settles; an indeterminate progress bar asks for nothing, so a view whose
only motion is unseen reports `None` and you sleep. When it is seen again (a scroll, a tab selected again), `Prepare`
ticks it to the view's time before painting it and calls `requestPreparation` if it needs frames again, so the first frame
that shows it is never late and you never poll for it. That time is your clock's at that preparation: a progress bar that
was your view's only motion shows the phase your clock gives then, not the one it left with ([unseen motion](../Specs/Rendering/Rendering_Win32Host.md#unseen-motion)).
Your clock is the motion clock, hitches included: a long gap between two advances moves every transition by the whole gap.
To protect your users from a jump after a stall, clamp the delta you pass (for example to 50 ms, as the native host does).

Three loops are enough, with `now` your clock in milliseconds:

```cpp
// Poll every frame: what revision 5's NeedsAnimation() allowed. Correct, but wakes every frame while anything waits.
if (view.GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None)
    static_cast<void>(view.AdvanceAnimation(now));

// Sleep until the request: advance when due, then sleep until the next one or until the callback wakes you (input you
// dispatch yourself may also end the sleep; reading the request again then is harmless).
DxUi::EmbeddedAnimationRequest request = view.GetAnimationRequest();
using Kind = DxUi::EmbeddedAnimationRequest::Kind;
if (request.kind == Kind::Continuous || (request.kind == Kind::Deadline && request.dueTickMs <= now))
    request = view.AdvanceAnimation(now);
const uint64_t sleepMs = request.kind == Kind::None         ? INFINITE
                         : request.kind == Kind::Continuous ? frameMs
                         : request.dueTickMs > now          ? request.dueTickMs - now
                                                            : 0u;

// A message loop with one timer (as in Samples/EmbeddedControls): after every frame (the callback asks for one) and every
// WM_TIMER advance, set the timer from the request: KillTimer for None, the frame period for Continuous, dueTickMs - now
// (at least USER_TIMER_MINIMUM) for a Deadline. A waitable timer works the same way with an absolute due time.
```

A focused caret at the Windows default blink time therefore costs two wakes per blink period, and none after the caret
timeout; an idle view costs none. A tick marks the view dirty
only when a control changes visual state (an indeterminate progress bar on every tick, a caret only when its blink
phase flips), so check `NeedsPreparation()` after ticking instead of preparing unconditionally. A caret blinks at the
user's caret blink time until the caret timeout and is steady when read-only or under the theme's reduced motion; a
steady caret requests nothing. The view has no window to receive `WM_SETTINGCHANGE`: call
`Controls().RefreshUserSettings()` when your window receives it, which re-reads every user setting the view keeps (the
caret blink time and timeout, the tooltip hover time; see the
[caret clock](../Specs/Rendering/Rendering_Win32Host.md#caret-clock)). A clean `Prepare`
returns `S_FALSE`. A hidden or zero-sized view requests nothing; showing it again requests a baseline advance when
anything was held. Call `SetVisible(false)` when a view is unavailable:
hiding, like preparing a zero extent, releases the cached surface (`GetStatistics().surfaceBytes` becomes 0), and
the next visible sized `Prepare` allocates one surface and re-rasterizes the content. `cachedBrushes` and
`cachedTextFormats` report the bounded per-view caches (256 solid brushes, including those a running color transition
reuses, and 256 configured text formats; at preparation start a cache above its bound releases what neither of the last
two preparations used). `retainedTextLayouts` and `retainedTextLayoutUnits` report the text layouts controls keep between
frames and the UTF-16 units they shape; `retainedBitmaps` and `retainedBitmapBytes` report kept bitmaps and decoded
images other than the surface; `pageSnapshotBytes` reports the part of them a `PageHost` transition holds (its
snapshots of the outgoing page and the connected element, at most 16 MiB per `PageHost`, 0 outside a transition;
`DXUI_HAS_PAGE_SNAPSHOT_STATISTICS`). These are counted when you call `GetStatistics`, so query them outside your frame
loop's hot path; hiding a view returns a Grid's layouts and the surface. `DXUI_HAS_RETAINED_RESOURCE_STATISTICS` marks
headers that have these fields. A Grid's single-line cells draw from the glyph runs captured from their layouts and keep
no layout, so `retainedTextLayouts` does not count them; `retainedGlyphRunCells` does (`DXUI_HAS_RETAINED_GLYPH_RUN_STATISTICS`
marks headers that have it), and their storage is in `retainedCacheBytes`. `retainedCacheEntries` and `retainedCacheBytes` total every cache DxUi keeps for the
view and its controls (bytes are the storage DxUi itself holds; DirectWrite and Direct2D objects are not included), and
`largestTextHistoryBytes` reports the undo and redo history of the TextField or editable ComboBox that holds the most
(each keeps at most 4 MiB, unless a single edit of a text over 2 Mi units needs more on its own); `DXUI_HAS_RETAINED_CACHE_STATISTICS`
marks headers that have them. The view also keeps one text layout for each plain-text string (labels, captions, list
rows) its last preparation drew, so a repaint that only changes hover or values does not lay text out again; those
layouts count in `retainedCacheEntries`, not in `retainedTextLayouts`, are created only inside `Prepare`, never in
`Composite`, and are released when the view is hidden or detached. Change layout in DIPs and pass the new physical extent/DPI to Prepare; do not rasterize at each
intermediate animation scale. Theme and layout changes need refreshed docs/gallery when changing the library.

Embedded text is drawn grayscale, since the view's surface is premultiplied. To draw it with the ClearType tuning (gamma,
contrast, pixel geometry) of the monitor that shows the view, call `view.SetTextRenderingMonitor(MonitorFromWindow(hwnd,
MONITOR_DEFAULTTONEAREST))` once, and again when the window moves to another monitor (`WM_DPICHANGED`, or a move that
changes `MonitorFromWindow`) or receives a font-smoothing `WM_SETTINGCHANGE`; never per frame. The next `Prepare`
repaints with those parameters. Without that call, or after `SetTextRenderingMonitor(nullptr)`, no parameters are bound.
A native host does this itself: it follows the user's ClearType setting (grayscale when ClearType is off) and its
window's monitor, refreshing on `WM_SETTINGCHANGE`, `WM_DPICHANGED` and `WM_MOVE` that you forward to `HandleMessage`.

Tooltips wait for the user's mouse hover time (clamped to 100-2,500 ms), then show for 5 seconds; the view is ticked only
at those two deadlines, so the request is that deadline while one is pending and an application that sleeps until it
wakes twice per tooltip. Hiding the view drops a tooltip that has not shown yet; a shown tooltip's hide keeps the time it
had left, since the view's clock does not count hidden time. A view reads the hover time once; when your window receives
`WM_SETTINGCHANGE`, `view.Controls().RefreshUserSettings()` reads it again for the next tooltip. A native host attached
to a top-level window does this itself; Windows sends `WM_SETTINGCHANGE` to top-level windows only, so for a host
attached to a child window, forward the message to its `HandleMessage` or call `RefreshUserSettings()` (see
[user settings](../Specs/Rendering/Rendering_Win32Host.md#user-settings)).

## Native HWND host

Use `ControlHost` (`WindowHost` is its compatibility alias) with a caller-owned HWND. After the HWND exists,
call `Attach(hwnd)` and check its boolean result, then install the tree and theme. Forward appropriate window
messages through `HandleMessage(hwnd, message, wParam, lParam, handled)`; return that result when handled and
otherwise continue normal window dispatch. This mode owns native graphics, text/accessibility and presentation
services. The application still owns the top-level window and event-blocked message loop.

When the host cannot recreate its device or swap chain, or loses the device, it retries by itself: it arms a one-shot
timer on the attached HWND (its timer procedure runs from your message loop's `DispatchMessage`, not from your window
procedure) that repaints after one frame, doubling the wait on each further failure up to one second, and a successful
present resets it. Keep dispatching messages; nothing else is required. An embedded view keeps no timer: its failed
`Prepare` returns the HRESULT and you schedule the next one.

The host paces its frames to the display ([frame pacing](../Specs/Rendering/Rendering_Win32Host.md#frame-pacing)): its swap
chain has a frame-latency waitable object at latency 1, and a frame is presented only when the previous one has left the
queue. So `UpdateWindow` or `RedrawWindow(RDW_UPDATENOW)` on the host window no longer guarantees a presented frame when it
returns: when the chain cannot take a frame yet, the paint is validated and rendered by the host's next paced frame, at most
one refresh interval later while the desktop composes, together with anything invalidated meanwhile, in order. The first
frame of a window is never deferred, and `RenderInitialFrameForShow` waits briefly for the chain instead of deferring, so a
window shown after it shows its content. The paced frame is a message the host posts to its own window from a thread-pool
wait; keep dispatching messages, as for every other host timer. Animations on the host advance to the compositor's
predicted present time. An embedded view is unchanged: you decide when to advance, prepare and present.

The host repaints and presents only what changed ([partial present](../Specs/Rendering/Rendering_Win32Host.md#partial-present)):
an invalidation of a control puts its painted extent into the window's update region, and the frame clears and repaints
those rectangles, together with anything Windows itself invalidated, and passes exactly them to `Present1`. Pixels outside
the rectangles are never read or drawn, so do not draw into the host's swap chain yourself: only a whole frame
(`ControlHost::Invalidate`) repaints over such drawing. `RedrawWindow` and `InvalidateRect` work as usual (the rectangles you
name are repainted, the whole window for a null rectangle). The host presents a whole frame by itself whenever the swap
chain's buffers may not hold the previous frame: the first frame, a resize, a device loss, a DPI change, a show or restore, a
present that did not return `S_OK`, and a render that drew without presenting (a capture paints a whole frame of its own). Work counters and trace present events
report which presents were partial.

When the attached HWND is a child window, forward top-level ancestor movement
(for example, from the owner's `WM_WINDOWPOSCHANGED` handler) with
`host.NotifyTextInputLayoutChanged(host.GetFocusControl())`. Moving an ancestor
changes text's screen coordinates without sending `WM_MOVE` to the child.
The notification ignores a control that does not own the active text session;
call it on the attachment's UI thread after the new position takes effect.
This forwarding is application-owned: DxUi does not install ancestor hooks.
Physical IME candidate-window placement still requires the named input checks.

An application that knows native presentation is unavailable can call
`SetNativePresentationVisible(false)` on the attachment owner thread, then restore `true`
when needed. The default is true per attachment. The signal suppresses native drawing and
animation while preserving logical tree/input/accessibility state; resuming requests a full
frame without activation. Check the HRESULT; an unchanged signal returns `S_FALSE`.
DxUi does not detect covering windows. Embedded views continue to use `SetVisible`.
See the [native visibility contract](../Specs/Rendering/Rendering_Win32Host.md) and
[upgrade guide](upgrade.md#optional-host-features).

After application accelerators and TSF pretranslation, pass each message to
`host.DispatchKeyboardMessage(message)` before calling `TranslateMessage`. When
it returns true, continue the loop: it already dispatched that exact attached
HWND's Return/Space key once through the real window procedure. It translates
only when the original text-input owner still owns an explicitly permitted
character. Foreign/child HWNDs, system keys, IME-owned keys and other messages
return false and retain the ordinary translation/dispatch path. This boundary
prevents a toolbar command that returns focus to an editor from typing its own
activation character into the editor's retained selection.

During active native IME composition, unmodified Return and Space remain owned
by the input method for both TextField and RichTextEditor. The hook returns false
without dispatching or translating either key; native key-down/key-up routing
also keeps them out of retained control and host command callbacks. Keep the
ordinary IME/TSF pretranslation path. After composition ends, Space produces its
ordinary single character, and Return resumes the control's normal behavior.
Modified-key routing and standalone committed IME characters are unchanged.

```cpp
if (host.DispatchKeyboardMessage(message))
    continue;
TranslateMessage(&message);
DispatchMessageW(&message);
```

Custom text controls that handle Return/Space to reserve a later translated
character call `host.AllowTranslatedCharacter()` inside that key handler.
Handled commands do not grant this permission. Unhandled text-input keys are
permitted by the host; the built-in multiline TextField and RichTextEditor
explicitly reserve Return. Permission is scoped to one synchronous key route,
including nested dispatch, and expires on failure or ownership retirement.
`HandleMessage` alone retains the existing transport API; a pump that translates
before dispatch has no reliable character provenance and must adopt this hook
to obtain the activation ownership guarantee. DxUi's modal loop adopts it.

An explicit focus request made from a control or host callback supersedes its outer request. Focus callbacks
complete without throwing and overrides call their base handler. Expected refusal uses the documented explicit
result; unexpected exceptions require the host fatal diagnostic path. Published source `5fc4d4c` still contains
standard exceptions with a base-state/dispatch fallback; that is legacy behavior awaiting the failure-policy
migration, not a guarantee of the new contract. Reset and root replacement retire the old interaction state without taking HWND
keyboard focus from another window, and a callback may choose a successor in the newly installed tree.
Removing an editor from its host focus notification immediately retires its native text session and cache.
While the window holds the foreground's keyboard focus, moving focus between its controls (or a tree's items and a
grid's rows) raises the UI Automation focus change a screen reader follows. The window's own activation is reported by
the system's focus event, which UI Automation answers from the fragment root's `GetFocus` the first time it sees the
window and afterwards from whether the window's root element has the keyboard focus, reporting nothing while the focus
is inside a control. The host therefore announces the control a click that activated the window focused (it is set
after the window's `WM_SETFOCUS`, in the same message-loop turn), except in a window `GetFocus` has never been called
on, where it leaves that move to the call that answers the first event, which reports the clicked control. For the same
reason, when a window UI Automation has seen is activated again (Alt+Tab back to it), the host announces the control
that activation restored or focused once that turn ends, unless it announced a click of the turn already. Forward
every message, not only input, to `HandleMessage`, including registered messages (0xC000–0xFFFF): the host posts and
sends its own messages to its window (accessibility actions, root-provider creation for another thread, the
process-exit detach, the paced frame, and the message that ends that turn). DxUi registers each of them by name with
`RegisterWindowMessageW` (`RedSalamanders.DxUi.<Component>.<Purpose>.v1`) and reserves no `WM_USER` or `WM_APP`
value: the application's own messages in those ranges reach its window procedure, and `HandleMessage` neither
consumes nor acts on them. A window procedure that never passes the turn's message on leaves a click to the system's
event for up to 500 ms after the window gains focus, and its activations are never announced when UI Automation has
seen the window.

Native accessibility state changes normally mark the snapshot dirty and coalesce into a posted publication. A UIA
query on the window thread flushes dirty state before answering; a worker-thread query reads the last complete immutable
snapshot. Event comparison uses a separate baseline that advances when the queued diff drains, so a fresh query does not
consume pending events. An interested host publishes an actual focus transition synchronously before returning. That
keeps the first worker-thread `GetFocus` answer current and records who reports the transition at publication time,
while text, selection and other ordinary state changes remain coalesced. Detaching retires the snapshot and attachment
cookie; an old queued flush cannot publish into a later host attached to the same HWND. Embedded accessibility follows
its explicit `UpdateAccessibility` timing after coherent preparation, placement or focus changes.

A publication shares with the one before it everything that did not change: a slider step, a field's text set by `SetText`, a focus
move or a moved control re-reads only the records it touched (and, for a move, every bounding rectangle), so it costs the
change, not the window, and a client hears what a whole rebuild would raise. Moving or resizing a control (`SetBounds`), a
scroll offset or a splitter's separator republishes its bounding rectangles without a refresh call. A layout that moves
many controls (a pane laid out during a splitter drag) is published as one move of their common parent, and publications
that only move controls are published at most once per 100 ms and once when the layout settles. While such a publication
waits, an embedded view's `GetAnimationRequest` stays due at once and clients read the bounds of its last publication:
prepare and call `UpdateAccessibility` on the next frame, as for any due request, and that update publishes the settled
bounds (or defers once more if the layout moved again). Whatever that update does, it ends the wait, so the request never
stays due with nothing to publish. A window host does this itself through its frame schedule. Structure, state and
model changes, and changes the host cannot account for (a hover or animation of another control between publications),
still rebuild the whole window. The [input and accessibility contract](../Specs/UI/UI_InputAndAccessibility.md#incremental-publication)
lists what each change republishes. Bounding rectangles are kept relative to the `ScrollPanel` around them, so scrolling a
panel (by wheel, scrollbar or `SetScrollOffset`) republishes no record and no rectangle, and a `Grid` or `Tree` wheel scroll
re-reads that control's record alone. A whole build reads each control once: labels come from an index built while the
tree is counted, and a field's text is shared with the field, not copied
([record build cost](../Specs/UI/UI_InputAndAccessibility.md#record-build-cost)).

Without a requested provider or UIA listener, native mutations retain dirty state without walking focus paths or
posting new publication work. The next owner-thread provider query sees the latest state, and a flush already
queued before interest ceased still includes later mutations. No additional application refresh call is required.

Rich-text `ScrollIntoView` also dirties the native publication. An owner-thread
query of `GetVisibleRanges` then reads the scrolled source interval without an
application refresh or content-preparation call. Bounding rectangles can use
live geometry, so they alone cannot prove that a cached publication is current.
Foreign-thread clients continue to use the normal bounded publication timing.

An element whose control was
removed, or replaced at the same place in the tree, reports `UIA_E_ELEMENTNOTAVAILABLE`, and the replacement's
elements get new runtime ids; after adding or removing children, call `RefreshAccessibilitySnapshot` (or let the next
focus, size, pointer or state change do it) so clients see the new tree, which also tells them to navigate again
(StructureChanged).
A window whose only semantic control is a tree, a grid, a text field, a button or another single control has one
element, the window's, which stands for that control. What the control exposes of its own (a tree's items, a grid's
headers, rows and cells, a masked field's reveal button) is that element's children, and the element is their parent,
their fragment root and the container their patterns name, so a client walks to them from the window and the events
raised on them reach a client subscribed to the window, as they do for the same control beside another control.
When the archive is linked into several modules, each module owns its native menu and animation window classes.
Keep each module loaded while its hosts, windows, callbacks or UI-thread resources remain alive.

Call `Detach()` before the caller-owned HWND and borrowed application state are destroyed. Do not call native
`Attach(HWND)` on `EmbeddedHost::Controls()`. The
[native fixtures](../Tests/Controls/Controls.Tests.DxUiTestHelpers.h) show real window creation, forwarding and teardown.
The last native host on a UI thread releases that module's cached animation HWND during detachment, before
failure-host uninstallation. Other attached hosts retain their subscriptions and idle cache. Detachment from a
timer callback defers window destruction until the callback returns; no private animation shutdown call is needed.

## Borrowed work scheduler

DxUi prepares content on the host's owner thread and creates no worker for it. An application that already runs a thread pool may lend it to a host,
exactly as it lends the device: `host.SetWorkScheduler(scheduler)` on an embedded view's `Controls()` or on a native
`ControlHost`, from the host's owner thread (once the host has one, a call from another thread is refused; before a
window host's `Attach`, after its `Detach`, or before an embedded view's first `Attach`, any thread may set it, ordered
before the attachment by the application). `DXUI_HAS_WORK_SCHEDULER` marks
headers that have it. Without a scheduler (the default, and after `SetWorkScheduler(nullptr)`) a `RichTextEditor` keeps
slicing its Markdown parse and semantic build cooperatively on the owner thread, as before.

What a scheduler takes is exactly this: a `RichTextEditor`'s Markdown parse and semantic build, after the first slice of
each request. The owner thread begins every request and runs its first slice as it does without a scheduler, so a
one-character edit is prepared there and submits nothing; a larger request hands the rest of its parse to one item and,
once that returns, the rest of its build to another (two round trips). DirectWrite text layout, painting and UI
Automation stay on the owner thread, and image decoding is the application's own work (it receives the image requests).

```cpp
class PoolScheduler final : public DxUi::IWorkScheduler
{
public:
    HRESULT Submit(std::shared_ptr<DxUi::WorkItem> item) noexcept override
    {
        // Run Execute on any thread, then Complete on the host's owner thread, exactly once.
        return _pool.Post([this, item] { item->Execute(); PostToUiThread([item] { item->Complete(); }); });
    }
};
view.Controls().SetWorkScheduler(std::make_shared<PoolScheduler>(/* ... */));
```

The contract for a scheduler:

- `Submit` is called on the owner thread. Return a failure to refuse an item: the editor then does that work on the owner
  thread, and a refused item is never called. Running `Execute` and `Complete` inside `Submit` is allowed (the work is then
  done before `Submit` returns).
- `Execute` may run on any thread, at most once; it touches only the item's own CPU objects (no device, no DirectWrite,
  no control). `Complete` must run on the host's owner thread, exactly once, after `Execute` returned or instead of it: an
  item completed without `Execute` is dropped and its work is done on the owner thread at the next preparation.
- Complete every accepted item, or replace or remove the scheduler. A scheduler that never runs an item holds the whole
  host's frame (see below) until the scheduler is replaced or removed. An edit withdraws the unstarted item and begins a
  new request on the owner thread: the wait ends when that request's parse and build fit in its first slice, but work it
  leaves after that slice goes to the same scheduler, and the wait goes on. `SetWorkScheduler` with another scheduler or `nullptr` (also from
  inside `Submit`) takes back every item that has not started or has executed and resumes the waiting editors on the
  owner; a running item finishes alone and its result is discarded.
- The host keeps its own reference to every item it submitted until the item comes back, so a scheduler that lets go of
  an item without calling it frees nothing while the host waits for it. An item may outlive its editor and its host: it
  owns everything `Execute` reads, and its `Complete` after the editor is gone does nothing but release the item's work
  on the owner thread.
- `Execute` runs DxUi's Markdown parse and semantic build steps on your thread inside DxUi's failure scope, as any call
  to them does: your registered failure services are entered from that thread, and `UnregisterModule` reports busy while
  a step runs. The parser, builder and the objects they share with you (accessibility labels, an adopted syntax's owner,
  with any deleter you gave them) are released on the owner thread, never on yours, as long as you keep this contract.

Waiting holds the whole host's frame. While an item is away the host presents no new frame, as during a cooperative
preparation, for as long as the scheduler takes: a window host does not paint the frame, and an embedded view's `Prepare`
returns `S_FALSE`. Meanwhile the last frame stays, text and keyboard input stay open, and edits are accepted. An item that
is never completed holds the frame until the scheduler is replaced or removed. An embedded view also reports
`NeedsPreparation` false, refuses pointer input and cancels a gesture captured over the waiting editor, as while a
cooperative preparation continues. The completion asks for a turn as that host's cooperative continuation does: an
embedded view calls `requestPreparation`, with no whole repaint and no UI Automation invalidation of its own; a window host
invalidates for a continuation frame, which repaints the whole window and raises an undeclared UI Automation invalidation,
as every window host continuation does. A result is published only at the next preparation and only when it was computed
for the current text: an edit while an item is pending or running withdraws or cancels it
([contract](../Specs/Core/Core_PerformanceAndResources.md#borrowed-scheduler)).
## Device recovery and ownership

Create a new shared pool for the replacement application device, then call `ReplaceDevice(pool)` on every view.
This retains the logical tree/model and cancels capture. Prepare successfully before resuming input and composition.
Release all references to the old generation. Check every HRESULT at these boundaries.

Use WIL for owned COM/Windows resources and `unique_ptr` for the control tree. Do not pass DxUi objects or STL
ownership through a plugin ABI: source, archive, toolchain and runtime must match within the consuming module.
The [sample host](../Samples/EmbeddedControls/Main.cpp) demonstrates application-owned device/window lifetime.

A native popup you open from an embedded application (a `ContextMenu` on your own window) is a native host and renders with
its thread's own native device stack, never with your device. While an `EmbeddedHost` is attached on that thread, DxUi
keeps that stack after the menu closes, so each later menu opens without creating a device (about 100 ms saved per menu on
the hardware measured). After a menu the thread therefore holds it: on that hardware, measured in DxUi, about 40 to 43 MiB
of private bytes, 8.7 MiB of dedicated and 1.6 to 1.8 MiB of non-local video memory
([measurement](../Measurements/PerformanceAndMotion_2026-11-13/W2.4/README.md)). DxUi releases it 30 seconds after the last
native menu, popup or window host of the thread closed (the thread's message loop runs that deadline; a thread that
dispatches no messages keeps the stack), so menus opened closer together than that create no device and the first menu
after a release creates the stack again (its first frame then takes about 105 ms on that hardware instead of about
1.5 ms). It is also released when your last view on the thread detaches and when the thread exits. A kept stack whose
device was removed is released at that idle deadline at the latest, and the next menu replaces it. A thread that never
opens a native popup never has one. To give the memory back earlier, call `DxUi::ReleaseRetainedNativeDeviceStack()` on
that thread while no native window host or popup is open there (it returns false and does nothing otherwise); the next menu
creates the stack again. The views' `ReplaceDevice` does not affect it, and nothing of it touches your device or immediate context
([contract](../Specs/Rendering/Rendering_Win32Host.md#shared-device-stack)).

### Video memory

A native window host gives its video memory back when its own window is minimized or hidden (`ShowWindow(SW_HIDE)` or
`SWP_HIDEWINDOW`). It releases its swap chain, and a `Flush` of DxUi's own immediate context straight after the release is
what returns the chain's memory to the system, whether or not other windows of the thread are still shown. A minimize
gives it back at once; a hide at the next message the window receives (the host posts one), so a window you destroy
while it is shown releases its chain when it closes. When no other
native window or popup on the thread still presents, it also trims DxUi's own device (`ClearState` and `Flush`,
`Trim`; Direct2D's caches stay), or later, once, when the last such window closes; a window that has released does nothing more until it
has a swap chain again. With `PresentationMode::CompositionSwapChain` the compositor may still hold the released chain,
so its memory (about 10 MiB for a 1080p window, measured on one Radeon in Release) can stay allocated until the window's
next show; it does not grow while the window is unseen. The default
`HwndSwapChain` mode returns it while the window is unseen. Repeated hides or minimizes do not add up: the trim makes no
Direct2D `ClearResources`, because on the AMD Radeon measured each one followed by a frame left 2 MiB on the device until
it was released (a driver's retention, not an object DxUi keeps); Direct2D's caches stay while the window is unseen
(2.75 MiB on a 1080p scene that fills them, on that Radeon). On an NVIDIA RTX 5080 the same clear left nothing behind,
and what the caches of the 1080p `FX13` application window keep while it is unseen was 256 KiB. A hide, minimize, resize or destroy your control's `Paint` (or a message pumped during it) makes
of its own window waits for the frame being drawn to end: that frame presents nothing, and the release follows it. The restore or show
(`WM_SIZE`, `WM_SHOWWINDOW`, or `SetWindowPos(SWP_SHOWWINDOW)`, which sends no `WM_SHOWWINDOW`) paints one whole frame,
which creates the chain again. A hidden window used to keep its chain, so a show after a hide cost nothing; now each show
creates a chain and paints a whole frame, and an application that hides and shows a window often pays that on every show.
Nothing is armed while the window is minimized.
`WM_SETREDRAW FALSE` is not a hide, and a child host whose top-level window is minimized keeps its chain: it gets no message
at the restore. Direct2D's caches on a thread's native device are capped at 32 MiB, shared by every window and popup of
that thread. `DxUi::QueryNativeVideoMemory(memory)` reads what the process uses on the adapter of the calling thread's
native device (WARP reports zero) ([contract](../Specs/Rendering/Rendering_Win32Host.md#video-memory),
[measurement](../Measurements/PerformanceAndMotion_2026-11-13/W9.2/README.md)).

An embedded view never trims your device: you own it. When your window is minimized, call
`pool->ClearCachedResources()` on each `GraphicsDevice` pool, then `ClearState` and `IDXGIDevice3::Trim` on your own
device. The hint releases what DxUi's Direct2D device caches; it calls nothing on your device or context. On the AMD
Radeon measured, each `ClearResources` of DxUi's own window device followed by a frame left 2 MiB behind for the
device's life when the window drew a `Checkbox` or `Toggle`; on an embedded view of that adapter and of an NVIDIA RTX
5080 the hint left no such growth
([contract](../Specs/Rendering/Rendering_EmbeddedD3D11.md#video-memory)).

### Embedded text-state transport

`ReadTextInput` returns an owned snapshot of the available focused control, a view revision and caret/viewport
bounds in view-local DIPs. It clears its output on failure. No snapshot is available while hidden, suspended,
detached or incoherently prepared. `ApplyTextInput` accepts only that view's current revision; any intervening
invalidation, focus/tree replacement or device/attachment lifetime change invalidates the token. Read again after
an accepted edit. These C++ records stay within a module; a consumer defines its own bounded plugin transport.

Preview imports displayed text, selection and composition markers without a model notification. Commit notifies
once relative to the pre-composition text, including when the committed text already matches the preview. Cancel,
focus loss, hiding, zero-size suspension and device replacement discard composition without committing it.
Externally replaced text survives cancellation. Preview/cancel/selection preserve TextField undo/redo history;
a committed composition is one undoable edit. Escape cancels composition before ordinary application handling. Read-only policy belongs to the control and cannot be changed by
an imported snapshot; selection is still available. Validate text/range/clauses before mutation, with a 65,536
UTF-16-unit text ceiling and 256 clause boundaries. A callback may destroy the edited control; no access follows
without lifetime/focus revalidation. All APIs are UI-thread operations outside composition/rendering.

The state API itself owns no OS services. For the application-side TSF and clipboard adapter, include
DxUi/TextInputServices.h. Create TextInputServices on the application COM STA, Attach the existing HWND,
and supply a TextInputClient for the current embedded snapshot's focusId. Each client is specific to one
focus session; reject Read/Apply/Cancel after that identity changes. Forward PreTranslate before Windows
message translation and HandleMessage from the window procedure; refresh client selection after input, call
NotifyChanged after external edits, and clear/detach before removing the view or HWND. Screen geometry is
application-owned and must reflect the actual viewport transform. One service uses the existing message loop
and no additional rendering resources.

Client and TSF callbacks can replace the active client synchronously. The latest explicit client request wins;
retiring a previous client cannot cancel its successor or deliver stale deferred locks to it. Detach rejects
reattachment from teardown callbacks; attach again after Detach returns when reusing the service.

Clipboard(Copy/Cut/Paste) provides bounded Unicode editing and optionally accepts an application clipboard.
The embedded document ceiling is 65,536 UTF-16 units; oversized paste fails without changing the document.
Native Grid/TextField clipboard transport independently supports larger selections, including 100,000 units.
It validates allocation bounds and UTF-16 on reads, checks allocation arithmetic on writes, and attempts clipboard
ownership once. A failed copy leaves cut text intact.
Normal keyboard shortcuts route through PreTranslate. The automated control tests use an in-memory clipboard.
The [normative contract](../Specs/UI/UI_InputAndAccessibility.md) defines composition ordering, cancellation,
deferred locks and lifetime. Library attach APIs are supported. RedXe tree/event routing, real IME/assistive-technology
acceptance and matched text/UIA performance remain pending; library service tests do not establish them.

The public [EmbeddedTextClient example](../Samples/EmbeddedControls/EmbeddedTextClient.h) binds an
EmbeddedHost to the application's TextInputServices using an immutable focusId. Run the independent
EmbeddedControls executable with --text-input to edit a profile name alongside the toggle and slider.
The application supplies the device, HWND, presentation, physical screen origin and DPI conversion.
The sample forwards deferred messages and TSF keys, cancels on focus/DPI loss, and detaches before destruction. To opt into source-paste transformation, implement `TextClipboardPasteTransform` on the same object supplied to `TextInputServices::SetClient`; the service discovers it by cross-casting that client.
Deferred TSF lock notifications consumed by a nested message loop wait for the active lock to unwind; they do not
repost into that loop. Pending flags remain coalesced if posting fails and retry on the next real lock request.
The native host leaves `WM_GETTEXT`, `WM_GETTEXTLENGTH` and `WM_SETTEXT` to its window caption. Read or change an
editor through its control API, TextInputServices or UI Automation instead.
Masked native TextFields disable legacy IME composition on their own HWND while logically focused. Unmasking,
moving focus away and detaching restore the application's exact previous IMM association; an application-installed
replacement and other windows retain theirs. The defensive TSF store reports read-only password input scope without
exposing the secret or accepting text-service locks. This does not require taking keyboard focus. Applications remain
responsible for their embedded HWND's legacy IMM policy; the bridged store supplies the same defensive metadata.
The native edit shim retains reversed `EM_SETSEL` anchor/caret orientation and maps native CRLF offsets consistently.
With --text-input --output image.png it uses a hidden application window and private clipboard to check
public consumption and render a Unicode result. That automated path does not simulate an actual IME.

Text snapshots remain editable while ordinary drawing is dirty, but omit unavailable caret/viewport geometry.
HitTestTextInput and GetTextInputRangeBounds validate the current revision and require prepared layout;
they return view-local DIPs. The application converts exactly once into physical screen pixels. Call
NotifyLayoutChanged after changed layout has been prepared, including after a TS_E_NOLAYOUT response.
This is separate from NotifyChanged, because an IME-originated edit must not echo its own text notification.


## Embedded accessibility

The public EmbeddedAccessibility.h adapter connects an existing prepared control tree to an application's UIA
fragment root. Use the same one archive. Implement EmbeddedAccessibilitySite in the caller's module, forwarding
Navigate, FragmentRoot and RequestFocus to the application's accessible window tree. ActionCompleted posts
coalesced application work; it must not synchronously reenter controls. A plugin uses its own COM/POD adapter.

AttachAccessibility takes a process-unique nonzero attachment ID and a physical-screen placement. The viewport
size matches Prepare's pixel size; GetAccessibilityProvider returns an owned COM reference. Publish changed
preparation/placement/focus with UpdateAccessibility; unchanged updates allocate nothing. Until a UIA provider call first
reaches the view, and while no client of the desktop listens, a changed update only records the preparation and placement
(calling it every frame builds nothing); from the first request on, every changed update builds as before. A window host
follows the same rule: once any client requested its provider it builds at every mutation for that attachment. Hide/detach/device loss
disconnect surviving providers. Keep provider code mapped while external COM references may survive.

Tests/Embedded/Embedded.Tests.EmbeddedAccessibility.h is an executable example using only public control/hosting interfaces:
toggle, slider and Unicode field patterns; negative-origin 144-DPI geometry; COM cross-apartment marshaling; parent
and focus callbacks; distinct identities after replacement; and cleanup. It is a synthetic component example,
not a screen-reader acceptance claim or completed RedXe adapter.

Tests/Embedded/Embedded.Tests.EmbeddedUiaBridge.h is the application's side as a test plays it: a window whose UIA provider (it hosts the
window, and uses COM threading as the view's providers do) has the view's root element for its only child, with the view's
site adapted to it. Tests/Embedded/Embedded.Tests.EmbeddedUia.h attaches views of one tree or one grid to it and subscribes an
in-process UIA client (Tests/Support/Support.Tests.UiaTestClient.h, also used by the control suites) to the window: the client walks from
the application's element to the control's parts and back, and hears the events the view raises on publishing a change,
among them the selection events of a tree (one selected item or several) and of a grid's rows, which UpdateAccessibility
raises for every change of a selection since the last update. An embedded view's root is never collapsed into its only
control: the root element is the application element's child, and the control's element is the root's.

Native consumers may include `DxUi/NativeMenuInterop.h` to adapt borrowed HMENU resources (a converted entry
keeps its `&` mnemonic and `&&` for the popup to decode, as menu text does),
`DxUi/FocusRestore.h` for owned-window focus transitions, and `DxUi/PointerInput.h` for pointer
message decoding. `DxUi/Typography.h` and `DxUi/AccessibilityTextUnits.h` expose the shared font
and Unicode-unit policies. Keep application resources and command policy in your adapter.
After a font-selection change, call `DxUi::Typography::InvalidateFontFamilyAvailability(factory)` before
checking available families and rebuilding affected formats. Passing null clears every factory's availability
answers. Serialize this with the host's font queries; cached checks remain cheap and misses refresh installed
fonts. Do not invalidate per frame.
When an optional Fluent icon family is unavailable, configured icon roles fall back to the matching Small format while
preserving its requested text direction and alignment.

Native consumers that know an attached HWND can acquire its canonical root with
`DxUi::CreateWindowHostAccessibilityProvider(hwnd)` from `<DxUi/DxUi.h>`. Adopt the returned owned COM
reference with `wil::com_ptr::attach`; null means the window or attachment is unavailable. Call only for a
window in the same process. A foreign-thread call synchronously dispatches to the owner, which must pump
messages. Repeated acquisitions share identity during one attachment. Detach invalidates access to the retired
tree; reattachment creates a distinct identity. Keep the owning module loaded while any provider is retained.
This API requires neither private implementation headers nor a consumer diagnostics build define.
