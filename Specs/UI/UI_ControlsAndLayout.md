# Controls and layout

Allocation/refusal contracts below refer to explicit checked nonthrowing results under the
[failure policy](../Core/Core_FailureHandling.md). Unexpected C++ exceptions, including bad_alloc, require host
fatal diagnostics. API 5 implements this routing; the [execution record](../Plans/Done/FailurePolicy_2026-11-02.md)
and [evidence](../../Measurements/FailurePolicy_2026-11-06/README.md) identify its qualified x64 library scope
and remaining limits. Historical throwing-fault recovery sweeps do not establish this policy's acceptance.

Checked prepared-text layout creation must propagate every failed native metrics
query before replacing the published source, generation or hit/caret geometry.
The count-only `GetLineMetrics` probe may report `E_NOT_SUFFICIENT_BUFFER` as its
normal size result; other failures remain their exact HRESULT. Synchronous drawing
temporarily changes retained DirectWrite effects and link underlines, then restores
their canonical state even after a setter fails. If that restoration fails, the
shared layout can no longer satisfy its state/lifetime guarantee: enter the host
fatal contract path with the restoration HRESULT instead of returning success or
continuing with retained raster attributes.

`RichTextEditor::WrapSelectionInMarkdownBlock` transforms a nonempty source selection into a block quote
or fenced code block in Rich or Source presentation. It retains every selected and unselected source unit;
quote markers are inserted per selected physical line, and code content remains literal. Inserted blank
separators isolate the block from adjacent prose without deleting either partial-line fragment. Existing
selected CRLF/LF/CR spellings remain exact; added separators use the document's first line ending, or CRLF
when none exists. A code fence exceeds every selected backtick run. A selected document terminator remains
a terminator after wrapping. The transformed body stays selected in its original direction, and one undo
or redo restores the complete source/selection transaction.

Empty selections, unsupported block kinds, invalid code-language text, disabled/read-only controls, active
composition/text-service previews and capacity overflow decline without changing source, history or text
notifications. Applications own their empty-selection templates. Code-language text is valid UTF-16, at most
255 units, and excludes NUL, CR, LF and backticks. This source operation needs no prepared semantic geometry.

`RichTextEditor::ExchangeDocumentState` exchanges the active `RichText::Document` with a caller-owned
document on the owner thread. Preserve exact source snapshots, selections and both Undo/Redo histories;
the binding change is not an edit and emits no committed text notification. Retain control presentation
and callbacks, publish the incoming selection, and invalidate outgoing semantic/layout/image work even
when the two documents have equal numeric revisions. Disabled/read-only input, active native composition
or a transient preview in either document refuses atomically. Clear source-region presentation on exchange.
Applications own file metadata, document limits, derived views and persistence. Publish the incoming selection
even when its ACP endpoints, gesture state and numeric revision equal those of the outgoing document;
selection publication identity includes the document binding. A selection notification may retire the
control after the exchange commits; do not read it afterward.

Control continuations after synchronous preparation, text notification or accessibility publication must
recheck their weak lifetime before member access. TextField imports/history/clear/caret paths and ComboBox
variant/text/import paths complete safely when scheduling retires their tree. FormField's late measure
invalidation must likewise revalidate before accessibility synchronization. Existing native/embedded
ownership and callback exception contracts continue to apply.

RichTextEditor `RichTextEditorAppearance::colorizeMarkdownSource` is opt-in and
uses the configured lossless Markdown analysis profile. Source glyph geometry
MUST stay identical: syntax delimiters receive subdued ink, heading/list markers
and exact source link destinations receive accent ink, and selection ink wins.
The experimental direct renderer has its own default-off `directSourceInkPreview` switch; the ordinary colored DirectWrite path remains the default until paired performance qualification succeeds. No source text, UTF-16 offset, history or text-service state changes. Color ranges
MUST publish only after complete owner preparation, be disjoint/sorted and stay
bounded to 65,536 staging events. Source/host/layout retirement cancels pending
ink. Capacity overflow falls back to the whole ordinary source view and is
remembered for that syntax identity. High contrast disables custom source ink.
Every owner preparation advance MUST share a 256-step budget across block-marker
walks, inline delimiter runs, link child walks, raw destination scans,
incremental bottom-up event ordering and range publication. Long scans and sort
passes resume on later advances; no partial range set is visible before completion.
List-item accent ink MUST use the exact marker range retained by block parsing,
including nested, ordered, quoted, tab-indented and task-list items.

The source-ink paint route is source-only and must preserve canonical DirectWrite
shaping, glyph advances/offsets, source/display mapping and selection geometry. It
may paint at most 32 clipped ink spans in one direct-draw/prepared-layout call
and considers at most 256 glyphs or 512 UTF-16 units in one glyph run.
Monospaced monochrome runs may use the existing brush-segmented route. A
proportional monochrome or color-font run may be drawn only as its original
intact shaped run when every covered glyph uses one identical borrowed
`ID2D1Brush` pointer. Color-font drawing additionally requires a successful
runtime query for `ID2D1DeviceContext7` and uses
`ID2D1DeviceContext7::DrawGlyphRunWithColorSupport`. Complete run, description,
cluster, effect, inline-object, source text and brush checks must finish before
any source-ink paint begins. A preflight refusal uses the canonical layout
renderer and preserves every syntax color. No target, brush or device-context
capability may be retained by a layout or cross a target/device replacement. A
retained prepared-layout copy and replacement target must match independent
canonical full-layout pixels. These paint limits are separate from the 65,536
source preparation-event bound above. Selection and text geometry remain
unchanged. Errors after painting starts follow the host/device error path and
must not cause a second canonical paint.

Status: normative intended contract

Button presentation is opt-in and independent of `ButtonVariant` and command/TogglePattern semantics.
`Filled` preserves existing behavior; `Subtle` exposes the parent ground while idle, `Outline` retains a perimeter,
and a checked `Tab` exposes an accent underline. Hover/press, disabled state and keyboard focus remain visible.
High contrast preserves the existing system color pair and focus/border treatment. Primary actions retain their
filled treatment. Leading Fluent icons and trailing keyboard hints on Standard/DropDown/Repeat buttons participate
in intrinsic measurement, reserve the same paint lanes and mirror with flow direction. Hints describe consumer-owned
shortcuts; they never register keys or change the button's accessible command name.
Hyperlink button underline width is prepared with the current text, content font,
host typography, flow and bounds before painting. Hover painting uses only the
prepared width and creates no DirectWrite measuring layout. Text, font, bounds,
flow and host typography/resource changes retire the measurement.
The Hyperlink button text and its hover underline use the selection fill, except in a high-contrast theme where that colour does not reach 4.5 to 1 against the window
background: there they use the accent when it does, the text colour otherwise. The busy glyph of a `Grid` row and
header, the busy and progress fill of a `Grid` row and the icon of an unselected `List`, `Grid` or `Tree` row follow the
same rule; a selected row keeps the row text colour.

Label mnemonic changes invalidate the owner only when the normalized mnemonic
changes. Labels with a mnemonic or typography override prepare their DirectWrite
layout before paint, keyed by text, mnemonic, typography, flow, bounds and host
resource/typography identity. Repeated paints reuse that layout; labels with no
mnemonic and no typography override retain their ordinary text draw path and are not prepared at all: a plain label
never enters visual preparation, however often its bounds change (multiline, alignment, font role and text color keep it
plain). A mnemonic (`SetMnemonic`) or typography override enables preparation and clearing the last of them disables it
again. A class derived from `Label` keeps visual preparation whatever its state, so an overridden `PrepareVisualContent`
is still called. Visual preparation is reached
only through the host's preparation pass from its root, so `Label` and `Button` preparation run no tree-membership
search; a control asked to prepare for a host it is not attached to is refused by its host check.

`TreeAppearance` may suppress background/border or decorative expanders and may reserve the expander lane on
leaf rows. Hit testing follows the visible lane; keyboard expansion, hierarchy, selection and UI Automation retain
the same borrowed model. High contrast forces the system surface and border. `RichTextEditorAppearance::drawFocusIndicator`
may omit decorative editor focus chrome for a document surface, without retiring text geometry, selection or history;
the caret remains independent and high contrast always forces the focus indicator.

Tree row painting, hit testing, tooltip and accessibility geometry use one canonical row calculation, including
hidden/reserved expanders. A Tree row's tooltip is anchored at the pointer position where the pointer entered that
row: moves within the row neither move the tooltip nor invalidate, and entering another row invalidates the host once. Neutral decorations opt into subdued unselected icons and count badges; a dot badge
retains its textual accessible description as the TreeItem's UI Automation `ItemStatus`; `Name` remains the row text.
For a legacy mutable model, `NotifyItemPresentationChanged(itemId)` publishes a badge text/tone/dot-only update for
an existing visible row after the caller updates its data. IDs, order, row text, depth, child/expanded state and visible
membership must stay unchanged. The notification invalidates badge/tooltip text measurements, paint and accessibility
status without reconciling selection, focus, reorder state or scroll. It returns false without publication for a missing
or nonvisible row and for models that supply prepared accessibility rows. A prepared source publishes status through
its immutable row view and the normal prepared-source update path. Subtle Splitters paint a thin idle seam while
preserving the full resize hit target and keyboard/drag behavior; hover, dragging, keyboard focus and high contrast
retain the normal handle.

`RichText::SemanticSpacing` optionally supplies per-level heading margins and container indentation to semantic
document layout. All values are finite: margins 0..256 DIP, indentation 0..64 DIP. Heading margins are minima and
credit real source blank-line caret boxes; no source site is dropped, compressed or fabricated. An absent option
preserves existing geometry. The option participates in complete geometry reuse/retirement and is validated before
replacing a published layout. Ordinary source-view text geometry stays governed by its existing source policy.
Last reviewed: 2026-10-25

Implemented capabilities are listed in [capabilities.json](../../capabilities.json); requirements for pending
targets are acceptance contracts, not claims of current support.

RadioButton's optional group is a lifetime-checked observer of its direct owning RadioButtons. An extracted or
reparented choice selects independently until added/configured in its new group; it cannot change or dereference
its former group. ScrollPanel forwards primary and secondary child presses/releases in content coordinates,
including nonzero scroll offsets and captured release; its scrollbar responds only to the primary button.
Its cursor is the cursor of the child its pointer events go to (the captured inner child, else the overlay child, else
the child under the content point), asked at the position that child would receive; over its own scrollbar, over empty
content or at a point that cannot be mapped it is the default cursor.
It forwards middle presses and releases the same way. A middle press becomes a forwarded gesture only when the child
captured the pointer itself, because a host takes no capture for a middle press. A middle release reaches the child
owning a forwarded gesture but does not end that gesture.
A wheel that a ScrollPanel's children decline scrolls the panel; when its offset cannot move (it already sits at the
bound the wheel points to, or has no extent), the panel invalidates nothing and reports the wheel unhandled, so an
enclosing ScrollPanel, or the application, scrolls instead.
How ScrollPanel, Grid and Tree move under the wheel, a touchpad, a finger and a pen (the notch spring, pixel-exact
fractions, the pan and its fling, the rubber band and the edge fades) is [Scrolling feel](UI_InputAndAccessibility.md#scrolling-feel).
A Grid scrolls by pixel; its keys still bring the focused row fully into view.
Pointer and keyboard context anchors map back through every ancestor ScrollPanel (and every render transform, see "Render effects") before screen conversion,
including ancestors separated by PageHost. Tree/Grid delegate anchors use that same mapping.

Controls retain state independently of GPU resources. Buttons, toggles, sliders, selectors and text fields are shared
implementations, not application-local clones. An active gesture has a defined preview, commit and cancel lifecycle.
External state acknowledgement is separate from local intent. Hidden controls leave focus and accessibility trees.
A host owns its root's bounds: a window host sets them to its client area when it installs the root, resizes, changes
DPI and paints, and an embedded view sets them to its prepared size at every preparation. Equal bounds change nothing;
an application insets content inside the root, never by moving the root.

If both requested and fallback solid-brush creation fail, painters omit that primitive without passing null to
Direct2D. Other prepared content and later recovery remain usable. Overlay dismissal revalidates container lifetime
after extensible child callbacks and stops if the container was retired.
StackPanel layout reacquires owned child storage after each bounds callback and stops an outer pass after owner/child
retirement or a nested change to layout inputs. It allocates no traversal snapshot. Call ApplyLayout after changing
children, bounds or layout settings; a nested completed reflow is not overwritten by stale outer geometry.

## Assigning a property

A public setter stores its property through `Control::Assign(field, value, affects[, onStored])`. An equal value is no
change: `Assign` returns `false` and invalidates, measures, moves the hit revision and publishes nothing. Equality is
`AssignEquality::Same`: floating point exactly, every NaN equal to every NaN and -0 equal to +0; strings by content (a
string with a view included); pointers and smart pointers by identity; colours, rectangles, sizes and points member by
member; optionals, tuples (`std::tie` of several fields) and ranges element by element; other types by `operator==` or a
`SameAssignedValue(a, b)` found by argument-dependent lookup, never by bytes. A callable has no equality, so a setter that
registers a callback does not use `Assign`. A setter normalizes first (clamping, validation), so values that normalize to
the stored one are no change.

A changed value is stored, then the setter's own bookkeeping runs (`onStored`: a cache retired, a dependent field clamped,
a transition started), then `affects` is routed once, in this order: `Hit` moves the pointer hit revision
(`InvalidateHitTest`; a library setter with a named hit-revision site moves it there), `Layout` calls `InvalidateMeasure`,
`Paint` invalidates the host, and `SemanticName`, `SemanticValue` and `SemanticState` together raise one accessibility
mutation through the host's mutation entry point, so the client gate still decides whether a snapshot is built
([UI_InputAndAccessibility.md](UI_InputAndAccessibility.md)): a state as a mutation that can change patterns or focus, a
name or value as a content-only one. An embedded view publishes only at the application's `UpdateAccessibility` after a
preparation, so on an embedded host a semantic change that is not also painted invalidates the view. Each step can run application code that destroys the control, and none runs after
that. `Assign` checks the control's lifetime after `onStored` returns, not inside it: a step of `onStored` that can run
application code (a part's setter, an invalidation, a text-input sync, an animation request) is its last step or is followed
at once by a lifetime check, and work that must follow the routing (arranging parts, naming a part) comes after `Assign`,
behind `GetLifetimeToken()`. The tooling test rejects any other `onStored`. A property's `Affects` is what reads it: `Paint` when a paint path does, `Layout` when a `MeasureOverride` or an
arrange does, `Hit` when `HitTest`, `HitTestOverlay`, `GetHitBounds` or interactivity does, and the semantic aspect the
accessibility snapshot reads it as (its name, value or state). Geometry the snapshot reads (the bounding rectangles of the
control, its children, its items or its text ranges) has no aspect: a window host republishes rectangles on its geometry
path (an intrinsic layout pass, a structural change) and an embedded view at its next `UpdateAccessibility`, never through
`Affects`. A setter that moves such rectangles without a semantic aspect leaves a window host's rectangles stale until the
next publication; these are, until incremental publication publishes bounds (performance and motion plan W8.2),
`ScrollPanel::SetScrollOffset`, `SetContentHeight` and `SetInternalScrollbarEnabled`, `Slider::SetOrientation`,
`TextField::SetHorizontalTextPadding`, `SetVerticalTextPadding` and `SetClearButtonEnabled`, `Tree::SetAppearance`, the
open popup's `ComboBox::SetMaxVisibleItems`, `SetMinimumPopupItemHeight` and `SetNoMatchesText`, and the `StackPanel` and
`FlexPanel` layout setters until the next arrangement. A setter whose value other state can change without it (a viewport
size, a part edited directly) leaves that state to its own path: `ScrollPanel` re-clamps its offset when its bounds change,
whoever sets the content height afterwards, so an unchanged `SetContentHeight` stays no change. A composite whose property
lives on a part forwards to the part's setter, which routes.

Every public `Set*` of a public control class under `src/Controls` uses `Assign`, registers a callback, or is on the
reviewed allow list of `Tools/AssignSetters.psm1` with its reason (tree state and geometry the host tracks through the
interaction revision, model bindings that reload on every call, editing state that a programmatic set resets on every
call, scheduled transitions and deadlines, and the rich text editor's document options). The tooling test
`Tools/tests/Test-AssignSetters.ps1` fails any other setter and any stale entry; a setter that calls `Assign` but also writes
a member itself outside it (unless a reviewed side-write entry says why) and a function-like macro at class scope are
findings too. It requires each setter that uses `Assign` to be a row of the native gate
(`Tests/Support/Support.Tests.AssignSetterRows.h`), run on FX5's embedded host and on a window host, where repainting and
publishing are separate: it proves that an unchanged value routes nothing and a changed one routes what its `Affects`
declares and nothing else, except where a row names the parts of a composite that route their own changes. A control
outside the library assigns its properties the same way: `Assign`, `RouteAffects` and `Affects` are available to every
subclass and add no storage, and `AssignEquality::Same` with the `SameAssignedValue` extension point is the public
equality; `AssignEquality::Detail` and `AssignAccess` are the library's own and not API.

### Animated assignment

A library control assigns a property that animates through `Detail::AssignAnimated(control, field, target, token)`
(`src/Controls/DxUi.AnimatedAssignment.h`, performance and motion plan W5.2; library-internal, nothing public). The field is
declared where the plain value would be: `Detail::AnimatedFloat` (one `MotionValue` and the instant it lands, 32 bytes)
for a scalar, `Detail::AnimatedColor` (one `MotionColor`, 144 bytes,
[UI_ThemeAndTypography.md](UI_ThemeAndTypography.md#animated-colors)) for a colour. The base `Control` keeps no motion
state: a control without an animated field pays nothing. Both fields keep their landing instant, computed once per
retarget, so a frame of a moving field (its paint read, its advance, its wake and its fold into `StateAnimatedMotion`)
runs no spring settle solve; a retarget of a scalar runs one, of a colour at most four (one per moving channel).

- An equal target (`AssignEquality::Same` against the field's target) is no change: `AssignAnimated` returns `false` and
  routes nothing, so a motion in flight keeps its velocity, whatever token the call names. A field in flight asks for its
  wake again (the host drops a control's requests when it leaves). A field whose motion started on a clock ahead of the
  host's lands on that target instead, routes `affects` once and returns `true`.
- A target with a non-finite component changes nothing at rest (`false`, no paint, no request); a field in flight lands on
  its last finite target once (one routing, `true`).
- A changed target retargets the field from its value and velocity at the host's animation clock under `token`, asks the
  host for the field's next wake, then routes `affects` once (a defaulted parameter, `Affects::Paint`; never `Layout`:
  geometry moves through a transform, and W5.3 passes what a transform field moves). A moving field given a looping,
  repeating, alternating or steps token restarts that curve from where it is, with no velocity (a scalar as a colour
  does), so it loops or steps instead of gliding once to its target. A motion that started on a clock
  ahead of the host's (a control moved to a host whose clock is behind) lands first; so does a field at or after its
  landing instant that no tick has landed yet (a colour then chooses its space again). Without a host the field takes the
  target at once and only routes. So does a field of a control that has not painted on its host since it joined it (W5.4):
  a state the application sets before the control's first paint there (values bound before the first frame) lands at
  once, so nothing slides on the first frame; the control counts as painted from its first paint outside the frame
  verifier's reference paint and its render effects (opacity 0, an empty clip) do not hide it, and joining another host
  clears it. A loop (`curve.loop`, `curve.blink`) and a render effect assigned with a `PropertyMotion` move also before the
  first paint: a loop has no end state to show, and sliding a control in from out of view, where it was never painted, is
  what a render-effect motion is for. The Button family's fields follow the same rule. Routing can run the application's
  code (an embedded host's invalidation callback), which can destroy the control, move it to another host, or land its
  fields (W5.4 review A, M-A1): the wake is asked before the routing, and neither the field nor the block that holds it is
  touched after it. A control that the code moved to another host, while it lives, asks that host for the next frame,
  whose tick works out the wake on that host's clock.
- Wakes follow the unseen-motion schedule ([Rendering_Win32Host.md](../Rendering/Rendering_Win32Host.md), "Unseen motion"):
  frames are asked through `MotionScheduleAccess::RequestMotion` with whether a field loops and the finite fields' settle
  tick (rounded up, at least 1), so a stated class's request is held while it cannot be seen and a held control wakes once
  at that settle tick, loop or not (a finite field beside a looping one still lands; a loop alone wakes nothing). A field
  that only waits for a deadline (a steps curve between jumps) asks for one tick then, rounded up, through
  `MotionScheduleAccess::RequestAt`: a tagged deadline on a stated class, held while unseen as its frames are, a plain
  `RequestAnimationAt` on any other class; the control's earlier deadline is kept, so assigning one steps field never
  delays another's jump. A steps field so ticks, and repaints its control, only at its jumps. A field whose motion started
  on a clock ahead of the host's asks for the next frame, whose tick lands it, never a wake at that far start.
- A stated class (the Button family, Slider, ProgressBar, ThroughputGraph, Tree, Grid) that declares animated fields folds
  them into its `StateMotion` with `Detail::StateAnimatedMotion(loop, settleTickMs, fields...)`, so a Tick that asks for
  more is put back with the fields' settle time.
- The control's `Tick` makes one `Detail::AdvanceAnimated(control, host, nowTickMs, fields...)` call for all its animated
  fields: each advances (landing at its settle instant, at once when its motion started on a clock ahead of this one), the
  fields' next wake is asked, the control is repainted once if any of them was moving (`RequestInvalidate`, an attested
  paint invalidation like the Ticks it replaces: no accessibility geometry mark; the repaint comes after the wake, since it
  can run application code), and the call returns whether that is the next frame. A settled control is not repainted,
  requests nothing and is ticked no more. `Detail::AdvanceAnimatedInk(control, host, nowTickMs, ink, fields...)` takes the
  same steps for a control whose frames repaint only the rectangle `ink()` returns (the TabControl's selection strip).
- A state change lands at once, with no motion and no block, under one rule (`Detail::StateChangeLandsAtOnce`, shared by
  the Button family and the controls with their own block): no host, a control not yet painted, a disabled control, a
  control whose own visibility flag is off, or a motion policy that does not play the class of what moves (every class
  under the `Remove` form of reduced motion, movements and loops under `Reduce`). A control under a hidden
  ancestor still starts its motion, which the host holds unseen; shown again, it is where the host's clock puts it (W3.4).
- A control that keeps its fields in a lazily allocated motion block (W5.4) frees the block in one place only: its own
  `Tick`, after the advance returned, once every field rests (`Detail::ReleaseMotionAtRest`). Every other path that lands
  the fields (disabled, a structural change, a host change, a landing move) leaves the block and asks its host for one
  tick (`Detail::ReleaseMotionAtNextTick`), which frees it. A control that leaves its host in mid-motion: a TabControl
  lands its selection indicator and focus ring, and a ProgressBar's sweep keeps the phase the old host's clock gives it and
  starts again on the new host's clock; each keeps its small, still block until it ticks again on a host or is destroyed.
  Every other control (the Button family, Slider, PageIndicator, ThroughputGraph, Splitter, ColorSwatch, ColorPicker) keeps
  its block in mid-motion: on its next host its fields go on from where they were on that host's clock, and land at its
  first tick there when that clock is behind the one the motion started on. A hidden control's tick request is held, not
  dropped, and served once the control is shown: that tick frees a block at rest.
- Code that can run the application's code (a routing, the wake request of a motion start, which on an embedded host may
  call the application's preparation callback) may destroy the control: a helper takes the control's lifetime before it
  and reads nothing of a destroyed control afterwards (`Detail::ReleaseMotionAtNextTick(control, lifetime, block)` after
  such a call; W5.4 fixes 2).
- `Detail::LandAnimated(fields...)` lands every field on its target at once, for a control whose motion must not survive
  (it leaves its host, or is hidden or disabled for good).
- `Paint` reads `field.Value(host)`: the sample at the host's animation clock, exactly the target at rest. It draws an
  animated colour with `Detail::AnimatedBrush(host, field)`: the keyed brush of the target at rest, one of the frame's
  transition brushes while it moves. Outside a `TransitionBrushScope`, an in-between colour drawn through the keyed brushes
  (`GetSolidBrush`, `DrawRoundedRect`) adds a brush-cache entry per new colour, about one allocation a frame. A control's
  motion paints inside a noted-colors scope (W5.4): only a colour noted in between takes one of the frame's transition
  brushes, drawn exactly and recording no key; `Detail::MixMotionColor` notes its result when the ends differ and the
  progress is strictly between 0 and 1, a fading focus ring notes its faded colours, and the Button family notes the hover
  and focus blends in flight that differ from the style at those fields' targets. Any other colour (both ends equal, a
  progress at 0 or 1, a constant) comes from the keyed cache as outside a scope, also in a scope that never closes (a
  looping control). Each request of a frame takes a transition brush no earlier request of the frame took, so paint code
  may fetch several before drawing. The pool grows once to the frame's need, at most `kTransitionBrushPoolLimit` (1024,
  about 140 Button-family controls moving in one frame), so the frames of a motion after its first allocate nothing; it
  returns to its first 64 at the end of a painted frame that drew none when that frame was whole, when no motion is
  pending in the frame schedule then (a motion's landing frame on a view that then goes idle: no further frame is needed),
  or after 8 such frames in a row (a view that keeps animating something else through region frames). Past the limit, and past 32 distinct noted colours in one
  scope, the frame degrades and counts each request (work counter `frame.transitionBrushFallbacks`): a request past the
  limit is served by one shared fallback brush set to its colour (two fetched before drawing would draw in the second
  colour), never by a keyed entry. A plain scope (a Tree row's fade) sends every colour the cache does not hold to the
  transition brushes.
- [Reduced motion](UI_ThemeAndTypography.md#reduced-motion) has two forms. Where the motion policy does not play the
  motion's class (its token's, unless the call names the class of what it moves: every motion under `Remove`, a movement
  or a loop under `Reduce`) a changed target lands at once: one routing, no request, no tick; a policy that turns so in
  flight lands the field at the next tick.
- A field's target is the final visual quantity it draws (W5.4): `Paint` reads each field alone and never combines two
  fields' progress with `max` or a product. A state change that moves two quantities starts two fields. The `Checkbox`
  moves its indicator fill toward "checked or indeterminate", its check mark toward "checked and not indeterminate" and
  its dash toward "indeterminate", so a toggle of an indeterminate box leaves the fill at rest and moves the dash and the
  mark, and clearing "checked and indeterminate" draws no mark on the way.
- **No color between two system colors** (W5.14). In High Contrast no colour is shown between two colours while a state
  changes. Every colour change in place (hover, press, focus,
  selection, highlight, a scroll bar's hot colour) lands at once under every form of motion, full motion included, with
  the small size its field carries: no start, no tick, and one landing per field (a list whose highlight or selection
  moves notes one landing for the change, or one per row it touches). A field that travels (the `Toggle`'s
  knob, the `Checkbox`'s mark and dash, the `RadioButton`'s dot, the `PageIndicator`'s position) follows the form
  of motion, and every colour it carries is painted at its end from the first frame; a `RadioButton`'s dot that shrinks
  away, whose end look has no dot, is drawn in the text colour, as the `Checkbox`'s mark that leaves. A whole picture
  that appears or goes (a page's cross-fade, the tooltip, an opacity, the `Grid`'s sort glyph) still fades. When High
  Contrast arrives while a colour is in flight, the next frame paints its end and the next tick lands it. When High
  Contrast leaves while a travel is in flight, the colours the travel carries follow its progress again, in between, for
  the rest of it. The rule is about changes, not about looks at rest, with one exception: the look a hover lands on in a
  `TextField` or a `ComboBox` is itself made of whole palette colours ("Hovered fields in High Contrast").
- **Hovered fields in High Contrast** (W5.14). The hover of an enabled `TextField` or `ComboBox` mixes no colour: its
  fill stays `inputFill` and only outlines change, each to a whole colour. The one exception is the pointer over the
  field's clear or reveal button, which `TextField::Paint` still fills with the translucent `hoverFill` (`pressedFill`
  while pressed) over the field. While it is not focused, its border takes the theme's text colour, whole; focused,
  hovered or not, the border is `focusStroke`, so that the two differ (in a theme whose `focusStroke` is itself the
  text colour, because the selection colour and the accent do not stand out on the window, their borders look alike). A
  focused `TextField` under the pointer therefore shows no hover: outside High Contrast its cue is the fill's tint,
  which High Contrast does not mix. The drop button's border of a Window or a Modern box takes that same hover colour,
  focused or not and open or not, and so does the split line of a Window or an Edit box, drawn over that border (an
  Edit box's button border is its field's). The drop button keeps `buttonFill`, open or not; a Modern box has no outer
  border, so its drop button's border alone shows the hover. The fields built on them follow: the `NumericStepper`'s
  and the `ColorPicker`'s fields, the `RichTextEditor`'s frame, and the `TagPicker`'s frame (the Edit look). An editor
  drawn without a border shows no hover in High Contrast, since `RichTextEditor::Paint` then fills its bounds only.
  These are colours of the palette, which `MakeThemePalette` partly derives by mixing the consumer's colours. Light,
  Dark and rainbow keep their hover mixes, and the other looks of a field (disabled, or open and not hovered) keep
  theirs in High Contrast.
- In High Contrast the focus ring and the focus tint do not fade (W5.4, assumption A11): the Button family draws them
  opaque on the frame focus shows and removes them on the frame it leaves. Its focus field lands at once there, and a fade
  in flight when High Contrast arrives is drawn at its target from the next frame. The focus rings of the `Slider`,
  `PageIndicator`, `TabControl`, `Splitter`, `ColorSwatch` and `ColorPicker` do the same.
- A colour pair keeps one space through its motion (W5.2) also where its drawn ends move with another field's progress
  (the Button family's press and checked mixes, whose ends carry the hover and focus blends and the press mix): its space
  is chosen from the pair's ends at rest, every other field at its target, which change only when a field starts, never
  from the ends of the frame.
- Every Button variant draws its press, hover and focus from their fields (W5.4): the `Selector` chrome mixes its released
  and pressed styles by the press progress and fades its focus ring with the focus progress, and the `Hyperlink` underline
  fades with the hover progress. The press field's target is the pressed look, a press or an open drop-down list.
- The state changes of the controls that have moved (W5.4, first slice) and their tokens; each is a row of the catalog
  test (`Tests/Support/Support.Tests.ControlMotionRows.h`). A state change not listed here lands at once.
  - `Button`: hover tint, focus tint and ring, press: `spring.micro`; disclosure chevron: `spring.control`.
  - `Toggle`: knob position, track fill and border: `spring.control`; hover tint, knob diameter, focus ring: `spring.micro`.
  - `Checkbox`: indicator fill, check mark, indeterminate dash: `spring.control`; hover tint, press, focus ring: `spring.micro`.
  - `RadioButton`: selected dot: `spring.control`; hover tint, press, focus ring: `spring.micro`.
  - `Slider`: value after a key, `RequestValue` or a press on the track: `spring.control`; thumb hover and press, touch
    halo, focus ring: `spring.micro`.
  - `ProgressBar`: determinate value: `spring.control`; indeterminate sweep: `curve.loop`.
  - `ThroughputGraph`: newest value and current-value marker: `spring.control`.
  - `PageIndicator`: selected dot: `spring.spatial`; focus ring: `spring.micro`.
  - `TabControl`: selected tab chrome: `spring.spatial`; focus ring: `spring.micro`; page change: `curve.page`, or
    `curve.fade` under the Reduce form of reduced motion (the third slice, "TabControl page change" below).
  - `Splitter`: hover, drag grip, focus ring, a subtle separator's handle: `spring.micro`.
  - `NumericStepper`: each step button's hover and press (its field's focus is the `TextField`'s): `spring.micro`.
  - `ColorSwatch`: hover, press, focus border and ring: `spring.micro`.
  - `ColorPicker`: its focus ring: `spring.micro`.
- The animations moved by the second slice of W5.4, each with its own catalog test beside the rows:
  - `PageHost` page change: `curve.page` ("Page transitions"). The transition, whether it runs, its start, its progress and
    the diagnostics seam's frozen progress are held with its motions in the motion core; the `PageHost` keeps no start tick
    or progress of its own. `SetPage` on a host with motion makes one start on the `PageHost` under `curve.page` (and, when
    the connected element flies, one under `spring.spatial` and one under `curve.fade`); under the Reduce form of reduced
    motion it makes one start, under `curve.fade`, and under Remove no start and one landing, and asks for no tick. The pictures are those of "Page transitions" at every instant
    (`Embedded.Tests.PageTransitions.h`, `TestPageChangeIsOneCurvePageMotion`).
  - `MenuPopup` slider item: the thumb's position, `spring.control`. A press or a drag onto another stop changes the item's
    value and its accelerator text at once and moves the thumb from where it shows, with its velocity, so a drag across
    several stops never jumps or restarts from rest; it makes one start on the popup's content control, which ticks the
    position, repaints the popup on each frame it moves (the landing frame included) and asks for no tick once it lands
    exactly on its stop. Between stops the thumb passes its stop by the spring's trace; the drawn position is held between
    the first and the last stop, so at the ends the thumb and the filled part of the track stay in the track, as `Slider`
    holds its own. Under reduced motion it makes no start and one landing, and asks for no tick
    (`Controls.Tests.MenuSliderMotion.h`, suite `Animation`).
  - `Grid` sort glyph: `spring.micro`, a row of the catalog itself ("Grid sort glyph"). A sort change cross-fades the glyph
    from the old sort state (column and direction) to the new one by one progress from 0 to 1 in the `Grid`'s motion block,
    started again from 0 by each change; while it moves the glyph space of both columns stays reserved, and once it lands the
    header draws exactly the resting sort column. The fade landed after 140 ms on a linear curve before; the critically
    damped spring lands about 220 ms after the change, without passing its end. The change makes one start; the frames
    repaint the `Grid` as the frames of its old fade did; under `Remove`, before the first paint, without a host, or
    when neither state sorts, it lands at once and asks for no tick.
    The row's allocation clause (no C++ allocation over its frames) is checked in builds whose standard library adds no
    checked-iterator proxies (Release): a Grid paint constructs strings on every paint, which Debug and sanitizer builds
    count; the catalog prints the count there instead.
  - `Grid` and `Tree` scrollbar track and thumb hot colour: `spring.micro`, rows of the catalog itself ("Grid scrollbar hot
    colour", "Tree scrollbar hot colour"). Each scrollbar (the `Grid`'s two, the `Tree`'s one) moves two hot strengths, the
    track's and the thumb's, toward the targets its hover and drag give (track 1 when the pointer is on the track or the
    thumb or the thumb is dragged; thumb 1 when it is hovered or dragged, 0.45 when the track alone is hovered; 0 at
    rest), one field each in the control's motion block, started from where it shows by each change. A change makes one
    start per strength whose target changes (the pointer onto the thumb from outside: two). The colours are the resting
    ones blended by the strengths, as before; an in-between colour is drawn through the paint's transition brushes. The
    strengths moved linearly at one full span per 140 ms before, ticked from their own last tick; the critically damped
    spring lands about 220 ms after the change, without passing its end, sampled on the host's clock. Its frames repaint
    the control as the frames of the old transition did, the landing frame included; under `Remove`, before the
    first paint, without a host, disabled or hidden, it lands at once (one landing per strength) and asks for no tick.
    The `Grid` row's allocation clause is checked in Release only, as the sort glyph's.
  - `Tree` expander chevron: `spring.control`, a row of the catalog itself ("Tree expander chevron"). An expand or collapse
    the `Tree` animates turns its row's chevron by one progress from collapsed (0) to expanded (1) in the `Tree`'s motion
    block, which holds a chevron only while it turns, in one of four slots with the item it turns for: a reversal
    continues the item's own slot from where it shows, with its velocity; a turn that finds the four slots busy lands
    the chevron nearest its landing and takes its slot, so the block never grows. The chevron turned for 240 ms on a
    cubic-bezier(0.55, 0.55, 0, 1) before, restarted from rest by a reversal; the spring passes its end by a trace, which
    the rotation shows, and lands about 420 ms after the change; its resting angles are unchanged. A change makes one
    start; its frames repaint the `Tree` as the old turn's did, the landing frame included, and only while the last paint
    drew a turning chevron ("Unseen motion" of `Rendering_Win32Host.md`: a chevron collapsed away or scrolled out of the
    viewport keeps no frames, asks one tick at its settle, which lands it unseen, and is sampled on the host's clock when
    shown again before that). Under reduced motion, before the first
    paint, without a host, disabled or hidden, the chevron shows its state at once (one landing) and asks for no tick; a
    refused toggle lands its chevron where the model puts it. The rows' expand and collapse glide is unchanged ("Tree
    expansion and collapse motion").
  - `Grid` spinners (a `Spinner` cell, the busy header's glyph) and indeterminate marquees (a `Marquee` cell with no
    progress): `curve.loop`, rows of the catalog itself ("Grid busy header spinner", "Grid indeterminate marquee"). One
    loop in the `Grid`'s motion block, 0 to 1 repeated on the host's clock from the tick that starts it, serves every one
    of them; it runs while the last whole paint (or, when no paint has told, the model) shows one, and it stops, at rest,
    when none shows, when the `Grid` is hidden, disabled or leaves its host, or under reduced motion. A spinner steps
    through its four glyphs in 16 steps of 125 ms per loop (it showed a glyph for 120 ms of the host's absolute clock
    before); a marquee band crosses its track once per loop, linearly, in 2,000 ms (1,400 ms before), and its phase starts
    at 0 with the loop instead of from the host's absolute clock. While spinners alone show, the `Grid` is ticked once per
    step, at its deadline, and repaints when the glyph changes; it asks for no frame between steps (it asked for every
    frame before). A marquee in view repaints the `Grid` every frame, as before. Both repaint the whole `Grid` (the cells
    that show them are not tracked); the placeholder pulse of rows not ready ("Rows not ready") is unchanged. A still
    loop shows its still picture, as the `ProgressBar`'s indeterminate segment rests: a spinner its first glyph and a
    marquee its band centred on its track (under reduced motion the band was not drawn before). The rows' allocation
    clause is checked in Release only, as the sort glyph's.
  - `Grid` row hover fill: `spring.micro`, rows of the catalog ("Grid row hover in", "Grid row hover out"). The row that
    gains the hover fades its fill in and the row that loses it fades it out, each in one of four slots of the `Grid`'s
    motion block with its stable row id; it snapped before. The rows' allocation clause is checked in Release only, as
    the sort glyph's. The rules are in "Grid data caches".
  - `Grid` row selection look: `spring.micro`, rows of the catalog ("Grid selection in", "Grid selection out"). Each row
    in view whose selection changes moves every colour the selection changes by one progress in one of four slots of the
    `Grid`'s motion block with its stable row id; it snapped before. It lands at once in High Contrast (the catalog's
    High Contrast run expects one landing and no start) and when more rows change than slots. The rules are in "Grid
    data caches".
  - `Grid` rows after a data change (`W5.5`, opt-in with `Grid::SetLayoutTransitionEnabled`): `spring.spatial`, one
    progress for every row in view that the last paint drew elsewhere, in a block of its own (not the motion block, not a
    catalog row: the setter is off in the catalog's scenes). The rules are in "Layout transitions", "Grid rows".
  - `Tree` row hover fill: `spring.micro`, rows of the catalog ("Tree row hover in", "Tree row hover out"). The row
    that gains the hover fades its fill in and the row that loses it fades it out, each in one of four slots of the
    `Tree`'s motion block with its item; it snapped before. The rules are in "Tree row hover".
  - `Tree` row selection look: `spring.micro`, rows of the catalog ("Tree selection in", "Tree selection out"). Each row
    whose selection changes moves every colour the selection changes by one progress in one of four slots of the
    `Tree`'s motion block with its item; it snapped before. It lands at once in High Contrast (the catalog's High
    Contrast run expects one landing and no start) and when more rows in view change than slots. The rules are in
    "Tree row selection".
- The `MenuBar` item highlight (W5.4, third slice): `spring.micro`, rows of the catalog ("MenuBar item hover", "MenuBar
  item press", "MenuBar open item"). The highlighted item is the pressed one, else the selected one (the item whose menu
  is open, or the keyboard's item), else the hovered one, as before. Its look moves between its resting looks (none, the
  header hover fill, the header pressed fill; the text colour does not change) by three progresses in the bar's motion
  block, whatever the number of items: the highlight's presence on the highlighted item, that item's pressed tint, and
  the highlight leaving the item it left last, which fades out with the tint it left with. A change makes one start per
  progress whose target changes: the highlight onto an item from none, or off an item to none, one; from one item to
  another, two (one fades out, one fades in); a press or release on the highlighted item, one. An item that comes back
  while it fades out continues from the highlight it shows. A highlight that leaves an item while another item still
  fades out replaces that one at once, so at most two items are drawn in between however fast the pointer sweeps the
  bar. An in-between fill is drawn through the paint's transition brushes; at rest the bar draws exactly what it drew
  before. Its frames repaint the bar. Under `Remove`, before the first paint, without a host, disabled or hidden,
  and in High Contrast ("No color between two system colors"), it lands at once (one landing per progress) and asks for no
  tick; new items (`SetItems`) show their highlight at once. The bar's keyboard and pointer
  behaviour, its accessibility events and the popups (`MenuPopup`) are unchanged. The block is held only while a
  progress moves; at rest the bar keeps the block's pointer and a record of the look the last change left (the item and
  whether it shows pressed), 16 bytes more than before.
- The `MenuPopup` row highlight (W5.4): `spring.micro`, rows of the catalog ("MenuPopup row highlight in", "MenuPopup row
  highlight out"; in High Contrast both land at once). The row the highlight reaches (the pointer's
  row or the keys' row) fades in and the row it leaves fades out, each a progress from no highlight to the highlight in
  one of four slots with its item, in a block on the popup held only while a row moves and owned by the popup's content
  control (whose Tick advances it and releases it at rest). Slots are chosen as the `ComboBox` list's: a row highlighted
  again continues from the highlight it shows, and a change that finds the four busy lands the one nearest its landing.
  Every colour the highlight changes moves with the one progress: the fill (from its transparent form), the label and
  description, the accelerator, the icon glyph, the check or radio mark, the submenu arrow, and a slider item's track,
  stops and thumb border; at 0 and at 1 a row draws exactly what it drew before, and in between through the paint's
  transition brushes (no text layout is made and nothing is kept per row). The state does not wait: the highlighted
  item, the submenu that opens or closes on it, the keys, the command and UI Automation change at the moment they did;
  a row that keeps its highlight (its submenu open) moves nothing. The change repaints the popup as before; each frame of
  the fade then repaints the moving rows alone, cut to the popup's viewport, never another popup of the chain: the
  popup's content declares its painted extent (the popup's surface), so a region frame clips and culls it, and its paint
  skips every row that misses the frame's clip before decoding, styling or drawing it. The paint makes no heap
  allocation (a row's label is drawn from the item's text, or from a stack buffer once its mnemonic markers are removed),
  so a fade frame allocates nothing, nor does a whole repaint (it made one to three per row in view before). A popup
  window draws its shadow from a bitmap over its cleared composition surface, so a row's region does not grow to the
  shadow there. On a ten-row popup a row-to-row change repaints the popup once (100,800 pixels at 100%, 226,800 at
  150% on the test view), then about 14 frames at 60 Hz of at most two rows (11,880 and 26,820 pixels). The highlight lands at once (one landing per row under the motion core's rule, one for the change
  otherwise) under `Remove`, before the content's first paint since the popup opened, without a host, in High
  Contrast (the fill and the text it turns are two system colours with nothing between them; the `MenuBar`'s highlight
  lands there too), in rainbow mode (the text follows its fill), on a scroll of the popup
  and when its rows are built again (an item list, a DPI change, a measured description), and in a disabled content; a
  closed popup frees its block with it, and a content destroyed first (a host's detach) clears the popup's link and
  block. The popup holds 40 bytes more at rest: the block's pointer, its content control and the record of the look the
  last change showed (the pointer's row, the keys' row, the scroll offset), written by the changes and when the popup
  is laid out, never by a paint.
- The host's tooltip fade (W5.4, third slice): `curve.fade` (140 ms, cubic-bezier 0.55, 0.55, 0, 1), through the motion
  core, on the window host and the embedded host. The tooltip the host draws (its own `TooltipLayer`) fades in at a show
  (after the delay, a tracking `SetTooltip`, an inspection) and out at a hide (after the delay, `ClearTooltip`, a
  dismissal); it appeared and vanished at once before. The state never waits for the picture: `HasTooltip`,
  `GetTooltipText`, the delays and deadlines, the inspection, the dismiss gesture and capture, hit testing, hover, focus
  and UI Automation change at the same instants as before. A hide keeps the hidden tooltip's text, layout and rectangle
  until the fade lands (140 ms), then releases them as before. A show during a fade-out or a hide during a fade-in
  continues from the opacity shown; new text while the tooltip shows replaces it at once at the opacity shown (no
  cross-fade); a new show while the old picture fades out drops the old picture. A moved origin draws the tooltip at
  once at its new place. The end of an inspection, a DPI change, a hidden, minimized or detached host, a host that
  presents no frame at the change and `Remove` land the fade at once (one landing, no start, no tick); a theme
  change does not (each frame draws the current theme). An embedded view that is hidden or of no size presents no
  frame: a tooltip that shows, takes new text or hides while the view is in that state lands at that change and leaves
  no fade to play when the view is shown again. A fade that is moving when the view is hidden or loses its size lands
  at that call; a tooltip still waiting to show is dropped by the hide, and kept, with the rest of its delay, by the
  loss of size. A hide that only waits for its delay runs once the view is shown, and fades as any hide does.
  It fades in High Contrast too, as the removed child's fade of a layout transition does. The opacity is drawn through
  a layer, as the render effects' opacity is: no keyed brush per frame, so a fade frame allocates nothing once warm.
  Each frame of a fade repaints the tooltip's rectangle as a region;
  the show's and the hide's own frames repaint the view as before. The host's schedule asks for every frame while the
  picture moves and nothing once it has landed (`frame.tooltipFadeTicks` counts the fade's wakes; `tooltipDeadlineTicks`
  still counts deadlines only). The layer holds the fade's block only while it moves; at rest it keeps the block's
  pointer and its host's, 16 bytes more than before. A `TooltipLayer` placed in a control tree does not fade: it shows
  and hides at once, as before (a limit). The host's layer is not a control of the tree, so the control motion catalog
  cannot drive it; tests of the tooltip on both hosts prove the catalog's clauses instead.- The state changes given motion by the third slice of W5.4 (they snapped before), each a row of the catalog test:
  - `TextField` hover and focus: `spring.micro` ("TextField hover border and fill", "TextField focus border and accent
    bar"). One progress each in the field's motion block, which it holds only while one moves (the control grows by the
    block's pointer). The frame's border and fill are the resting looks of the two ends of each progress, mixed in the
    space of their ends at rest; the accent bar at the bottom of a field whose focus shows its chrome fades by its opacity
    alone, its geometry unchanged (4 DIP in from each side and 2 DIP tall; a field of 8 DIP of width or less shows none, and
    one less than 2 DIP tall a bar as tall as itself). A change makes one start; the resting looks, and the text, caret, selection,
    composition underline, mask, placeholder and the reveal and clear buttons, do not move. In High Contrast hover and
    focus land at once ("No color between two system colors"). Under `Remove`, before the first paint,
    without a host, disabled or
    hidden, a change lands at once (one landing) and asks for no tick; a field disabled, hidden or leaving its host in
    flight lands. The caret keeps its own clock, and a focus change keeps its caret, mask and blur work in their order
    before the motion starts. A focus change from one field to another ticks both fields for about 220 ms (on `FX1`'s
    100 ms steps, four ticks of each field, which the fixture plays in a phase of its own before each idle phase); a blur
    whose look still moves keeps the host's schedule until it lands, and the schedule empties then. A `NumericStepper`'s
    field moves the same way. The `RichTextEditor`'s frame, which reads the same resolver, still snaps.
  - `ComboBox` field hover, open and focus: `spring.micro`, for each `ComboBoxVariant` ("ComboBox Window hover", "ComboBox
    Window open", "ComboBox Window focus border", "ComboBox Edit hover", "ComboBox Edit focus border", "ComboBox Modern
    hover", "ComboBox Modern open", "ComboBox Modern focus accent"). One progress each in the box's motion block, held only
    while one moves (the control grows by the block's pointer). The field's fill and border, the drop button's fill and
    border, the split line and the Modern left focus accent (3 DIP in from the top and the bottom; a box of 6 DIP of height
    or less shows none) are the resting looks of the two ends of each progress, mixed in
    the space of their ends at rest; a part drawn at one end only (the Modern drop button's background, its focus accent)
    fades from or to its transparent form. The open look follows the popup opening and closing, which itself shows and goes
    at once; the Edit variant draws no open look, so its open lands. A frame of the hover, open or focus motion repaints the
    field alone (its bounds and reach: 7,828 pixels for a 200 by 32 DIP box at 96 DPI), and never the whole view with the
    popup open: the open popup makes the box's painted reach unbounded (W4.10), so the box maps the field's rectangle to the
    view itself. With the popup open that rectangle meets what the popup's blurred pane reads (W5.12), so the region grows to the
    popup as well (W4.9): 33,558 pixels for that box and its two-item popup in a 320 by 240 view, where each such frame
    repainted the whole view's 76,800 before. The opening and the closing themselves, and the first frame of a hover change,
    repaint as any repaint of the box. The text, caret, selection, placeholder, chevron, the
    text's inset and the popup do not move. In High Contrast focus, hover and open land at once. Under `Remove`,
    before the first paint, without a host, disabled or hidden, a change lands at once and asks for no tick; a box disabled,
    hidden or leaving its host in flight lands. While the host resets its interaction state (it detaches, replaces its
    root, or `ResetInteractionState` runs) a hover, focus or open look of a box that changes lands at once (the look the
    reset takes from the box, or one a handler gives a box from inside the reset), with every other look of that box
    still in flight; a box of which nothing changes there finishes a fade it had started.
  - `TagPicker` frame: `spring.micro` ("TagPicker frame hover in", "TagPicker frame hover out", "TagPicker frame focus in",
    "TagPicker frame focus out"). The frame's fill and border move between the Edit field's resting looks; at rest they are
    the Edit style of the hover and focus as before. Its hover is one progress of the picker's own for the pointer over a tag,
    the frame's padding or the inner box (the union): a hover arriving at the picker starts at once; one leaving it, which may
    be the pointer moving onto the inner box, is resolved at the picker's next tick, so a pointer moving from a tag onto the
    box (or back) starts no motion and the frame repaints nothing of its own. The host tells a hover change to the hovered
    control alone, so the inner box's own hover changes (the pointer straight onto the box from outside the picker, or off it)
    reach the picker only at the paint the host gives it for them (the picker paints its inner box's hover, below): the frame's
    motion then starts at the picker's next tick, one frame after the change, from the look it had. A change of the inner
    box's hover that lands at once (High Contrast, reduced motion that removes fades) does not wait for that paint: the box
    tells the picker (`TagPickerHoverAccess`), whose hover lands in the same frame and asks no tick. Its focus is the inner
    box's own focus field, read through `ComboBoxMotionAccess` (no second motion): while it moves the picker asks its own
    frames. The Edit variant has no open look, so the list opening and closing changes nothing of the frame. Each frame
    repaints the picker's bounds and the library's paint reach as one rectangle, never the view. With the inner box's list
    open the frame's region would meet the open list, which repaints the whole view, so a hover change then lands at once
    (and a hover in flight lands when the list opens). Only a
    paint of the picker on its own host asks for a tick or a frame: a picture painted outside it (a page's at a `TabControl`
    page change, a removed child's) and a frame verifier's reference paint ask nothing. The landings are the `ComboBox`
    field's: under `Remove`, before the first paint, without a host, disabled or hidden the hover lands at once and
    asks for no tick (a pending hover change too, drawn at once); hidden, disabled or leaving its host in flight it lands;
    hidden (itself or its `TabControl` page) it lands not hovered, since the host takes the hidden picker's and box's hover,
    so shown again its first frame shows the rest look and no stale hover moves away; in
    High Contrast focus (the box's) and hover land at once. While the host resets its interaction state the picker's
    own hover lands; the inner box's hover and focus are the box's, which land at a reset as the `ComboBox` field's do, and the
    frame lands with them; a reset calls no callback. The hover's block is held only while it moves. The tags have no hover,
    press or selection look: nothing of them moves.
  - `ComboBox` popup item highlight: `spring.micro` ("ComboBox popup item highlight in", "ComboBox popup item highlight
    out"). The row that gains the highlight (pointer or keys) fades its fill and text in and the row that loses it fades
    them out, each in one of four slots of the box's motion block with its item, chosen as the `Tree`'s and the `Grid`'s
    row hover choose theirs: a returning item continues from what it shows, and a change that finds the slots busy lands
    the one nearest its landing. A row in between mixes its look without the highlight (the selected fill, or none) and
    the highlight's fill and text. A frame repaints the rows of the moving highlights; their rectangles meet the Solid
    popup's shadow, which depends on the clip (W4.9), so a frame repaints at most the popup with its shadow reach, never
    the whole view: in a 640 by 480 view, a 212 by 248 DIP popup, one row to the next takes 15 frames of at most 77,559
    pixels where the change repainted the whole view's 307,200 once before. A scroll keeps a fade on its item; an item
    scrolled out of the list asks no frame while out of view, goes on with its fade when it shows again before its end, and
    otherwise lands unseen at one tick at its settle, with which the motion block goes. The highlight lands at once (one landing)
    under `Remove`, before the first paint, without a host, disabled or hidden (one landing per row the change
    moves), and, as one landing for the change, on a closed popup or one not painted since it opened, in High Contrast
    ("No color between two system colors"), in rainbow mode, and under a blurred popup material (Mica, MicaAlt
    or Acrylic with a backdrop, as the
    popup's paint resolves it), where a row's repaint grows to what the pane's backdrop reads, up to the whole view; a
    change that lands repaints the box as before (with the popup open, the whole view) and asks no frame. The
    popup opening, closing, its items or filter changing, its placement reset and a scrollbar drag land every highlight.
    No Direct2D resource is made by a fade after the first.
- A `TabControl` tab reorder (W5.9) commits once, at the drop. A left press on a tab body selects it and arms the drag,
  which starts after 6 DIP of horizontal movement; from then on the strip shows the tabs as they will be after the drop
  (the dragged tab in its target slot, the tabs it passed shifted by its width and the gap), computed from the cached
  rectangles without rebuilding the header layout, while the tabs, their pages and the selection keep their order. Paint,
  hit testing and UI Automation's pull queries read the tabs where the strip shows them. The slot passes a visible
  neighbour when the pointer crosses that neighbour's midpoint as the strip shows it, mirrored in right-to-left; hidden
  tabs are skipped and a fast move passes several. Letting go anywhere, even far from the strip, drops the tab in the slot
  shown: one `ReorderTab`, one layout and one `SetOnTabReordered` callback with the starting and final index, none when
  the tab lands where it started. Escape while the control has the focus (the key is handled), losing the capture,
  `SetTabReorderingEnabled(false)`, a tab added, removed, hidden, shown, retitled or made closable or not, the control
  disabled, hidden or leaving its host, and a DPI, density, flow-direction or bounds change end the drag with the order
  unchanged and no callback. A release acts on the tab that was pressed, found again by its identity, or on nothing: the
  application may change the tabs while the button is held, and a tab that slid under the pointer is neither closed nor
  selected. A press on a close button, and a press on a tab with reordering off, outlive a change of the tabs that leaves
  their tab shown, and do nothing when that tab is gone, hidden or no longer under the pointer. With reordering on, which
  is the default, a press on a tab's body is a drag that has not started: each change that ends a drag ends it too, a tab
  retitled included, and its release does nothing; `SetTabTooltip` and `SetSelectedIndex` end neither. A press starts no
  gesture when its selection callback, or another window of the thread told that it lost the capture
  (`WM_CAPTURECHANGED`), left the pressed tab gone or hidden, or the control disabled, hidden (itself or a control that
  contains it) or on another host, or when the control no longer holds the capture after that message. A window that
  calls `ReleaseCapture` in its own `WM_CAPTURECHANGED` handler releases the press's new capture: that click does
  nothing. The handler is at fault, and the control does not take the capture a second time. A press on a close button
  also ends, with its capture, when its own focus callback leaves the tab or the control in one of these states; making
  them reachable again before the release does not bring it back. A change of the tabs or of the host, or reordering
  turned off, made in a request of the release itself ends the drag as above: nothing is dropped. A release closes,
  selects and drops nothing when its own capture message, or the request of a drop, disabled or hid the control or a
  control that contains it. The left
  button alone holds a gesture: a second button pressed and released during one changes nothing, and the gesture, its
  capture and its preview go on to the left button's release. A gesture whose left release never came ends as a lost
  capture ends it: at the right button's release when `MK_LBUTTON` is not among its keys, and at a pointer move without
  `MK_LBUTTON` when no capture carries the gesture any more. During an active drag no hover highlight follows the
  pointer, no tooltip is scheduled (a
  shown one starts its hide delay), a move allocates nothing, and a move that shifts the dragged tab's picture and a slot
  change invalidate the header band only; where there is no picture, a move within the slot invalidates nothing and the
  selected chrome is drawn where the strip shows its tab without a
  preparation pass, which would repaint the whole control. While the pointer rests within 24 DIP of an overflowing
  strip's viewport edge, or beyond it over an overflow button, the control's `Tick` on the host's animation clock scrolls
  the strip toward that edge in proportion to the depth, at most 600 DIP per second, also under reduced motion (it follows
  the pointer; it is no transition); the cached rectangles move in place, the slot follows the tabs moving under the
  pointer, and the scroll is marked as a geometry change for UI Automation. Touch and pen contacts reach the same
  handlers. The tabs a slot change passes glide to their new places (`W5.5`) instead of jumping: one `spring.spatial`
  field per tab, sized when the drag starts (no later move or frame allocates), holds where the strip draws the tab's
  leading edge along the strip's content, so the edge auto-scroll and the glide add up without a jump. Paint draws a
  passed tab at its slot translated by the field's distance to it, snapped to whole device pixels; no frame lays out,
  measures, arranges or builds geometry, and a glide frame invalidates the header band only. Hit testing, the slot
  arithmetic and UI Automation read the tabs' slots, never the gliding places. A tab passed and passed back turns round
  from the place and speed it has; a hidden tab has no place to glide. The dragged tab is lifted: from the drag's start its
  slot shows the strip's own background, with the lines under the strip closed across it, and one opaque picture of the tab
  (its selected look, its title, its close button) with the popup shadow is drawn above every tab, down to the strip's
  bottom edge, where it stops at those lines and does not cover them; the strip's focus ring is not drawn meanwhile. The
  picture stays in the strip's row, keeps the distance from the pointer to the tab's leading edge that the press had, is
  drawn on whole device pixels, also while the strip scrolls, and is held inside the strip's viewport, whose clip
  cuts its shadow: it covers no overflow button and no pixel of the page. In High Contrast it has no shadow, and a popup's
  square corners and border. The picture and its shadow are one bitmap made at the drag's start; a drag frame makes no
  effect, brush or picture. `EmbeddedStatistics::pageSnapshotBytes` counts its bytes while it is held, and the work counter
  `memory.pageSnapshotBytes` those of each one made. After a drop the picture travels along the row from where the drag
  left it to the tab's slot on `spring.spatial`, and after Escape, a lost capture or reordering turned off to the slot
  the tab came from; it is released there. The travel is drawn only: the order and the layout, which hit testing and UI
  Automation read, are final before it starts. A drop's `SetOnTabReordered` callback runs in the same call, just after
  the travel has started, and a callback that changes the tabs or selects another one ends the travel there. Meanwhile
  the slot shows the gap, and the picture is on whole device pixels. It stops where it first reaches the slot: its
  spring passes the slot by up to 2 percent of the way and comes back, as a gliding tab shows, but no frame draws the
  picture past the slot, and the first tick that finds the spring less than half a device pixel short of the slot, or
  past it, releases the picture. A frame in flight allocates, lays out and creates nothing and repaints the header
  band only; the last one draws the tab in its slot. The picture is released at once, with no travel, where it is less
  than half a device pixel from the slot, under both forms of reduced motion, and where the control is disabled, hidden
  or not seen. A travel ends in the call that changes the tabs or selects another one, moves a tab by key, disables or
  hides the control or takes it off its host, changes its bounds, density or direction, hides an embedded view, or
  drops the device's resources; at the first frame at another scale or in a theme that changes a color the picture
  draws with; and at the next tick once reduced motion is on. A native window ends it with the memory it releases while
  unseen: in the call for a minimize and for `SetNativePresentationVisible(false)`, and for a hide when the
  `WindowHost.HiddenRelease` message that the hide posts arrives (a minimize or hide during a frame starts this when
  that frame has ended). A left press that reaches the control during a travel, on a tab, a button of the strip or its
  empty part, lands it first and then acts as a press; a right press, and a press that a control of the page receives,
  leave it going. Every other end of the drag releases the picture at once: a change of the tabs, the control
  disabled, hidden or off its host, and a change of its bounds,
  density, direction or DPI (a DPI change ends the drag where the bounds in DIPs stay as they are too). A left press that
  finds a drag still held, its release never seen, ends it as a lost capture does, but with the picture released at once,
  and then acts as a press, on the tab
  that the unchanged order has under the pointer: where the first tab was shown in the second slot, a press there selects
  the second tab. It selects nothing when the application disabled or hid the control, or a control that contains it, in
  a request that the drag's end made. The motion block
  the picture was held in goes at the control's next tick, which the drag's end asks; under reduced motion a cancel and a
  drop in place ask none. The picture follows the pointer under reduced motion too, with no tick. A window's lost device or
  hide releases it during the drag (an embedded view's ends the drag with its capture), and so does a frame drawn on
  another device, at another scale, in a theme that changes a color it draws with, or with another tab selected; the tab
  is then drawn in its slot and the drag goes on. That frame, or
  the first one once the strip can be seen, asks one tick, which makes the picture again under a still pointer; none is
  asked while another tab is selected. The page is painted between the strip and the picture, and a control's `Paint` may
  end the drag or release the picture: the picture is read again after the page, and drawn only when it matches the
  device, the scale and the theme as they are then. A frame that finds none there shows the gap alone and repaints the
  strip in another frame. There is no picture before the strip's first paint, under a transform that is not a
  translation, over the snapshot budget or after a capture that failed: the tab is drawn in its slot and the drag works
  alike. The picture is tried once in a drag, and again only after the control's prepared visuals are dropped (a lost
  device, a host with no size, a redraw held by `WM_SETREDRAW`) or the window is hidden. The picture of a page change
  that still fades counts against the same budget, so the one try can fail for that reason too, and it is not made again
  when the fade ends. Hit testing, the slots and UI Automation never read the picture. Escape,
  losing the capture and `SetTabReorderingEnabled(false)` glide the passed tabs back; the drop goes on with the glides
  in flight from where they are drawn; every other end lands every tab at once and leaves no glide state. Under reduced
  motion every tab lands at once and no frame is asked; a window that cannot be seen holds the glide as it holds the
  other control motions.
  The application may destroy the control inside any request a drag's end, a landing or an auto-scroll tick makes (an
  embedded host calls `requestPreparation` at once): a landing asks no repaint of its own, the change that caused it
  repaints the whole control, and nothing of the control is read after a request that can run the application's code. The
  same holds where a window is told that a gesture's capture went (`WM_CAPTURECHANGED`), at each release and at each
  change of the tabs or of the control that ends a drag. There the application may also change the tabs or move the
  control to another host: the tabs are read again, the callback's final index is the moved tab's when it is called, and
  the host the control left is asked nothing more. That holds too where the application moves the control to another host
  in a close-request or closed callback, in a focus callback of a press on a close button, or in a request of a lost
  capture.
  The keyboard reorders too, only while reordering is enabled: Ctrl+Shift+Left and Ctrl+Shift+Right (Alt not held) move
  the selected tab to the place of the nearest visible tab on that side of the strip, mirrored in right-to-left, passing
  over hidden tabs and never wrapping. At the strip's end, with one visible tab, and while a drag shows its preview, the
  key is handled and does nothing. One press, repeated presses included, is one drop: one `ReorderTab`, one layout, one
  `SetOnTabReordered` callback with the starting and final index, and what a drop publishes to UI Automation; the moved
  tab stays selected, the focus stays, and an overflowing strip brings the tab into view. A pointer press still held
  without a preview ends with the move; the application can see its capture go, so the setting, the selection and the
  neighbour are read again after it, and nothing moves when reordering went off or no place is left. At the strip's end
  the press goes on. The passed tab and the moved tab glide to their places from where they are drawn, and no other tab
  starts a glide. The selected chrome, the gaps it opens in the separators and the focus ring glide with the moved tab; a
  selection change still in flight at the press lands first, its chrome at once on the selected tab. A move that must
  scroll the strip to show the moved tab lands at once, with any glide in flight, and asks no frame: the places tabs glide
  from are held along the strip's content, so the tab would first be drawn going back by the scroll. Under reduced motion,
  either form, both tabs are there at once and no frame is asked for them.
  While tabs glide, a drag's included, the selected tab is painted last, so its card covers the titles it passes in either
  direction. On a strip that overflows, the selected tab's ring is clipped to the strip's viewport and the ring's own
  reach, in a glide and at rest: it is never drawn over a scroll button. A selection change during a glide
  moves the chrome between the two tabs' drawn places, so it starts where it was drawn; between two tabs the chrome lies
  under the titles, as in any selection change.
  The hover names a place: after a move by key the hovered tab is the one now under the resting mouse, its close button
  with it, and a click there without a move acts on that tab. When the host knows no resting mouse the hovered index
  stays. A tooltip shown or pending for a tab starts its hide delay, as at a drag's start.
  The callback runs last, once per press, and may change anything: removing the moved tab or destroying the control ends
  the matter; turning reordering off leaves the move done, and the next chord selects; a move from inside the callback is a
  move of its own, with its own callback. It is not called when the application destroys the control in a request made
  before it. With reordering off, with no selected tab and with any other modifiers, the arrows select as before.
- The test probe (`Detail::MotionProbe`, a seam compiled only under `DXUI_ENABLE_DIAGNOSTICS`, W5.4) covers every field
  kind: an animated scalar, color or vector, and a raw `MotionValue` a control keeps. `MoveAnimated` moves each (the raw
  value through its own overload, landing as `AssignAnimated` lands), and the probe records each start or landing with the
  field's kind. A capture frozen at a progress reads each moving field per component (a color per channel in its motion's
  space) between where it started and its target; a control's Paint reads a raw value through
  `Detail::SampleMotionForPaint` so it freezes too. Without diagnostics no sample or assignment reads the probe.
- `Detail::AnimatedVector<N>` animates N floats under one token (each component its own `MotionValue`; it lands when all
  have): the render effects' matrix and clip below. `Detail::AdvanceAnimatedRouting(control, host, nowTickMs, frame,
  fields...)` is `AdvanceAnimated` with the frame's routing named: `Affects::Paint` repaints as above; with `Affects::Hit`
  the frame also moves the pointer hit revision (`InvalidateHitTest`, which marks the control's accessibility geometry) and
  repaints as the attested geometry move that is.

### Render effects

A control's render effects (performance and motion plan W5.3, `DXUI_HAS_RENDER_EFFECTS`) change how its subtree is drawn and
hit, never its layout: `SetRenderTransform(matrix)`, `SetOpacity(opacity)` and `SetClip(rect)` or `SetClip(roundedRect)`
with `ClearClip()`, read by `GetRenderTransform`, `GetOpacity` and `GetClip`. Each setter takes a `PropertyMotion`:
`Immediate` (the default) takes the value at once; `SpringMicro`, `SpringControl`, `SpringSpatial`, `CurveFade` and
`CurvePage` animate it under that motion token as an animated assignment does (above), and land at once under the
`Remove` form of reduced motion; under `Reduce` the transform and the clip land and the opacity still fades. A getter
returns the target, not the value in flight. The storage is `Control::RenderEffects` in the control's side
state, allocated on the first effect that differs from the default (an identity transform or an opacity of 1 assigned to
a control without effects allocates and routes nothing); `sizeof(Control)` does not change (the side state replaced the
form-presentation pointer, which now lives beside it).

- The transform applies to the subtree about the centre of the control's bounds: drawing a point p of the subtree puts it
  at (p - c) M + c, c the centre, M the matrix, before the transforms of the control's ancestors. Layout is not affected:
  bounds, measurement and arrangement are the untransformed ones, and so are the coordinates a control's own `Paint`, `HitTest`
  and pointer handlers see.
- A pure translation (no scale, rotation or skew; those are exempt) is drawn with its Y on whole device pixels in every
  frame, animated or at rest, so a subtree's box and its text move together without shimmer; X is used as given and is
  the exact target once the motion rests (W5.13). Every pure translation is snapped, with or without text below it (marking
  the subtrees that draw text would cost retained state or a walk): a slow vertical slide of a shape steps a whole device
  pixel at a time. Paint, the painted extent, hit testing, UI Automation and the mapping helpers read the same snapped
  sample. The snap applies only when the control's own transform is exactly a pure translation. Inside a scaled or
  rotated ancestor nothing lands on whole device pixels, the snapped translation included (exempt). A scale that lands
  on exactly 1 while a translation is still moving snaps Y from that frame on, a step of up to half a device pixel.
- Where the surface's pixels per DIP is not a whole number (125, 150 and 175% among others), the subtree of such a snapped
  translation is painted with the device context at 96 DPI and the pixel scale in its world transform, the translation in
  device pixels. Every DIP lands on the same device pixel as before; DirectWrite, which rounds a text baseline with the
  world's translation unscaled, then rounds it on whole device pixels, so the text keeps its row against its box. At a
  whole scale above 1 (200%) the subtree is painted as before, since the same paint there rasterizes the glyphs
  differently: a translation of an odd number of device pixels can still draw the text one device pixel off (open).
  This applies at rest too, to a static non-zero translation. It applies only where the world the control is drawn in
  is itself axis-aligned at unit scale: a translated control inside a scaled or rotated ancestor is drawn as before. A
  translated subtree nested in it composes into the same world, its Y rounded onto whole device pixels as the outer.
  The host keeps this state (the context, the DPI it had and the scale moved into the world); it is never inferred from
  a context's DPI, and the DPI put back is exactly the one found. The popup material and transient surfaces and a
  `PageHost` transition's snapshots inside such a subtree are painted and placed at that DPI as before, also when the
  transition starts inside it (a snapshot is painted on its own context, the subtree's state untouched); a page the
  transition paints live, and its landing frame, are painted at device scale as at rest, with the scale the host keeps
  and its Y on whole device pixels, so a transition there keeps its text's row against its box in every frame, its first
  included (W5.13 rounds 3b-2 and 4a). `DrawButtonChrome` called without a host on a host's context in that state takes
  the surface's scale for its border, as with a host. A `Grid` hands its icon delegate
  (`IGridDelegate::GetGridIconBitmap`) the context at that DPI with its world in DIPs. Any other paint code there, an
  application's own `Control::Paint` and `PaintOverlay` included, draws in DIPs into the world it finds and takes the pixel
  scale from the host (`ControlHost::GetPaintScale`, the surface's exact scale; `GetDpi` is the host's whole-number DPI),
  never from the context's DPI or the world's scale: inside such a subtree
  the context is at 96 DPI with the scale in its world. Below a scaled control inside such a subtree the pixels differ
  from the paint without device scale (embedded host, W5.13 round 4c: a scale of 1.5 changes the antialiasing, of text
  above all, in up to 1,490 pixels by up to 169 levels a channel, no shape moving by a pixel); below a rotated control
  they are the same. Measured on both hosts (W5.13 round
  3b-1), the window host with ClearType: under a translation drawn at whole DIPs both ways of painting give the same
  pixels, colour emoji excepted (at most 4 levels a channel at 150 and 175%); under one the snap draws between DIPs
  every text differs, since the old paint put it off its row. Under a translation by whole device pixels a subtree draws
  its untranslated pixels moved by them, static or sliding, except (measured, W5.13 rounds 3c to 4b): a hairline stroke
  at positions that are whole pixels only up to float rounding (a few pixels by up to 24 levels in Direct2D alone; in the
  library's controls up to 10 pixels by 1 or 2 levels on a `Checkbox` indicator and 5 by 16 on a `TextField` border), and
  on the window host at 175% with ClearType the colour fringes of text whose device start lies on a quarter pixel, which
  change at one position in seven of a horizontal move (inherent to Direct2D's ClearType glyph placement). A `ScrollPanel`
  draws its content the same way (W5.13, decided 20 December 2026): under its drawn offset, the logical offset rounded to
  whole device pixels with the host's `GetPaintScale` (at 100% too), pushed as a pure translation, so content scrolled
  away from 0 is painted at device scale at 125, 150 and 175% and keeps its text's row against its box; at offset 0
  nothing is pushed and the content is drawn as before, and at 100% and 200% the state is not entered. The drawn offset
  is the one place that turns the logical offset into a position: the paint, the overlay pass (a `ComboBox` popup, a
  `PopupLayer`'s content), hit testing and pointer positions, the anchors of popups, context menus and tooltips, the
  caret and IME rectangles, UI Automation rectangles on both hosts and the paint regions all read it, so content is found
  where it is drawn. `GetScrollOffset`, `SetOnScrollChanged` and the scroll bar's thumb keep the logical, unrounded offset;
  a logical change that leaves the drawn offset where it was draws the same content. A nested `ScrollPanel` composes its
  own drawn offset into the same world, both on whole device pixels; under a scaled or rotated ancestor (or render
  effect of the panel itself) the state is not entered and the content is drawn under the rounded offset as before.
  A child of scrolled content follows the rule above for a translated subtree in its own `Paint` and `PaintOverlay`.
  Measured (WARP, the rigid-move scene scrolled by every whole device pixel from 0 to 130): the content is its unscrolled
  picture moved, except colour emoji and the rest `kScrollRigidRest` names (Embedded.Tests.CrispGeometry.h).
- The clip is in the control's own coordinates with the origin at its bounds' top-left corner, applied before the transform
  (it turns with the control). A rectangle is pushed as an axis-aligned clip; a rounded rectangle, or a rectangle the world
  transform turns or skews, as the geometry mask of a layer. Its geometry (`ID2D1RoundedRectangleGeometry`, counted) is
  made for the clip's target once and kept until the target or the device's factory changes, never per frame; while a
  clip moves, the mask's transform maps the geometry onto the rectangle in flight (its radii scale with it). A dimension
  the target collapses to zero takes its size from the clip when the geometry is made, so a clip closing to an empty one
  narrows in flight. An empty or inverted clip (right not past left, or bottom not past top) draws nothing of the subtree
  and makes no geometry. The first `SetClip` is taken at once (there is nothing to move from); `ClearClip` removes it at
  once. `SetClip({left, top, right, bottom})` is the rectangle: the rounded-rectangle overload is a template constrained
  to `D2D1_ROUNDED_RECT`, which a braced list cannot deduce.
- Opacity 1 draws the subtree directly. Opacity 0 draws nothing of its paint pass, the root's included (an empty clip is
  pushed and its `Paint` is not called), and changes no hit testing: a transparent control is hit as an opaque one, as in
  WPF. Overlay content inside it is still drawn (below). Between them the subtree is
  drawn as a group: `PushLayer` with the opacity and no layer object (`PushLayer(parameters, nullptr)`), so Direct2D
  manages the intermediate and nothing is created per frame; the group composited at the opacity equals the subtree drawn
  at opacity 1 offscreen and composited once (no library control declares a single-primitive paint, so the opacity is
  never folded into its brushes). There is no tile path.
- Hit testing maps the point into the control's coordinates through the inverse transform, then tests the clip; a point
  outside the clip misses the control and its subtree. A transform whose determinant is 0 (to 1e-9) draws nothing and hits
  nothing. The overlay pass (`PaintOverlay`, `HitTestOverlay`) follows the transform alone: overlay content is drawn under
  no clip and at full opacity, as it is under no viewport clip.
- The painted extent of a control with effects is the box of its extent cut by the clip and transformed, empty at opacity
  0, under an empty clip or under a non-invertible transform; a panel's subtree extent, the region a change adds and the
  culling of its children follow it. A subtree that holds overlay content (a `PopupLayer`) has its extent transformed
  only: no clip or opacity of the effects above it cuts it. A changed effect adds the subtree's extent under the effects
  shown on screen, then its extent under the new ones; each frame of a moving effect adds the subtree's extent under the
  effects of the frame on screen, then the routing of the new frame adds it under the new ones. Each extent is mapped to
  the view through the effects of the ancestors as they are at that moment, so with nested moving effects the outer
  control's frame adds its whole subtree at both: the region holds the pixels whatever order the two tick in.
- Every reading of the effects (the paint, the region, the culling, hit testing, UI Automation and the unseen test below)
  samples them at the instant of the frame on screen: their last tick, or the change that moved them. None reads the
  clock again, which can move between the tick and the paint (an embedded preparation follows the application's clock,
  a native frame painted outside a wake reads the time) and between two reads of one paint.
- UI Automation reports transformed bounds: a control with effects is a scope of the published rectangles whose
  transform composes its matrix with its ancestors' and whose clip is the box of its transformed clip, so each rectangle
  of its subtree resolves to the box of its transformed corners (`ElementProviderFromPoint` tests that box). Opacity does
  not hide an element; a non-invertible transform shows none of the subtree.
- Effects advance at the host's tick sites (`RenderEffectsAccess::Tick`, both hosts' due-request walk and the panels' own
  walks): the control's `Tick` first, then one `AdvanceAnimatedRouting` of its three fields, routing `Paint | Hit` while
  the transform or clip moves and `Paint` for an opacity alone. A control without effects pays one null test. Their wakes
  follow the unseen-motion schedule: a stated class folds the effects into its stated motion, and the unseen test takes
  its extent under its own and its ancestors' transforms and clips. While a transform or clip moves, the extent is the
  box of where it is and where it goes (its target), so a control sliding in from off the view or a clip opening from
  empty is not held from its first frame; at rest, only where it is, so the effects of a control at rest out of view
  (scrolled out, or moved off the view) are held and land at their settle time with one tick, and are where the clock
  puts them when shown again. An opacity never makes a control unseen (a subtree fading in from 0 is not held), and
  neither does a non-invertible transform that is moving.
- Positions and anchors: a pointer position reaches its target in the target's own coordinates, through the inverse
  transforms of the target and its ancestors. Whatever a control places in the host from its own coordinates is placed
  where it is shown, through one mapping (the transforms of the control and its ancestors and the scroll offsets of the
  ScrollPanels on the way; clips and opacity ignored), a rectangle as the box of its four mapped corners: a context menu
  opened by a right click at the clicked point, one opened from the keyboard at the reading-order start of the control's
  rectangle as shown, a tooltip at the pointer, the caret and IME composition rectangles and the text extents reported to
  TSF and to an embedded host's text service (and an embedded text hit test's point, mapped in), a `ComboBox` popup's
  room and backdrop, and a `MenuBar` item's menu anchor. UI Automation's scopes use the same box, and so do its text
  range rectangles; a text pattern's `RangeFromPoint` maps its point in. A `ScrollPanel`, which
  receives the pointer for its content and forwards it, hands every child position (press, double and triple click,
  middle press and release, move, release, wheel) in that child's own coordinates, through the transforms between the
  panel and the child, and every container asks its children whether a press dismisses their overlay at the point in
  their own coordinates. A singular transform on the way delivers nothing; a forwarded gesture's release that cannot be
  mapped reaches its child as a capture loss.
- Cursor: a host resolves the cursor of the control under the pointer (or the one holding the capture) at the point in
  that control's own coordinates, through the same mapping as a pointer event; a point that cannot be mapped gives the
  default cursor. The embedded host has no cursor query.
- Hover under a moving effect: each host keeps the last position of the mouse while it rests over the host (a touch or
  pen contact's input, the mouse's leave and a non-client move forget it, so contacts leave no hover behind). A change of
  a transform or a clip (an assignment, or a tick that moves one) marks the host; the next tick stage, after the due
  ticks where motion advances and never during paint or composition, resolves the hover once at that position as a
  pointer move there does (hover change and the hovered control's `OnMouseMove`), only when no mouse button is down, no
  control holds the capture and no contact is pressed or hovering. A mark made outside a wake asks for a wake at once,
  after the change is written and routed and only while the control is still alive: that request can run the
  application's code (an embedded host's preparation callback), which may destroy the control. A host that cannot tick
  keeps the mark and resolves the hover at its first tick once it can: a hidden or minimised window and an embedded view
  that is invisible or zero-sized do not wake for it (a window hidden through an ancestor probes once a second, as for
  any held request), and an embedded application that does not call `AdvanceAnimation` is asked once, not again.
  The embedded host does it in its own `AdvanceAnimation` tick with the position the application last sent, with no
  clock or timer of its own. A tick in which no transform or clip changed (an opacity alone included) runs no hover
  update (work counter `effectHoverUpdates`). Content moved by a scroll is not covered by this rule.
- Limit (decided): under a rotation or a skew, the library's axis-aligned clips (a `ScrollPanel` viewport, the text
  editors, `Grid`, `Tree`, and an effect's rectangle clip when no geometry is made for it) clip to the bounding box of
  the rotated rectangle, and an anchor rectangle (caret, popup room) is the bounding box of the mapped rectangle.
  Clipping containers under a rotation or a skew are not supported in this version; no geometry-mask clip is made for
  them.

### Page transitions

`PageHost::SetPage(page, connectedAnimationKey)` on a host with motion starts a page transition drawn from the pages'
content (performance and motion plan W5.6; `src/Controls/DxUi.PageTransition.cpp`). The incoming page's progress runs on
`curve.page` (250 ms): it fades in from opacity 0 and slides in from 24 DIP toward the trailing side; the outgoing page fades
out and moves 12 DIP toward the leading side. When `connectedAnimationKey` names a control in both pages (the source in the
outgoing page, the target in the incoming one), that element flies from the source's rectangle to the target's on
`spring.spatial` while the source's picture cross-fades (`curve.fade`) into the target's live paint, drawn at the same
moving rectangle. The transition ends when its last motion lands (a connected flight outlasts the page's 250 ms). Both
rectangles are read from the laid-out controls at the transition's first painted frame, after layout has run (`SetPage`
runs before the incoming page is laid out, so a layout container's children have no place yet then); the target's is read
again at every frame, so a target that moves during the flight without a size change of the `PageHost` is followed and
the flight ends where the target is drawn at rest.

- **Snapshots.** At the transition's first painted frame the `PageHost` renders the outgoing page into one bitmap and, with a
  connected element, the source into a second: premultiplied BGRA at the frame's DPI, covering the whole device pixels
  under the page's bounds (or the source's) at the screen's sub-pixel phase, the page's own pixels over transparent, on a
  device context of the `PageHost`'s own (made at that frame from the frame's device and released with the snapshots, so
  no clip or layer of the frame applies, and no device is held at rest).
  From then on the outgoing page is drawn from its bitmap with `DrawBitmap` opacity (nearest neighbour while its pixels
  fall one to one on device pixels, linear while it is between pixels): it is not painted again. Its ticks go on: the
  `PageHost` no longer walks it, but a control in it that asked the host for frames (a spinner, a caret, its own
  transition) is still ticked through the host's frame schedule until the page is detached at landing, and what it
  changes is not shown; no existing call stops a subtree's requests without detaching it. The page
  object is kept, and detached and destroyed once, at the end as before. Its detach and its destructor are application
  code, which may destroy the `PageHost`: nothing of the `PageHost` is read after either unless it still exists. The
  snapshots are released when the transition ends, when the `PageHost` leaves its host and when the device they were
  made on is lost or replaced.
- **The first frame equals the live one.** At progress 0 the picture drawn from the snapshots equals, on WARP, the live
  paint it replaces within 1 level per channel on every pixel, and the pixels that differ at all are partially covered
  ones (antialiased shape edges and glyph edges); a fully covered pixel is identical. The tolerance comes from the
  compositing order: a snapshot holds the page drawn over transparent pixels and is then drawn over what is behind it,
  where the live paint blends each edge onto the backdrop directly, and the two round an edge's partial coverage
  differently by at most 1 level, which is not visible. Text antialiasing, rendering parameters and pixel alignment are
  the frame's. The source's snapshot is drawn at whole device pixels vertically in every frame; the outgoing page moves
  horizontally only. A snapshot's text is grayscale where the frame's is ClearType (the native window host's default on
  its opaque swap chain; the composition swap chain and the embedded host draw grayscale): Direct2D draws text inside a
  layer grayscale, so a page in transition was never drawn in ClearType, before W5.6 (each page under a layer in every
  frame) or after it (the fading page's layer). On such a host the reference of this rule is the transition's live path
  at the same progress, the page painted under its layer, and the snapshot meets the rule against it.
- **When the element flies.** The connected element flies only if, at the transition's first painted frame, both its
  source and its target are drawn whole and opaque in their pages: their ancestors below the page are all `Panel`s, no
  transform turns or scales them, each lies fully inside every clip between it and its page and of the page root itself
  (a `ScrollPanel`'s viewport, `GetViewportRect()`, which leaves out its internal scrollbar, at its drawn scroll offset; a
  clip effect; a rounded clip counts as its rectangle inset by its radii on both axes, so an element that reaches into a
  corner's band does not fly), neither it nor any ancestor up to and including the page root is hidden or has an opacity below 1, and nothing its page paints after it overlaps it: a later sibling of it
  or of an ancestor overlaps it when the sibling's bounds, grown only by an overhang its class declared itself
  (`DeclarePaintOverhang`), meet its bounds. A later sibling that is a panel (`Panel` and its kinds, `ScrollPanel`,
  `PopupLayer`, a `PageHost` at rest) overlaps it also when one of its visible descendants does, by the same rule (a
  `ScrollPanel`'s descendants cut to its viewport), whatever the panel's own bounds: a floating button in a group panel
  left at empty bounds counts. The library's focus reach is not counted (rows stacked with no gap do not
  overlap), a control that declared nothing is taken by its bounds, one with an unbounded reach (an open `ComboBox`
  list) overlaps, and one moved by a render transform is taken by its painted extent under it. So a row fully in
  view in a scrolled list flies and starts exactly where it was drawn, a row cut by the viewport, under a faded panel
  or under a later overlapping control does not. Otherwise the page transition runs without a connected element, as
  when the key matches nothing; it ends with the pages' motion. The check is one walk at that frame and costs nothing per
  frame. It is not made again during the flight: a target that stops being fully visible meanwhile (a scroll of its
  page's `ScrollPanel`, a fade or clip set on an ancestor) is still drawn whole and unclipped at the moving rectangle
  until landing, where it takes its place as the page paints it. The source's picture covers its paint's reach (a focus ring, a shadow) cut to the same viewports and clips, so
  what the live paint cuts at a viewport's edge is cut in the picture too.
- **Incoming page.** Painted live under `PushLayer(parameters, nullptr)` (Direct2D's pooled layer) while its opacity is
  below 1, under an axis-aligned clip to the `PageHost`'s bounds once opaque. No layer resource is created in any frame
  and no layout runs during the transition. A page the transition paints live (an outgoing page that did not fit the
  budget, or under a transform that turns or scales it) is drawn the same way.
- **The connected element is never visible twice.** While it flies, the incoming page's paint leaves the target's subtree
  out (and a live outgoing page leaves the source out); the `PageHost` paints the target at the moving rectangle under a
  paint-time transform (the map from its laid-out rectangle to the moving one) and opacity of its own. The target's own
  render effects (`SetRenderTransform`, `SetOpacity`, `SetClip`) are never written and compose inside that transform.
  The accent rectangle drawn before W5.6 is gone.
- **Budget.** Both bitmaps of a `PageHost` count against 16 MiB (`kPageSnapshotBudgetBytes`, until W9.8's cap replaces
  it): an outgoing page whose snapshot would not fit (a 4K page is 31.6 MiB) is painted live at full quality for its
  transition. The paint that makes a retarget's composite holds the interrupted transition's snapshots beside it (the
  composite is drawn from them), up to twice the budget for that paint (Core_PerformanceAndResources.md, "Page transition
  snapshots"). The bytes held are reported by `EmbeddedStatistics::pageSnapshotBytes` (also in `retainedBitmaps` and
  `retainedBitmapBytes`); the bytes made are counted in the work counter `memory.pageSnapshotBytes`.
- **Retarget.** `SetPage` during a transition that has painted starts from what is shown. At the next paint the
  interrupted transition as it shows then (its outgoing picture or live outgoing page, the interrupted incoming page, its
  connected element) is always rendered into one bitmap, the composite, which becomes the outgoing picture and keeps
  moving with the interrupted incoming page's own motion: the interrupted incoming page's position and velocity carry on,
  so nothing jumps or disappears. Everything else in the composite moves with it: the interrupted outgoing picture and a
  connected element still in flight keep their place in it (no position step) but take that page's velocity, so a
  flight stops flying at a retarget and travels and fades with the composite, whether or not the new page has a target
  for the same key (a retarget starts no new flight). The picture of the frame after equals the frame before within 2
  levels per channel (the composite holds the faded pages blended over transparent pixels in 8 bits and is blended
  again, so a translucent pixel rounds once more). The
  interrupted transition's outgoing page is
  detached and destroyed once: at once when it was drawn from its snapshot, after the composite is made (at the next
  tick, outside paint) when it was painted live. When the full-size composite does not fit the budget, it is made at the
  largest scale that fits: after a retarget on a view larger than the budget allows, the fading content is shown at a
  reduced resolution. When no composite can be made at all (a transform that turns or scales the `PageHost`, a bitmap
  that cannot be created), the transition lands at once on the incoming page. A second retarget during the first does
  the same. A retarget starts no new flight. `SetPage` before the transition painted anything replaces the incoming page
  only.
- **Size, DPI, device.** A change of the `PageHost`'s bounds, of the DPI or of its flow direction, or a device lost or replaced, during a
  transition makes the snapshots wrong: the transition lands at once on the incoming page (the next frame shows it at
  rest, the next tick ends the transition), never a stretched or stale picture. This holds too between a retarget and
  the paint that makes its composite (a resize, a DPI or flow direction change there lands the transition; the retired
  page is never drawn at its old bounds). A `PageHost` hidden during a transition (itself or an ancestor) lands it at
  once: its outgoing page is detached and its snapshots and their context are released, so a hidden `PageHost` holds
  nothing of a transition, and shown again it shows its page at rest. A page change made while the `PageHost` is not shown
  lands at once under every form of motion: the page that leaves is detached and destroyed inside `SetPage`, one landing is
  recorded, no snapshot is made and no tick is asked, and shown again it shows its page at rest. Not shown is: itself or an
  ancestor hidden; its embedded view hidden or of no size; its native window not visible (hidden, never shown, a minimised
  top-level window, or hidden through an ancestor window: hidden, minimised at the top level or in a redraw block) or with
  its presentation or its redraw turned off. The window is asked at the call, so a change made as soon as it is shown again
  animates. A window that is only occluded is shown, and so is a minimised child window (an MDI child). A host with no window
  yet is shown unless its presentation or its redraw is off, and an embedded view is before its first `Prepare` unless it was
  hidden: a page that replaces another there begins a transition, which is held until the frames come.
  A page's detach, its destructor and its tick are application code, which may take the `PageHost` out of its host and
  destroy that host; so is the detach of a child of the page, while other children are still to be detached, and so are the
  focus, capture, tooltip and invalidation callbacks `SetPage` raises. None of the pages the `PageHost` holds, nor any
  child of them, is then left on that host, the page `SetPage` is attaching included. Any panel, `Expander` included, keeps
  the same rule for its children: when a child's attach or detach moves the panel, every child ends on the panel's own host
  (a child that is joining a panel which is moved again and again ends on no host: `Rendering_EmbeddedD3D11.md`),
  and a host destroyed there leaves none of them on it, nor any of the children `ClearChildren` is taking out; one of those
  that its own detach destroyed is not read again. A `PageHost` that goes from one host to another ends its transition before
  a page of it joins the next host, also when the host it left is destroyed during that change. A focused text field put back
  on the host it was leaving blinks its caret again only while it still has the focus.

  A host that is neither the one a control leaves nor the one it joins ends no change of that control when it is destroyed.
  When the host it leaves is destroyed, a control that has reached the next host stays there and its join is completed; one
  that has not goes to no host first, and only the move of its container, or the attach that is running, then brings it to
  the next host. When the host it joins is destroyed, a control that has reached it goes to no host, and one that has not
  stays where it was. A child then follows its container, as above. Where a `PropagateHost` override keeps such a
  "no host" from the library, the library takes that control off the destroyed host by its own step. It does so for a
  control that is itself changing host, and at any depth below one, also below a control that passed the call on and in
  a collapsed `Expander`, whose content is no logical child. It runs nothing of what a derived control does after its
  base call: an override must still pass the call on each time.

  A rich title that a control was showing as a tooltip is closed when that control's own leaving reaches the host, and
  stays closed when the control is put back on the host it was leaving: the pointer's next move over the titled element
  asks for it again. A container put back before its child's own leaving has begun closes nothing.

  A control whose container a request of its join takes out, and a request of its leaving puts back, has not left and has
  joined whole: the host counts it for hit testing, and its layout, its preparation and the tick it had pending are asked
  for. A join therefore asks for the tick last.

  All this limits the harm; it permits nothing: an
  embedded view's preparation callback must not destroy the view
  ([hosting](../../docs/hosting.md)), and `ControlHost::SetRoot` still reads a host destroyed while its new root joins it.

  `SetPage` refuses the page change when such code takes the `PageHost` out of its host, puts it in another, or takes it out
  and puts it back, between the end of the new page's attach and its installation, whether a transition was running or not.
  That code is the detach of a page or of its child, the destructor of a page that was already leaving or of a page never
  painted, and the focus, capture, tooltip and invalidation callbacks `SetPage` raises there. Then:
  - the page the call brought is detached and destroyed;
  - the `PageHost` keeps the page its own detach left it, at rest, with nothing of a transition held, and every control of
    that page is on the host the `PageHost` ends in. `SetPage(nullptr)` obeys the same rule: the page stays;
  - it may keep no page: when the page replaced was never painted and its destructor takes the `PageHost` out, that page is
    gone, and the detach has ended the transition and destroyed the page that was leaving.

  A `PageHost` moved at another moment of the call does not refuse the page; the new page follows it:
  - while the new page takes its bounds or is attached, with no transition running: the new page is installed, on the
    `PageHost`'s host or on none. A `PageHost` that is moved again each time the page follows it, more than four times, and
    ends on a host refuses the page, which is then on none (`Rendering_EmbeddedD3D11.md`). With a transition running, the
    `PageHost`'s own detach has ended it and changed its pages, so the page the call brought is refused as above;
  - in the destructor of the page shown, at a change that lands at once: the new page is the current one already (after
    `SetPage(nullptr)` there is none);
  - in a callback raised after the installation.

  A page whose class does not let the `PageHost`'s host reach it (a `PropagateHost` override that does not call its base) is
  refused before anything of the `PageHost`'s own page is touched; a `PageHost` that is on no host accepts it. An application's
  `PropagateHost` override may be called with the host its control is on already, or with `nullptr` for a control that is on
  none, also for a refused page that was never attached. It passes the call to its base each time: an override that returns
  early when the host is unchanged can leave children behind. `SetPage` reports no refusal: `GetPage()` tells which
  page is shown. A
  native window hidden or minimised in mid-flight, or whose presentation is turned off, lands the transition the same way
  at its unseen release (W10.1,
  [Rendering_Win32Host.md, "Video memory"](../Rendering/Rendering_Win32Host.md#video-memory)): no snapshot is held while it
  is unseen, and shown again it shows the page at rest. A transition that began while the window was shown is not told when the
  window becomes hidden only through an ancestor window: its ticks stop and its snapshots are held until the window paints
  again, or until a page change, which is then made while not shown: it lands at once and releases them. The frame painted
  again draws the transition at the time elapsed since it started (its end, after a long absence) and the tick after it lands
  the transition. A window that becomes occluded changes nothing: its ticks go on and land the transition in its normal time,
  and a page change animates from what is shown.
- **Reduced motion.** While `ThemePalette::reducedMotion` is on, `ThemePalette::reducedMotionForm` selects what a page change
  does (W5.14). `Remove`, the default: it lands at once, makes no snapshot and asks for no tick. `Reduce`: the two pages
  cross-fade in place on `curve.fade` (140 ms), with no offset or transform in any frame and no connected flight; the
  snapshot, its budget and every refusal are those above, and at most `ceil(0.14 * rate)` ticks pass time at `rate` Hz
  (the last one lands it).
  A `SetPage` during that cross-fade is a retarget as above: the composite of what is shown fades out in place and the new
  cross-fade runs its whole 140 ms. High Contrast changes none of this. When the theme turns in mid-transition, the next
  tick lands a slide under `Reduce` and any transition under `Remove`. A `SetPage` between a turn to `Reduce` and that
  tick lands first a slide that has been painted, or that interrupted a painted one, and cross-fades from its page at
  rest; when the interrupting slide had not painted its own page yet, that page is shown whole for the first time by this
  landing. The tick that lands a transition, by its motion's end or under the theme, asks for its repaint and for no tick
  of the `PageHost`'s own; only its pages' requests, or a page change made by the page that leaves, keep ticks coming.
  A slide that painted nothing is not landed: its incoming page is replaced without being shown, and the
  cross-fade starts from the page that was leaving. When reduced motion is turned off, a cross-fade in flight goes on in
  place, and a slide that interrupts it leaves its picture where it is.
- **Paint regions and input.** Everything a transition draws (both pages, the composite and the connected element, overlay
  content included) is clipped to the `PageHost`'s bounds, so while a transition runs the `PageHost`'s painted extent is
  its bounds, with no reach, and the damage of each transition frame is those bounds: a region frame, the controls beside
  the `PageHost` are not repainted. `SetPage` adds what the page at rest drew (its reach included) before the transition
  starts. The transition's end repaints the whole view once: the outgoing page leaves the host there, and a control
  leaving its host repaints the whole view (`Control::PropagateHost`, the tree-change rule of "Painted extent"). At rest
  the `PageHost` reaches as far as its page does, as a panel reaches as far as its children. A pointer inside a `PageHost`
  in transition reaches nothing: the `PageHost` itself is the hit result and ignores the input, so neither its pages nor
  what lies beneath it receive a click, a wheel turn or a hover. At `SetPage`, before anything is snapshotted, the
  outgoing page's input ends: a mouse capture or a touch or pen contact held by a control inside it is cancelled
  (`OnCaptureLost`) and no move, release or wheel turn reaches that control afterwards; keyboard focus inside it is
  cleared, so no key reaches it (a `ComboBox` closes its list when it loses the focus); the pans, flings and wheel springs
  of its scrollers stop where they are drawn (an overscroll lands inside the range) and ask for no further frame; and a
  tooltip shown or pending for one of its controls is resolved again at the next frame, which ends it. `SetPage` cannot
  refuse the change as taking a page out of a panel can: when a callback of that ending (a focus-lost handler that focuses
  its control again) puts the focus or the capture back inside the outgoing page, it is cleared or cancelled once more,
  with its notification again; what a callback restores after that is dropped silently at the next message, the outgoing
  page being no logical child by then. The library chooses no new focus: after `SetPage` nothing has it, and the
  application sets it into the incoming page. A focused source therefore shows no focus ring from the transition's first
  frame on (the frame at rest showed it). What stays until the next message or landing: a hovered control of the outgoing
  page keeps its hover until the next pointer move, which hits the `PageHost` (or the next frame, when a tooltip was shown
  or pending), and a list, menu or popup of the outgoing page that is not tied to the focus stays open until the next
  message or landing. Apart from these, only its pixels stay until landing. The
  transition lasts until its last motion lands: with a connected element, hit testing returns to the page when the flight
  lands (`spring.spatial` outlasts the 250 ms page curve), not when the page curve does, so a click never reaches the target
  while it is still drawn away from its laid-out place. UI Automation
  rectangles during the flight are the laid-out ones (the target's included): the transition moves pixels only.

### TabControl page change

A `TabControl` whose selected page changes (`SetSelectedIndex`, a click on a tab, the keyboard) cross-fades its content
rectangle (`GetContentRect()`, below the tab strip) on `curve.page` (250 ms, 16 frames at 60 Hz) through the motion core
(on `curve.fade`, 140 ms, under the `Reduce` form of reduced motion, below), with the `PageHost`'s snapshot mechanism ("Page transitions"): its one snapshot function, its budget and its mode. Only the
picture moves; it starts beside the chrome's `spring.spatial` start, after it.

- **State at once.** The selection, the selection callbacks, focus, the pages' hidden state, layout, hit testing and UI
  Automation change at the call, exactly as before: the page that leaves is hidden at once, is never painted live again and
  is not ticked; the page that arrives receives input at once.
- **The picture.** At the change, before the page that leaves is hidden, the `TabControl` renders what its content rectangle
  shows into one bitmap (`PageTransitionAccess::RenderSnapshot`, premultiplied BGRA at the frame's DPI, on a device context
  of its own, at the origin its last paint recorded) and holds it with the fade in its lazily held motion block. Each frame
  of the fade draws that picture at opacity `1 - p` and paints the page that arrives live at opacity `p` under a pooled
  layer (`PushLayer(parameters, nullptr)`), cut to the content rectangle; at `p = 1` the page is painted without a layer. The
  arriving page's overlay content (`PaintOverlay`) is drawn at full opacity during the fade. Each frame repaints the content
  rectangle alone (a declared ink rectangle, `AdvanceAnimatedInk`): the tab strip and the controls beside the
  `TabControl` are not repainted by the fade.
- **At once, with no picture.** The page changes as before, with one landing recorded and no tick asked by the page change
  (the selected tab's chrome is a movement of its own, which asks as any control's does), under the `Remove`
  form of reduced motion (the default form), before the control's first paint, with no host, on a hidden or disabled control,
  below a hidden ancestor, in an embedded view that is hidden or of no size, in a native window that is not visible (hidden,
  never shown, a minimised top-level window, or hidden through an ancestor window: hidden, minimised at the top level or in a
  redraw block) or whose presentation or redraw is turned off (a window that is only occluded is shown), for a control outside the view, when no page leaves or none arrives, when the content
  rectangle is empty, when the last paint's transform was not a translation, and when the picture does not fit the budget
  (`Detail::PageSnapshotBudget()`, 16 MiB; a 1280x720 content area is 3.4 MiB at 100%, 10.3 MiB at 175%) or cannot be made.
  A page that is hidden is never painted live.
- **Lands.** A fade lands at once, its picture and context released, on a structural change (a tab added, removed, hidden,
  retitled or reordered, the children cleared), on a size, flow direction or density change, when the control is disabled
  or hidden or leaves its host; on a DPI, device or theme change (High Contrast included), at the frame that paints it,
  which then paints the page at rest. At landing the picture and its device context are released, and the motion block
  goes at the next tick once the chrome rests too. A native window hidden or minimised in mid-fade, or whose presentation
  is turned off, lands the fade at its unseen release as a hidden control does (W10.1, as a `PageHost`'s): no picture is
  held while it is unseen, and shown again the page is at rest. A window hidden only through an ancestor sends the control
  no notification: the picture is held until the window paints again, and the first tick then lands the fade.
- **A change under a fade.** It starts from what is shown: the new picture is the composite of the interrupted fade's
  picture and its arriving page at the fade's progress, made at the change; the interrupted picture is released in the same
  call, so at most two pictures exist for that call and one otherwise.
- **Reduced motion.** `ThemePalette::reducedMotionForm` selects the form while `ThemePalette::reducedMotion` is on (W5.14).
  Under `Remove` the page changes at once, as said above. Under `Reduce` the cross-fade is kept, on `curve.fade` (140 ms),
  with the arriving page painted live as above; the selected tab's chrome, a movement, lands at once. When the theme turns
  in mid-fade, the next tick lands a `curve.page` fade under `Reduce` and any fade under `Remove`. A selection change
  between a turn to `Reduce` and that tick does not land the `curve.page` fade first: the picture is what that fade
  shows, and the `curve.fade` cross-fade starts from it.
- **High Contrast** fades as the `PageHost`'s transition does (its mode depends on reduced motion alone).
- **ClearType.** Text inside a layer is grayscale, so on a ClearType host the arriving page's text is grayscale during the
  fade and returns to ClearType at landing, as a `PageHost`'s incoming page does; the picture is grayscale too.

### Hairlines

A hairline (token `stroke-hairline`, performance and motion plan W5.13) is 1 DIP rounded to whole device pixels, at least
one: `max(1, round(scale))` device pixels, one at 100% and 125%, two at 150% and 175%. A hairline border lies inside the
rectangle snapped to device pixels (its outer edge), its stroke centred half its width inside, so across a straight edge
the border is exactly that many pixels of its colour with no partial pixel on either side; its corner radius shrinks by the
same half width. An opaque fill under an opaque border stops at the stroke's centre line; a translucent fill or border
fills the whole snapped rectangle, so a translucent border reads as one blend over the fill. A separator is the same width,
on the whole pixels nearest its centre. A border of N DIP (`ResolveBorder`; a hairline is N = 1) follows the
same rule with `max(1, round(N * scale))` pixels; a rectangle narrower or lower than two border widths is filled
with the border colour, so it never shows fill between two borders that overlap. The scale is the painted
surface's device pixels per DIP (the embedded host's paint DPI, which may be fractional, or the window's DPI),
the same scale the translation snap uses.

On whole device pixels: every control outline and separator through the shared helpers (`HairlineWidthDip`,
`ResolveBorder`, `ResolveHairlineBorder`, `HairlineEdgeCenterDip`, `HairlineCenterDip`, through
`DrawRoundedRect`), including the `Button` chrome border and split divider, the `Slider` tick marks, the menu
slider thumb border, the `TabControl` bounds and content fills and header clip, the overlay material's outer
border, inner border and top rim, the shared transient surface's border, inner rim and fills, and a shape whose
border has its fill's colour, which is drawn as its snapped rectangle alone (so it is exactly its stated size).
Exempt, drawn at their own widths and positions: focus rings, glyph strokes (check marks, chevrons, icons),
carets, text underlines, hatch and chart lines, and rich text and diagram content.

### Layout transitions

When a layout change moves the items a control shows, one library-internal recorder (`LayoutTransitionRecorder`,
`src/Controls/DxUi.LayoutTransition.h`, plan item `W5.5`) glides them from where they were drawn to where the new layout
puts them. The control lays out once, at the change, and paints each frame from its final layout and the recorder's
offsets, so nothing asks for layout during the glide. Two forms share it:

- **Items.** The adopter records `{stable id, layout rectangle}` for the items it shows before the change and after it.
  Each moved item gets its own `spring.spatial` translation, an item that appears fades (`curve.fade`) and grows from
  0.92, and an item that leaves is reported as a ghost that fades out where it was drawn; an optional stagger delays items
  that start from rest. Its buffers hold the items shown, never the model's, and are reused: a change of the same size
  allocates nothing and no frame allocates.
- **Bands.** An adopter whose items from an index on all moved by one known amount says so as one rule instead of one
  entry per item: an insertion or removal of items with a known extent. Every item from the band's first index on is
  offset by one `spring.spatial` motion, so an item outside the viewport before glides in with it and none pops; an
  insertion's items are revealed, a removal's can be drawn from one picture, whose fade starts at 1 (the picture holds
  the items as they were drawn, fades included) and follows the band's offset from where it started. A shift moves every
  item by a signed amount (a scroll a change made, as the `Tree`'s clamp at a collapse): it is the one shift band, given
  with the insertion or removal that made it in the same change (or alone), merged with an earlier shift and drawn from
  the side of its merged start; it keeps the removal's picture. At most four bands of items and the shift band are held,
  inline.

A change mid-glide starts every motion from the item's current place and velocity: nothing jumps, no fade steps and the
speed is continuous, with one exception: a fifth band of items, when four are held, puts the earlier band nearest its rest at its
layout at once (a jump of the distance it still had to go, the smallest of the four; never a band the change makes). So
after every change each item is drawn at the place and with the velocity it had just before, and every fade (a revealed
item's, the picture's) goes on from the value it had or starts at the value its pixels had. Two bands merge into one
whose motion is their sum only when they move the same shown items: the earlier band's key and first index, both moved
through the change, are the change's key and at or past its index (a removal: that index; an insertion: the items in
between are the inserted ones, never drawn), as when a toggle reverses its own folder's toggle or a collapse removes the
rows of inner bands. Any other earlier band, such as one whose revealed range ends where the change inserts or removes
items (a folder's last child toggled while the folder is still revealed, two appends in a row), stays a band of its own,
so offsets and fades compose. Each band reports the offset it started from, and an adopter that draws no overshoot draws
every band on the side of that start: a reveal merged with a collapse of more items starts below its place and goes
there from below, its items fading from the picture's fade. A band past its first
arrival lands at a change, and while other bands still move, so a later change never adds an overshoot that an adopter
drawing no overshoot (the `Tree`) did not show; a band alone keeps its spring to its settle instant. An adopter may give the
distance from rest at which a band lands (the `Tree` gives half a device pixel, below which no frame can show a move):
at 100 % a 280 DIP band then lands after 572 ms instead of 1,194 ms with the token's 0.001 DIP, and a 5,600 DIP band
after 884 ms instead of 1,334 ms.
Under the `Remove` form of reduced motion every change lands at once and asks for no frame. Under the `Reduce` form
(`ThemePalette::reducedMotionForm`) what moves in space lands and the fade of an item that appears plays: every item is at
its layout from the change on and every band lands; an item that appears fades in at its final place and size, with no
growth; an item that leaves is gone at once, with no ghost, because the items that take its place are there already and an
adopter draws ghosts beneath them. Frames are asked until the last fade lands, then none. A stagger is a delay, not a
movement: it holds a fade back under `Reduce` too, and an item whose move landed keeps its step in the order. When the theme
turns to `Reduce` in mid-motion, the next tick lands the translations, the bands, the ghosts and the scale; a change
of items before that tick lands the translations, the ghosts and the scale and leaves the bands, and a change of
bands lands the bands alone. The fades in flight go on from their opacity; a turn to `Remove` lands those too; a turn
from `Reduce` to full motion or from `Remove` to `Reduce` changes nothing in flight and starts nothing, and a fade
begun at the item's size ends at it. After a turn from `Reduce` back to full motion, for as long as each new change
comes before the last of these fades has ended (140 ms each), the items added go on fading in with no growth and the
items removed fade out with no shrinking; the first change after that grows and shrinks its items again.
The `Tree`'s expand and collapse use the band
form ([below](#tree-expansion-and-collapse-motion)); the `StackPanel` uses the items form through the panels' shared
glide below; the `TabControl` glides the tabs a reorder drag passes (its tab reorder paragraph above); the `Grid`
glides its rows after a data change with a record of its own ("Grid rows" below), and the `Tree` its rows after a
reorder drop ("Tree reorder drop" below).

**Panels.** A panel glides its children through one block it shares with every panel (`DxUi.PanelLayoutGlide.h`): the
recorder, one entry per shown child (its address, its lifetime token and a stable id) and the last pass's bounds, pixel
scale, density and flow direction. The block lives in the panel's lazily allocated side state, so a panel that never
glides pays nothing, not one byte in `Control`, `Panel` or the three panels below. The `StackPanel`, the `FlexPanel` (also from
one line to the next when it wraps) and the `FormPanel` (its fields; with columns, the fields of the later rows) opt in with
`SetLayoutTransitionEnabled(true)` (off by default; off draws the same pixels, allocates nothing and asks no frame). Their
`ApplyLayout` brackets the pass (a pass that fails or stops before it set any bounds starts no glide; one that stops after
some bounds were set lands): before it, each shown child is recorded at the rectangle it is drawn at (relative to the
panel's origin, so a panel moved with its parent does not glide its children); after it, at its new layout. A child is
matched by address and lifetime token, so a new child built at a destroyed child's address appears and never glides
from the other's place. Moved children glide, a child added fades in and grows from 0.92, a child removed fades out
where it was drawn (below), a child hidden is gone at once, and nothing staggers. The glide is drawn only: bounds, hit testing, focus, keyboard navigation
and UI Automation follow the final layout from the change on. Each glide frame composes the child's render effects with
its glide sample (its own translation and opacity are kept, the opacity applied once); a translation is snapped to whole
device pixels, so a child that only translates is drawn as its unmoved pixels. The panel's painted extent holds its
children's drawn places, and each frame repaints the moving children's drawn places before and after it, never more; a
child drawn away from its bounds is repainted there when only that place is invalid. The glide lands, every child at
its layout at once, once no child is drawn away from its layout by a device pixel nor moves half a pixel in a frame.
Under `Reduce` a child added fades in at its final place and size, the others are at their places in the frame of the
change, and a child removed is gone in that frame: no picture of it is made, since the pictures are drawn below the
children, so the ones that take its place would cover its fade. When the theme turns to `Reduce` in mid-glide, every
frame painted from then on draws each child at its layout and size, with its fade alone, and no removed child's
picture, whether or not a tick came before it, and the panel's painted extent follows; the next tick or pass lands
the recorder and releases the pictures.
Nothing glides at the first layout, when the panel's own size, the DPI, the flow direction or the density changed since
the last pass, under `Remove`, while the panel is hidden, or outside a host; a glide in flight lands at a
layout change that does not animate, when the panel is hidden, leaves or changes its host, at a DPI change, when its own
size changes, under `Remove` and when the setter turns it off (which also frees the block). A landing adds the
drawn places to the repaint and asks for no frame, since its cause asks for one after it; only the setter, whose change
repaints nothing, asks for the frame, last. So an application that destroys the panel inside the glide's own request (an
embedded host's `requestPreparation`), at a landing or at the pass that starts a glide, leaves nothing of it in use.
A `FlexPanel` whose ancestor is hidden asks for its layout, gliding or not, before anything lands, and does nothing more when the
application destroyed it in that request. A child that a
compositor layer draws is drawn by its layer at its layout. The block holds a fixed part and two entry buffers of 40
bytes per child, and the recorder its items' buffers: 1,752 bytes for 3 children, 4,552 for 10 and 40,456 for 100. A
change of the same size allocates nothing and no frame allocates. A panel adopts it by calling `BeginLayoutGlide` before its pass and `CommitLayoutGlide` after it.

A child taken out of a gliding panel (`TakeChild`) fades out as a short-lived picture. The picture is rendered in the
removal call, from the child, which is still the panel's and attached there: as it is drawn on screen then (its glide
sample and render effects included), covering its painted extent, through the page snapshot mechanism
([Page transitions](#page-transitions)) on the block's own device context, made from the device of the host's context (which a
host holds outside a frame too), under the translation of the panel's last paint. After the call the panel holds no
pointer to the child and never calls it: the owner may destroy it at once. The next layout pass records the picture as
the recorder's ghost of a new id (never the child's), so it fades on `curve.fade` and shrinks toward 0.92 about its
centre at its drawn place, drawn below the children while the siblings glide; it takes no input, no focus and is not
in UI Automation (the tree of controls is final at the removal). A change during the fade follows the recorder: the
fades of the earlier pictures go on, a second removal adds its own picture at full strength where that child was
drawn, and the siblings continue from their drawn places and velocities. The picture is made after the removal has taken
the focus out of the child and before its last focus and capture checks: the child's `Paint` is application code, and a
child whose paint puts the focus or a capture back into its subtree stays in its panel (`TakeChild` returns nothing).
A pass that still shows the child (its removal was refused after the picture was made) drops the picture. No picture is
made, and the child disappears at once as before, when the transition is off, under reduced motion, before the panel's
first glide pass or its first paint, while it is hidden or in no host, for a child the last pass did not show, for a
child whose painted extent is not bounded (an undeclared control or an unbounded reach,
[Painted extent](#painted-extent): a control of a class outside the library fades only if that class calls
`DeclarePaintOverhang`, and the removal does not call the `Paint` of one that does not), when the panel's last paint was
not under a translation, or when the picture would take the panel's pictures past the page snapshot budget (16 MiB of pixel bytes
per panel, `kPageSnapshotBudgetBytes`; a picture's bytes are its device pixels times 4). A pass made for another size,
DPI, flow direction or density drops the pictures (the change lands). A picture is released when its fade ends, when
the glide lands for any cause above (hidden, another host, a DPI change, its own size, reduced motion, the setter
turned off) and at the next frame after the host's device changes, or at a removal before it: a picture of one device
is never held beside one of another. The context goes with the last picture. A removal
allocates the picture's bitmap, the context when none is held, and the picture list's growth past its capacity;
no frame of the fade allocates and no frame is asked after it. `ClearChildren` is not a removal of this kind: its
children go at once.

**Grid rows.** A `Grid` glides its rows in view after a data change (`NotifyDataChanged`: a sort, an insert, a removal)
when `Grid::SetLayoutTransitionEnabled(true)` (off by default, the same words as the panels'). It does not use the recorder:
its rows appear and leave at once, and its "after" is known only to the paint that draws it. The record of "before" is the
last whole paint's, never the model's (at `NotifyDataChanged` the model has already changed): every whole paint with the
transition on records the Ready rows it draws, each by its stable id (`GetStableRowId`, which the paint asks anyway) with
its top at rest (its place without a glide offset), at most 128 rows (more rows in view: no record, the next
change is drawn at once), with the geometry it was drawn under (the bounds, the scroll offsets, the row, group header and
header heights, the pixel scale, the density, the flow direction, the model assignment, the columns' widths and order,
and the group headers in view). The first whole paint after the change looks each Ready row it draws up in that record: a
row was drawn at its recorded top plus the offset the glide in flight (if any) draws it at, which that paint reads before
the glide lands. A row drawn elsewhere than its new place starts there, and every such row moves to its place on one
`spring.spatial` progress from 0 to 1 (the panels' token), its offset its start times one minus the progress, on whole
device pixels. A row that was not in view
appears at its place, a row that leaves the view disappears (no picture, no search of the model for it), and a row that
is not Ready takes its place, at once; with the default ids (the row indices) nothing moves. Only the picture moves: the
hit test, the hover, the selection, the focus, the keyboard, the scroll offset and UI Automation use the rows at rest from
the change on. A hover fill or a selection look in flight is drawn on its row and moves with it; the spinners and marquees
of busy cells go on. A second change under a glide, or after it landed, starts every row from where it is drawn, also
when the glide's frames repainted the body alone (a `Grid` whose body is less than half of its view) and no whole paint
recorded since. Each glide frame repaints the body (the rows' area), never the header, and asks the model for every row
in view again (its cells, its id and its style), as a whole paint of the body does; a glide frame allocates nothing. Where
the body covers more than half of the view, the host repaints the whole view at each glide frame, as for any region that
large. Nothing
glides, the change being drawn at once, under reduced motion, before the first paint, while the `Grid` is hidden,
disabled, out of view or in no host, after a new model, or when the geometry the record was drawn under changed (a scroll
by the user or the application, a resize, a DPI, density, flow direction, row or header height or column change, a group
toggled or laid out); each of these lands a glide in flight, as do turning the transition off and a host that resets its
interaction state while the `Grid` holds the pointer or the hover. An application may retire the `Grid` inside the
embedded host's `requestPreparation`, which a repaint request can call at once. So a landing that a direct call causes
(hiding, disabling, a new model, a data change drawn at once, a group toggle, the host's reset) asks for no repaint
itself: that call repaints the whole `Grid` after it (a hidden `Grid` only frees its block). A glide frame and the turning
off repaint the body last, and what called them checks the `Grid`'s lifetime before it goes on. High Contrast glides (a
move is not a colour), as the panels do. A
`Grid` with the transition on holds one block of 6,400 bytes from its first whole paint (the record, the paint's next
record and the rows that glide, 128 each), freed when the transition is turned off or the `Grid` is hidden;
a `Grid` with it off holds an empty pointer, and `sizeof(Grid)` grew by that pointer's 8 bytes (the flag fills padding).
An exact `Grid` declares its glide frames to UI Automation (they move pictures only); a class derived from `Grid` does
not, by design, since its own paint may draw what UI Automation reads: while a UI Automation client listens, each of its
glide frames makes an undeclared invalidation and may be followed by a whole publication.

**Tree reorder drop.** A `Tree` glides its rows in view after the data change that answers a drop of its own reorder drag
([Tree row drag](#tree-row-drag)), always (no setter, as its expand and collapse) and for that change only; any other
change is drawn at once, as before. The `Grid` rows' rule applies, with its own record: every whole paint of a reorder
drag records the Ready rows it draws, each by its item id with its top at rest and whether it belongs to the
dragged row's subtree, at most 128 rows (more rows in view: no record, the drop is drawn at once), with the geometry it
was drawn under (the bounds, the scroll offset, the row height, the pixel scale, the density, the flow direction and the
model binding). The record is read from those paints and never from the model: a drop asks the model nothing more than
before. A record serves its own drag alone: a drag released before any paint of it has none, and its drop is drawn at
once. The drop adds to each recorded row the offset a glide in flight draws it at, then marks the record just before
`OnTreeReorder`. The change that glides is the one published inside the delegate's call, before the `Tree`'s next paint:
the first `NotifyDataChanged` there takes the mark when the scroll offset is still the one the drag drew under, and
further notifications before the next whole paint join it (a delegate that publishes its move in two steps glides as one
that publishes once). The release asks a repaint of the `Tree`; that paint drops a mark no change took, so a move
published after it is drawn at once. The first whole paint after the change starts the glide: each Ready row in view that
the record holds at another place starts there and moves to its place on one `spring.spatial` progress, on whole device
pixels. The rows between the drop's ends shift by the dragged rows' height, the dragged row's visible children travel
with it, and the dragged rows are drawn last, above the rows they cross, on the tree's background. A row that was not in
view appears at its place, a row that leaves the view (a drop `Inside` a collapsed target hides its row) disappears, and a
row that is not Ready takes its place, at once. Only the picture moves, and it is drawn live (no picture is made): the hit
test, the hover, the selection, the focus, the keyboard, the scroll offset and UI Automation use the rows at rest from the
change on; a hover fill or a selection look in flight moves with its row, and the chevrons and spinners go on. A second
drop under a glide starts every row from where it is drawn. Each glide frame repaints the rows' area (the content
rectangle, never the frame or the scroll bar) and reads every row in view from the model, as a whole paint does; no glide
frame allocates. Each glide frame's repaint, and each landing's, is declared to UI Automation (it changes nothing a client
reads, so it makes no undeclared invalidation and no whole publication) and is made last, after the glide's state has
changed and with nothing of the `Tree` read after it; a repaint request can run the application's code, which may retire
the `Tree`. The tick checks the `Tree`'s lifetime after a frame or a landing in it. Outside a tick, a landing repaints
the rows' area only at an expand or a collapse, which checks the `Tree`'s lifetime after it; a landing when the `Tree` is
disabled, at a new model, at a data change or when the host resets its interaction state repaints nothing of its own,
since the whole `Tree` repaints after it under the caller's lifetime check, and a hidden `Tree` or one that leaves its
host forgets its glide with no repaint. Nothing glides under reduced motion, while the `Tree` is hidden, disabled, out
of view or not painted, or when the geometry changed between the drag's paint and the change; a glide in flight lands at
once at those causes, at a new model, a size, DPI, density, row height or flow direction change, a scroll by the user or
the application, any other data change, an expand or a collapse (the reorder glide lands, then the expansion glides as before), a host that resets
its interaction state (with no model call) and when the `Tree` leaves its host. High Contrast glides. The block (the
record and the rows that glide, 128 each) is 4,288 bytes, allocated by the drag's first whole paint and released when
the glide lands, when the drag ends without a drop that a change answered, or at the landings above: a `Tree` at rest
holds an empty pointer, and `sizeof(Tree)` grew by its 8 bytes.

## Painted extent

A host repaints and culls each control by its painted extent: its bounds plus its reach, `Control::GetPaintOverhang`, the
farthest its `Paint` draws outside its bounds in DIPs, on each side, in any state it can reach with its current content and
configuration (focus ring, elevation, glow, the sampling reach of a shadow or blur). The reach is not reported state by
state: one value covers every state, so a hover, press or focus change needs no memory of what was painted before. The
default is the reach of the library class a control derives from (zero for a direct `Control` subclass). A library
control declares at least 3 DIP, the outer edge of `PaintFocusRing`'s 2 DIP ring 2 DIP outside the control, and more where
it draws farther: a `Button` of variant `Selector` draws its focus ring at its 6 DIP corner radius, whose offset and stroke
scale by 6/4, and declares 4.5 DIP (changing the variant adds the old extent first); a `TabControl` draws the ring of its
selected tab, which can lie far outside the control (one long title, more tabs than fit), clipped to the control's bounds
plus 3 DIP snapped outward to whole device pixels, so a ring inside that keeps every pixel; a `PageIndicator` with more pages than its width holds draws its row of dots centred on the bounds, past
both ends, and declares that row (with the selected dot's focus ring); a `Slider` draws its hovered thumb (20 DIP) and its
tick marks (9 DIP from the track's centre line) centred across the track whatever its cross size, and declares what passes
a short slider's edges; a `ColorPicker` keeps the sizes of its field, hue strip and swatches in a smaller box and declares
them, with their captions, in both flow directions (in a box smaller than its parts the text of its R, G, B and hex rows
also overflows their boxes, which ink-escape detection catches, so each change of such a picker repaints the whole view:
a known cost, measured in the `W4.10` receipt). When such a reach changes with a property (the page count, the
orientation, the labels) the control adds its painted extent to the region before the change. The reach is unbounded
while a `ComboBox` popup is open (an infinite side): the popup's shadow and backdrop lie outside any fixed reach, so every
invalidation of such a control, and the popup's close, repaint the whole view. So is a `TooltipLayer` placed in a control tree while it
has text, since its tooltip is drawn at its origin anywhere in the view; every one of its methods that changes what it draws
(`SetTooltip`, `SetTooltipDelayed`, `Clear`, `Inspect`, an inspection's scroll, a shown tooltip's hide) invalidates the tooltip it
showed before the change and the one it shows after it, and a call that changes nothing it draws asks for no frame. A
`PageHost` page transition draws inside the `PageHost`'s bounds alone: its reach is zero while it runs ("Page
transitions", "Paint regions and input"). A control whose value changes invalidates while the
larger value is returned. A transform or opacity a control applies to what it paints belongs to its reach as the box of
its transformed extent; a control that cannot bound it (an animated transform, a translated or faded subtree) returns an
unbounded reach while it lasts and invalidates when it ends, as `PageHost` does. Text whose ink the host draws outside the
control's bounds plus reach (a label whose wrapped lines overflow a short box, a glyph's overhang) is detected as it is
drawn: the control's extent is unbounded from then on, until a paint draws it within, and a preparation that painted a
region repaints the whole view in the same preparation. Text the host draws without a retained layout (a string the host's
text layout table cannot hold, beyond its bound of 2,048) has unknown ink and counts as escaping, so on a screen of more
distinct strings than that its controls are repainted with the whole view and not culled. The library classes that draw all
their text under a clip inside their bounds (`Tree`, `Grid`, `TextField`, `ComboBox`, `RichTextEditor`, `TabControl`) are not
checked.

### Controls smaller than what they draw

A library control laid out smaller than what it draws is promised nothing: its parts keep their fixed sizes (a
`Toggle`'s track, a `Checkbox`'s box, a `RadioButton`'s ring), so it may paint outside its bounds plus reach, over its
neighbours. Where only shapes are outside, a region frame does not repaint the part outside when the control changes,
moves or goes. Where its text is outside too, its ink escapes: every change of the control repaints the whole view, its
shapes included, which is slow; so does a change of a control below a class that declares no extent. The layout gives a
control its size or hides it. A `Slider`, a `PageIndicator` and a `ColorPicker` paint over their neighbours in a small
box too, but declare it as their reach (above), so it is repainted.

A Debug build of the library (`_DEBUG`) tells the developer. When a control whose extent is declared and bounded draws
a shape beyond the device pixels its bounds plus reach touch, the end of its paint makes one message: the control's
class, name and place in the tree, its bounds, the reach, the box it drew and how far that passes each side, whether
its text escaped too, what it means (which of the two cases above it is) and the size to give it. The message goes to
`Diagnostics::sink` at level `warning` and to the debugger's output. It comes once: again only when the control has
painted inside its bounds after they changed, or when it joins another host. A control outside only while hovered is
reported at the first hover and not at the next ones. The host's state is back as it is between two controls when the
sink is called, and the host reads nothing of the control after it.

The host also marks the control in its window or view while it stays outside: a 2 DIP outline around its bounds and
what it drew, at least 12 by 12 DIP, and one line of text under it (above it at the view's bottom) with its class, then
its bounds and what it drew as the last message gave them; a view narrower than the line cuts its end. The marks are
black on magenta in every theme (6.7 to 1), at most 16 for a host, and are drawn last in the frame, over the overlays
and the tooltip. They are no control: nothing hits, focuses, lays out, animates or publishes them, and nothing waits
for them. A mark goes when the control paints inside its bounds, is hidden or leaves the host, and follows its render
effects and the scrolls above it. A control that a panel's layout transition glides to a new place has its mark at the
final place from the start of the glide. Below a `PageHost` in transition no control is marked, on either page; the
marks are back at the landing. A mark's place never comes from a paint on another context than the frame's (a page's
picture, a compositor layer). A control that is not seen takes none of the 16 places, and a place that frees goes to a
control outside that had none. The host keeps at most 32 entries, those of controls inside their bounds again included,
so a control outside at each hover allocates nothing from the second one on; a full list drops an entry that is not
shown first. A frame in which the set of marks or the place of one changes is painted and presented whole; an unchanged
mark is repainted by region frames like anything else and costs no whole frame. `Diagnostics::paintBoundsMark` (on by
default) is read at the start of each host's frame and turns the marks off, not the messages. Each module that links
the library, an executable or a DLL, has its own switch, which its hosts read. A Release build has the switch and none
of the rest.

Limits of the mark: content on a compositor layer is drawn above it; it stays when a parent of a class that declares no
extent stops painting its child without hiding it, since nothing paints the control again.

The message does not see every case. It sees the shapes the library draws through its shared fill and stroke helpers: at 0, 3
and 7 DIP it reports every `Toggle`, `Checkbox` and `RadioButton`. It does not see what a class that clips its text draws
(`Tree`, `ComboBox`, `TabControl` and the others above: they have no limit to compare with), a control inside another that keeps
bounds of its own (`TagPicker`), a shape drawn on the device context directly (a `Splitter`'s handle), text alone (a `MenuBar`'s
items), an undeclared class, an application's subclass of a library control included unless it declares its extent, or what a
class declared as its reach.

A host trusts the extent only of a declared control: a library class exactly (the same 35 classes as the hit test,
`Control::IsHitTestReported`), or a class outside the library whose own constructor calls `DeclarePaintOverhang`. The
declaration covers exactly that class: a subclass of `Button` that does not declare is undeclared even though it inherits
`Button`'s reach, because its `Paint` may draw more. Declaring promises that the class's `Paint`, apart from the children
it paints through `Panel::Paint`, draws only within its bounds plus `GetPaintOverhang`, applies no transform to those
children, and changes its pixels only through its own invalidation (`Assign`, `Invalidate`, `RequestInvalidate`,
`InvalidateMeasure`), and draws those children into the frame's own target. Its `Paint` therefore reads no state of another
control (a child's hover, focus, press, value or text) that changes without invalidating it; a host-level change (focus,
focus visibility, the default button) repaints the whole view, and the library's one reader of a child's hover, `TagPicker`
(its field's frame follows its inner `ComboBox`'s hover, which it takes up at the paint this gives it), is added to the region
with every hover change below it. A declared class that draws a shadow or blur, `PaintTransientSurface` included, adds the effect's
sampling reach (its offset plus three standard deviations) to its overhang. Any invalidation of an undeclared control, or of
a control below one, repaints the whole view; an undeclared control is never culled, and nothing below it is culled
either (the paint clip is unbounded while its `Paint` runs, and while its `PaintOverlay` runs), because its `Paint` or
`PaintOverlay` may draw its children into a command list,
an effect input or another target, or at a place the world transform does not say. So an application control written
before the declaration existed paints exactly as before, a library panel below it included. A class that draws its
children anywhere but the frame's target must not declare: a subclass of a library panel that redirects them is
undeclared by default and stays correct, and declaring it would let its children be culled against a clip that does not
apply to them. The library itself draws child controls only into the frame's target (a `PageHost` transition draws its
pages through a layer and a translation on that target, which culling maps through the world transform), except a
`PageHost`'s transition snapshots, which it renders on a context of its own with the paint clip unbounded, so nothing is
culled in them ("Page transitions", above). A `PageHost`
paints and overlays its pages under the same rules as a panel's children: nothing below an undeclared page is culled.

Overlay content is what a control draws in the overlay pass (`PaintOverlay`): the children of a `PopupLayer` and an open
`ComboBox` popup. The overlay pass runs after the paint pass over the whole tree, under the same transforms (a
`ScrollPanel` translates it by its offset) but under no viewport clip, so overlay content is wherever its bounds and the
offsets above it put it. It follows the paint pass's rules: a `PopupLayer` culls its children against the paint clip as a
panel does, nothing is culled below an undeclared control in either pass, and overlay content belongs to the painted
extent of every ancestor.

A panel's painted extent also covers its visible descendants. A `ScrollPanel`'s `Paint` clips its viewport content to its
viewport inside its own bounds, so its extent covers its own bounds and reach and, of its children, only those that hold
overlay content, moved by its scroll offset (a child that holds a `PopupLayer` counts whole); a change of the offset adds
that overlay content at the old and the new offset to the region. A panel's extent is unbounded when any descendant is
undeclared or unbounded (an open `ComboBox` popup). A `Panel` (and so a `CardPanel`, `StackPanel`, `FlexPanel`, `FormPanel`
and every other library panel) does not paint a visible child whose extent, mapped through the transform it is drawn with,
misses the paint clip, and a `ScrollPanel` pushes no clip of its viewport when the paint clip is whole device pixels and
every one of them lies inside the viewport. After an outer viewport has narrowed the clip to a fractional edge, the inner
clip is pushed: its edge pixels are partly covered, and an inner antialiased clip covers them less again. Painting the
children that remain under the clip reproduces exactly what painting all of them with no culling would. The device pixels
are those of the scale the frame paints at: an embedded view's own DPI, fractional ones included (`Prepare` accepts any
from 48 to 768). What these extents and the paint region do on each host is
[Core_PerformanceAndResources.md](../Core/Core_PerformanceAndResources.md), "Paint region".

## Opt-in intrinsic measurement and flow

`Control::Measure(MeasureContext, LayoutConstraints, DesiredSize&)` is an additive, non-pure extension point.
Legacy custom controls return `E_NOTIMPL`; `Panel`, `StackPanel` and manually arranged controls keep their existing
layout contract. A layout owner supplies an explicit size for unsupported children. The previous arranged bounds
never act as an implicit preferred size. Constraints use finite nonnegative minima and optional finite maxima;
an absent maximum axis is unbounded. Negative, nonfinite or contradictory constraints fail without changing
the caller's desired-size output. Desired size contains an optional baseline and an explicit overflow flag.
Minimum and intrinsic extents remain authoritative when the available parent extent is too small; a container
reports overflow instead of silently shrinking an interactive target or truncating measured content.

Label, Button, Toggle, Checkbox, TextField, ComboBox and NumericStepper measure with the current host's
DirectWrite font roles, flow direction and density. Wrapping requires an explicit opt-in and finite width, and
wrapped text measures without the space that ends each wrapped line, which hangs past that width; single-line
measurement preserves its natural text extent, trailing space included. Toggle reserves the larger of its two localized
state labels. Single-line editors measure stable font/chrome requirements and use the owning layout's minimum
or explicit preferred width; typing, selecting an item or nudging a value does not resize the editor. A masked
multiline field measures its displayed mask. Shaping is bounded to 65,536 UTF-16 units per measured text value and
per container pass across cache misses and nested measures. `MeasureContext::remainingTextUnits` optionally borrows
an existing pass budget; nested containers preserve it and cached results consume no units. Excess input fails
before text-layout allocation. No character-count width approximation is a measurement fallback.

#### Measure cache

Status: implemented (performance and motion plan item W6.2, 14 November 2026).

`Control::Measure` keeps every control's results in one cache shared by every parent; no container keeps a second
copy. The cache holds one context: the control's measure revision, the measuring host, that host's typography revision,
its DPI and the control's resolved flow direction and density. A change of any of them empties it. Within that context
results are kept most recently used first, each keyed by the exact constraints (minimum and maximum of each axis; an
absent maximum is its own value): two for a control whose size does not depend on the maximum (below), whose keys differ
only by minimum, and four for any other. A container asks a child once while it is measured and once while it is arranged,
so a width that returns to its previous value (a resize dragged back) asks a container four keys; the W0.1 probe ledger on
`FX10` and `FX12` form-layout shows no repeated key measured twice with these counts (receipt
`Measurements/PerformanceAndMotion_2026-11-13/W6.2`). The cache is 96 or 160 bytes. A hit returns the stored result
without calling `MeasureOverride` and consumes no shaping budget; it returns `S_OK`. `E_NOTIMPL` is cached like a result;
other failures, refused input and a measurement that a callback superseded are never stored. The cache lives out of
line: a control that is never measured pays one pointer, and its storage is allocated by the first successful
measurement. It is released when the control moves to another host (or none), when a `FlexPanel` that contains it is
hidden (showing the panel measures its children once more) and by the retained-cache drop of the incremental oracle.

The contract for every control, the library's and a consumer's: a `MeasureOverride` reads only the constraints, the
host's typography, DPI and the control's flow direction and density through the context, and inputs whose every change
calls `InvalidateMeasure` (which also advances every ancestor's revision, so a parent's cached result never outlives a
child's change; a property assignment's invalidation reaches the ancestors at the next measurement or preparation, see
[layout invalidation scopes](#layout-invalidation-scopes)). A control that changes its measured size without `InvalidateMeasure` was already measured stale by
`FlexPanel` and `FormField`, which cached by the child's revision; it is now measured stale by every parent. Debug builds
can verify the rule: while `Detail::SetMeasureCacheVerificationForTest` is on (off by default, on in the library's layout
tests), every hit re-runs `MeasureOverride` and counts a different answer in `layout.measureCacheVerifyMismatches`.

A type may declare `MeasureDependsOnMaximum() == false` (default `true`) when its size does not depend on the maximum
constraints, only its overflow flag does. Its result is then reused across maxima with the overflow flag recomputed from
the stored size, which is exact for a measurement whose size only grows after the maximum is compared. Declared by
`Label`, `Button`, `Checkbox` and `TextField` while they do not wrap, and by `Toggle`, `RadioButton` and `ComboBox`.
`NumericStepper` (its field's maximum is derived by subtraction, so overflow is not a comparison of its own size),
`FlexPanel` (lines grow to the maximum), `FormField` (its width is at least the maximum) and `FormPanel` keep the
default. Each declaring type matches an uncached measurement across a 1/64 DIP sweep of the maximum around its natural
width, maxima of zero and infinity and both flow directions (`TestMeasureCacheWidthSweepEqualsUncachedMeasure`).

`FlexPanel` owns bounded, reusable arrangement records (options and the current pass's sizes) for at most 1,024 live child
controls (a slot `TakeChild` emptied does not count). It supports horizontal or vertical order, explicit wrapping, padding, gaps, child minimum/maximum
constraints, cross-axis alignment and positive growth. A child maximum caps growth; remaining growth is
redistributed among eligible siblings. Hidden children occupy no flow space. RTL mirrors physical rectangles
while preserving logical ownership and focus/accessibility order. Children's measurements come from their own
[measure cache](#measure-cache), keyed by the child's measurement revision, constraints, host typography revision, DPI,
flow and density. Content, font, wrapping, chrome, availability, ownership and inherited settings invalidate the
relevant results. Color, checked state, hover and position-only changes reuse shape results. Containers retain no DirectWrite layout
per leaf, and hidden containers retire their children's measurements for one fresh preparation when shown again. Showing a
control asks the host for that preparation even when no layout owner sits on its own ancestor chain, so an owner
below a plain container that was hidden (an unselected tab page) is laid out when the container is shown.

#### Layout invalidation scopes

Status: implemented (performance and motion plan item W6.3, 26 November 2026).

A host preparation pass (the pending-layout traversal of native painting and embedded `Prepare`) enters only the controls
that hold preparation work or have it below them: a pending intrinsic layout, a `PageHost`'s page bounds, pending content
or visual preparation. Every request for such work marks the control and its ancestors; the pass keeps a control's mark
while work remains below it (a hidden control's, an unfinished preparation's, one requested during the pass) and drops it
otherwise. A control whose content preparation failed keeps its mark until a preparation succeeds: every pass visits it, as
every pass did before the walk was pruned, so a gesture captured on or under it is still cancelled while its content is not
ready. A resource or typography change that prepares every control enters every control. A container's logical
children are its children (their parent is that container), as UI Automation paths already require. A `PageHost` is
told apart by its painted-extent kind, not by a type test per control.

A property assignment that affects layout (`Affects::Layout`, every library setter of measured content) advances the
control's own measure revision and requests its own layout at once; its ancestors are resolved before the next
preparation pass and before any measurement or measure revision is read, so a measurement made right after the
assignment, in the same call stack, answers the new size as before. A measure revision read (`GetMeasureRevision`) resolves
only the entries at or below its control, without a check (the eager propagation), so a read runs no application code. An
assignment made during a preparation pass (from a content preparation, a size or layout callback, a `MeasureOverride`) is
resolved by the next measurement of that pass, before the walk enters its next child, or when the walk ends. A branch the walk
has not reached yet is then laid out in the same pass; one it has left is laid out by another turn, under the rule of the
preparation pass that a measure invalidation raised during a pass is never lost
([intrinsic measurement](#opt-in-intrinsic-measurement-and-flow)), the
same rule as with layout scopes off; a hidden branch needs no layout. So the scoped pass takes as many turns as the eager pass,
and fewer where a check cuts the propagation off (a `MeasureOverride` assignment that holds its size). An assignment made after
the pass, from a paint or between passes (an animation tick, a UI Automation call), asks for the next preparation as any
assignment does.

The walk and the resolution run application code (an owner's layout, a content or visual preparation, a size callback, a
`MeasureOverride` a cutoff check runs), which may remove or destroy any control, clear the root, move a subtree to another host
or elsewhere in the tree, or add children. Neither keeps a pointer or reference to a control across such a call: after each one
the control's lifetime is checked first, then the root and the host, and only then is anything of it read again.

A control is a cutoff point only when its cache records what its parent consumed: its parent is exactly a library
`FlexPanel` (not a class derived from it), which reads a child only through `Control::Measure`, inside its own
`MeasureOverride` or its arrangement. Each cache slot records which of those computations read it: the parent slot whose
`MeasureOverride` read it, or the parent's latest arrangement. A slot is live when the current layout consumed it: read by
the parent's latest arrangement or by a live parent slot (every valid slot is live below a parent that records nothing,
such as the root, a `Panel` or an application container). Below any other parent (a `FormPanel`, which reads its fields
through `FormField::MeasureForLayout`; a `FormField`; a `NumericStepper`; any container outside the library) the control is
never a cutoff point and the check moves to its parent. The resolution re-measures the control's live slots only: those a
parent measure read first and, within each group, the least recently used first, which is the constraint the top-down eager
pass asked first in the last layout. A check that finds no change measures what the eager pass would measure again; one
that finds a change has measured once at a constraint the new layout may not ask again. That cost is measured, not
guaranteed: over ten alternating one-line and two-line edits at the bottom of chains of 1, 2, 4, 8 and 16 nested
`FlexPanel`s, at the root and below application-set bounds, the scoped pass ran as many `MeasureOverride` calls as the
eager pass (`TestCutoffCheckThatFindsAChangeMeasuresNoMoreThanTheEagerPass`; checking the most recent slot first, a chain
of four ran 110 against 100), but after an application's own measure of the root at another width the check measures each
level of the chain once at that width, which the new layout never asks: as measured over ten edits, one measurement more per
level, 11, 32, 74 and 158 against 10, 30, 70 and 150 for chains of 1, 2, 4 and 8 (wrapping rows 11, 32, 94 and 218 against 10,
30, 90 and 210; `TestCheckAfterAnApplicationMeasureOfTheRootMeasuresOneMorePerLevel`), a measurement and not a guarantee. A control of which nothing the current layout consumed is on record is no cutoff point. A slot that
answered constraints it does not store is no complete record: a slot filled while the control declared
`MeasureDependsOnMaximum()` false answered every maximum but stores the first, so once the control depends on the maximum
(a `Label`, `Button`, `Checkbox` or `TextField` turned multiline, a multiline `Button` turned `Standard`) the check does
not cut off. When every live result is unchanged (size, baseline, overflow, or `E_NOTIMPL`), its ancestors keep their
arrangement, revisions and live slots and are not laid out again: the control alone is laid out again if it is an
intrinsic owner. The slots the check did not re-measure leave with the control's revision, and every slot of an ancestor
(up to the first parent that records nothing) that is not live is dropped: it may have been computed from a result of an
earlier width that was not checked, and must not answer when that width returns. When a result changed, or the record is
incomplete (a displaced or abandoned result, a cache that emptied, a changed host, typography, DPI, flow or density), the
parent's revision advances and the parent is checked the same way, level by level; a parent whose record is incomplete
invalidates every control above it as before.

Records are erased before the computation that replaces them: a measurement erases, in each child, the record of the cache
slot it is about to replace, and a `FlexPanel` arrangement erases each child's record of the previous arrangement. A
computation that then ends without its result leaves nothing servable that rested on the erased records, on every exit. A
measurement that stores nothing (its `MeasureOverride` failed or exceeded the text budget, a callback superseded it, its
result was refused) drops the slot it would have replaced and marks the cache's record incomplete, so the control is no
cutoff point until its cache empties; one whose result lands in another slot (a callback replaced or reordered the cache)
drops that slot too; an exception is fatal. An arrangement that does not succeed (a `FlexPanel`'s `ApplyLayout` that fails
or aborts at any point, or any intrinsic owner's `PrepareIntrinsicLayout` that fails in a preparation pass) marks its owner
until one succeeds; while it is marked nothing below it is a cutoff point, neither a child the failed arrangement never read
nor one it read before it failed (its record is of a pass whose geometry was not applied), nor a declared-size child or a
control further down. An edit anywhere below such an owner therefore reaches it and lays it out again, as the eager
invalidation does: "the owner is laid out again when its content, constraints or bounds change" holds below a pruned pass
too. A resolution that runs inside a parent's arrangement (an assignment made from a `MeasureOverride` or a size callback,
resolved by the next measurement) cuts nothing off below it: the arrangement has marked its owner and erased its children's
records, so the edit reaches the owner, which is laid out again.

A queue entry belongs to the host that queued it. When a control leaves its host (detached, reparented into another host,
or its host destroyed), the move invalidates it at once; the old host's entry then does nothing, and in particular never
consumes or clears a deferral the control's new host queued since. A child that a `FlexPanel` arranges at `FlexChildOptions::explicitSizeDip`
is a layout root: the parent reads neither axis of its measure, so its changes stop at it. A child whose size is fixed on
one axis by its constraints is not one (its other axis comes from its measure). A control with no intrinsic owner above
it, one not attached to a host, and every direct `InvalidateMeasure` (visibility, attachment, children added or removed,
flow, density, DPI, and every caller outside the library) invalidate every ancestor at once, as before. A host queues at
most 64 such controls; an assignment beyond them invalidates at once.

What an application observes: a layout-affecting setter's effect reaches the ancestors when a measurement or a measure
revision read asks for it, otherwise during the preparation that follows; nothing else changes for it. A `MeasureOverride` must read only what the measure cache
contract above allows: the resolution trusts the recorded constraints and results.

`FlexPanel::ApplyLayout` checks its siblings once after arranging every child (it checked them after each child,
quadratic in the child count); a callback that moved, hid, replaced or retired a sibling still aborts the pass, after the
remaining children received this pass's bounds. A `Label` keeps its prepared layout when only its position changes
([position-only movement](UI_ThemeAndTypography.md) does not rebuild); a new size prepares it again.

Debug builds verify the scopes: while `Detail::SetLayoutScopeVerificationForTest` is on (or `DXUI_LAYOUT_VERIFY=1` is
set for a test program), every completed outermost preparation pass is followed by a whole layout from empty measure caches,
with `FormPanel`'s column memo set aside, and compares every control's bounds, every `FlexPanel`'s content size and
overflow, and every measure-cache slot the pruned pass left servable (measured again against the fresh caches), counting
each difference in `layout.scopeVerifyMismatches`. Then the pruned pass's caches, memos, counters, probe observer and
measure counts are restored, and a control whose bounds differ is put back at the pruned pass's bounds, so the staleness
stays visible (to a pixel oracle) rather than being repaired. The whole layout is neither input nor a layout the host
reports: it compares no captured bounds and cancels no gesture (a pass that arranges no intrinsic owner kept a capture
before W6.3 and keeps it with the verification on), its failures add nothing to the host's layout-failure count and emit
no diagnostic of their own, and the pending flags of the host and of every control are put back as the checked pass left
them. It reports only what it verified. An owner whose layout failed, in the checked pass (it keeps its previous geometry
by contract, so a fresh layout is no reference for it) or in the whole layout, is excluded with what it places: its
descendants' bounds and slots and its own content size are not compared. Its own bounds are, and so is everything else in the
tree, its ancestors included: they were laid out from the failed owner's measured size, as from any child's, and a
measurement that fails fails its parent's layout too, which is then the excluded owner. Below the excluded owner, an intrinsic
owner whose own layout succeeded in both and whose bounds the whole layout left where the checked pass had them is a reference
again for what it places (the whole layout arranged it from the same bounds with fresh caches): its descendants are compared,
down to the next failed owner. What a failed owner places itself has no reference, and the Debug verification cannot check
it: a stale control there goes unreported (a `Label` the failed owner places directly, 0 mismatches, against 2 with short
texts; `TestVerificationChecksWhatAFailedOwnerPlacesThroughAnOwnerBelowIt`). The randomized twin scenes, which compare with
the eager pass, are the check for those scenes. A control whose servable slot cannot
be measured again is excluded the same way. A verified pass counts the owners it excluded, a total the native runners print
beside the verified passes and mismatches; when the whole layout does not complete, or nothing is left to compare, the pass
counts as not verified, a total of its own, never as a pass without mismatches. In the native test runner a test whose passes produced a
mismatch fails by name; the embedded runner, which names no tests, fails at once through
`Detail::SetLayoutScopeMismatchObserverForTest`. Not neutral, by construction: the whole layout runs every `MeasureOverride` and arrangement again in
the same preparation turn, so a test that counts what a measurement calls cannot run under it and turns it off for itself:
the embedded check that visible code ink invokes at most one borrowed callback per turn (the tokenizer runs again) and
`TestIntrinsicLayoutAllocationRetryIsBounded` (the injected allocation failure meets the extra pass), and
`TestFailedContentPreparationStaysVisitedByEveryPass`, which counts the pass's visits. `DXUI_LAYOUT_SCOPES=0` turns the scopes off in a Debug test program for a comparison
with the whole-tree walk and the eager invalidation. The incremental-versus-fresh oracle runs
the `layout-scopes` script on both hosts (same-size and growing text in nested `FlexPanel`s, visibility, a `ScrollPanel`
whose content grows, `Grid` and `Tree` data, DPI, right-to-left, a row moved between panels, a declared-size child and a
change made while a pass arranges), with a negative control that takes a cutoff without its check.

`TextField::SetFontRole` selects one valid shared `FontRole` for its text and placeholder, with `Body` as the
default. The role is used consistently for intrinsic measurement, single- and multiline shaping/paint, selection,
caret and hit-test geometry, scrolling, keyboard movement and native/embedded text-service geometry. Changing the
role is idempotent for the current value; an invalid enum value leaves state unchanged. A change retires the
single- and multiline shaped-layout caches and intrinsic measurement revision, then refreshes attached input and
accessibility geometry. It preserves the draft, selection, undo/redo history and active text composition.

Intrinsic owners request work through the shared pending-layout traversal used by native painting and embedded
`Prepare`. Layout, shaping and allocation remain outside embedded `Composite`. A superseded layout (a callback
that changed the tree mid-pass) prevents the host from publishing that preparation and requests another one. A measure
invalidation raised during a pass is never lost: when the walk ends, a visible intrinsic owner still pending (a callback of
the pass, such as a content preparation, invalidated it in a branch the walk had already left) leaves the pass not prepared,
and the host takes another turn (an embedded view asks for another preparation, a window host for another frame), which lays
it out. An owner the walk reached after the invalidation was laid out by it, and one in a hidden branch needs no layout:
neither adds a turn. The rule holds with layout scopes on and off, so a plain `Panel` root (no intrinsic owner above both
branches) behaves as a root that is an intrinsic owner already did; before it, the pass ended prepared and the `Label` kept its
old width (30.8 DIP against 232.8) until something else laid its branch out. A callback that invalidates again on every turn
keeps the host asking for turns, under any root. A
layout that fails (text beyond the shaping budget, an unsupported child without an explicit size, arithmetic
overflow) keeps the owner's previous geometry, which the frame paints, and is reported once through the diagnostics
sink; the owner is laid out again when its content, constraints or bounds change. An `E_OUTOFMEMORY` result receives one cooperative retry per layout request; a second failure remains latched until a new request. A failure never blanks the
window. Measure invalidation moves no geometry until that preparation, so it leaves the interaction revision alone:
pending layout neither drops input nor cancels a press. After a successful deferred pass the native host
republishes the UI Automation snapshot, whose bounds an earlier publication may have read before the pass. The
layout owner stages all numeric geometry before the first
extensible bounds callback and leaves child bounds unchanged on validation, allocation, measurement or arithmetic
failure. After custom measurement or bounds callbacks it rechecks lifetime, ownership, host, geometry and input
revisions. A callback that retires, reparents or replaces the owner/child, changes sibling geometry, or starts a
newer layout aborts the stale pass. Geometry a child changes about itself while it is being arranged (a `Grid` clamping
its scroll to the bounds it was just given) is its own and does not abort the pass; before W6.2 it did, and every later
sibling stayed unarranged until another change (the `FX10` body row's `RichTextEditor`). Geometry authored by such a callback remains authoritative; already completed
callbacks are not rolled back, and the incomplete outer pass does not publish its content extent or frame.

Flex arrangement stages absolute endpoints in logical line order. Positive intrinsic extents, gaps and padding that collapse at a
finite origin fail with arithmetic overflow before any bounds callback. An inward-rounded endpoint advances
outward, with following anchors consuming that corrected edge; represented minima, gaps, order and applicable
growth maxima remain authoritative. A fixed extent (minimum equal to maximum) whose span no float endpoint represents
exactly takes the nearest endpoint, at most one representable step past the maximum, while that step is under
1/1024 of the extent; coordinates too coarse for the extent still fail. Optional Grow/Stretch additions can round inward while preserving the
intrinsic minimum; an uncapped minimum-size overflow remains valid when no smaller endpoint preserves that minimum.
Bounded trailing insets are checked against the represented parent far edge;
End alignment uses the represented line endpoint. `Measure` returns the preferred extent; successful `ApplyLayout`
publishes at least the occupied represented extent plus padding, and reports overflow when that content or its
absolute geometry with padding exceeds its bounds.
Scratch generations retire an older arrangement after a nested pure measure replaces its reusable records.
`ClearChildren` retires entry records before detach callbacks, preserving options and layouts authored for newer children.

### Reusable form composition

`FormPanel` and `FormField` are opt-in retained layout owners. The application explicitly selects one or two
uniform field columns and labels above or beside editors; no hidden breakpoint or settings schema chooses those
values. Beside labels share a measured width across currently visible fields, capped to leave the editor lane
usable. Description and error text wrap in the editor lane. Flow direction mirrors rectangles without changing
logical ownership, tab order, editor identity, selection, draft or composition. Footer actions remain separate
siblings arranged by their owner, using the existing measured-action helper when required.

A form supports at most 256 live fields (a removed field frees its place). `AddField` requires a nonempty, unique identity and bounds its
identity/initial label to 65,536 UTF-16 units. Arbitrary visible non-field children fail form layout rather than
being silently ignored. A field owns one editor and three text parts; a custom editor returning `E_NOTIMPL`
uses the explicitly supplied preferred editor size, whose default is 180 by 32 DIP. Preferred width is at least
48 DIP and preferred height is positive. Above fields retain at least 48 DIP and beside fields at least 108 DIP
per column. These are library geometry minima, not a product touch-target policy. When the parent is narrower,
content retains those minima and reports overflow; the owner provides scrolling or a more suitable column tier.
Successful editor measurement can declare a larger intrinsic minimum, including numeric label/unit chrome. The form
retains that minimum and expands its uniform column width rather than collapsing the semantic editor or overlapping
neighboring columns. An unsupported editor's preferred fallback width may shrink to the lane while preserving 48 DIP.
Column widths settle in at most four preparation passes under the same aggregate shaping budget. A custom minimum
that keeps growing with each offered width fails with `HRESULT_FROM_WIN32(ERROR_RETRY)` before geometry changes.
The settled width is cached by input revision, typography, host, available width and horizontal origin, so unchanged
overflowing forms do not repeatedly rediscover their minima.

Measurement uses the same aggregate text budget as `FlexPanel`, each part's own [measure cache](#measure-cache) and
current host typography. A form's shared-label measurement is pure: it does not mutate a field's layout inputs or revisions
while measuring. Unchanged preparation performs no new shaping. Complete numeric geometry is validated before
any bounds callback, using each part's final represented endpoint width as its cache key. The commit half performs no
measurement or allocation from translation rounding. Reentrant measurement/arrangement stops the older pass and preserves a newer completed
pass. Invalid constraints, arithmetic overflow and measurement failures leave pre-existing child geometry intact.

Validation is presentation only. `ValidationState::Error` requires a nonempty textual explanation; required,
description and validation metadata belong to the stable semantic editor (the inner text field of a
`NumericStepper`). Their UI Automation contract is specified in [Input and accessibility](UI_InputAndAccessibility.md).
`AddEditor` refuses a second editor and removes a newly added editor when binding fails. Sequential text/UIA
publication can be partially applied when a later checked native operation or reentrancy fails, so callers inspect
the returned HRESULT and retry or replace the presentation. Unexpected C++ allocation exceptions are fatal
through the host. These setters never commit values,
save settings or choose a focus successor implicitly. Removing or hiding a field follows the existing host
focus/capture/composition retirement rules; position-only reflow cancels obsolete pointer geometry without
reconstructing or blurring an available editor.
`ClearChildren` retires the entry snapshot's semantic pointers before detachment callbacks run. A replacement editor
bound by such a callback remains owned and recognized after the older clear returns, and a second editor is refused.

Registered `std::function` callbacks own shared callable storage. Dispatch retains that storage rather than copying
the target, preserving mutable callback state across invocations without allocating callback storage during dispatch,
including when the callback replaces its registration or retires the sender. TagPicker selection notification arguments refer to a
dispatch-owned snapshot for the duration of the call. Callers that continue the original
action release their dispatch snapshot before revalidating the sender's lifetime: final captured-resource destruction
can itself retire the sender. A destroyed sender consumes the accepted input without further
mutation, invalidation or focus changes through its stale pointer.

If replacement callback-storage allocation fails, the existing subscription remains installed. Passing an empty
callback clears the registration. Replacing private callback storage changes the library's C++ object layouts;
consumers must rebuild against the matching pinned headers and static library.

Layout accepts explicit bounds/DPI, reports usable minimums and prepares coherent visuals/hit rectangles together.
Do not reduce a touch target below the consumer's minimum to hide an overflow. Labels and state values may not clip
or overlap. Optional content is removed before required controls. Geometry is recomputed on relevant changes only.
Consumers own density tiers and responsive policy; DxUi contains no AV profile or XENEON dimension rules.

### Described native menu entries

Context menu sessions default to left-to-right flow. A right-to-left session mirrors menu columns,
uses right-to-left text shaping, and opens submenus toward the left before flipping to the right when
the work area requires it. It does not reverse the characters in any menu string. The popup's hit
geometry and keyboard navigation follow the same flow direction.

The [described-menu plan](../Plans/Done/MenuDescriptions_2026-09-21.md) extends native command
rows with opt-in literal secondary text. Standard/Toggle/Radio/Info rows must measure both fields
at the final monitor-constrained width, including the scrollbar lane, then publish matching
paint/hit geometry. The lane decision uses the viewport the popup will actually have: the requested
height rounded to whole device pixels inside the work area. Overflow of at most half a device pixel
is rounding slack; it neither reserves the lane nor scrolls, so the lane reserved before sizing and
the final scrollbar always agree at fractional scales. Both fields wrap without silent truncation.
Retain prepared layouts across unchanged paints. When creation or measurement of one optional
description row fails and its primary label can still be prepared, keep that command row using
ordinary primary-label rendering and preserve its command/accessibility identity. Failures in shared
format/resource preparation or later scrollbar-width/DPI reflow still abort the popup if preparation
cannot complete; this row fallback does not promise recovery from every reflow failure. A popup whose
session closed while it was being positioned is never shown. Long individual
rows may exceed the viewport: keyboard navigation reveals their beginning and wheel/scrollbar
interaction exposes the remainder. Preserve existing one-line behavior when secondary text is absent.
A described row holds one native text layout for both fields, because the shaping storage a layout keeps is
mostly per layout (about 17 KB) and little per character (about 30 bytes): its text is the label, an empty spacer
paragraph and the description. The description range takes the small text format's font (family, size, weight,
style, stretch, locale) and the layout its tab stop, since only the description can hold a tab, while everything
else a layout holds for all its text comes from the body format, which the host creates like the small one.
The two fields keep the geometry two separate layouts gave them. Both wrap at the row's text width, the label at
its own height, and the description starts a fixed 3 DIP gap below the label's height rounded up to whole DIPs:
the spacer paragraph's font size is set per row and width until its height is exactly what that distance needs, and
a layout whose spacer cannot reach it fails the preparation like any other failure. The row is 16 DIP of padding
around the two rounded heights and the gap. One call draws the row: the label in the row's text color and the
description, through a drawing effect on its range, in the accelerator color of the row's state, so disabled,
hovered and plain rows keep their colors, and color glyphs, tab stops and line breaks stay as in a layout of its
own. The effect is one brush per popup and device, recolored for each row and recreated with the device. Rows never
share a layout, whatever their text; command IDs, accessible identities, row state and hit rectangles stay
independent. DPI changes prepare a fresh coherent set, and scrollbar reflow narrows each row to an absolute final
width from the width it was prepared at, so repeated reflows cannot narrow a row cumulatively.
Qualification is still in progress; this is not a consumer or native-platform acceptance claim.

### Localized adaptive layout acceptance

The shared implementation and synthetic acceptance below are qualified by the
[localized adaptive layout plan](../Plans/Done/LocalizedAdaptiveLayout_2026-09-19.md) and its
[final native receipts](../../Measurements/LocalizedAdaptiveLayout/2026-09-20/native-ci-main-78b3/README.md).
They extend existing controls and add no new control kind to the catalog. Consumer adoption,
physical application DPI presentation and real assistive-technology journeys require separate evidence.

- A measured action group accepts caller-owned ordered controls, current typography, available DIP
  width and spacing. Wrap whole controls to further rows; a single overlong label may wrap and grow
  its control. Preserve model, visual, keyboard and accessibility order. Never silently shorten an
  action label, reduce font size, or move a caller-required action into an overflow menu.
- Recompute desired size after text, font, DPI, visibility, validation and available-width changes.
  Prepare one coherent layout for paint, hit testing, tooltip and UIA bounds before publishing it.
  Fixed-control counts and equal-width slots are not valid substitutes for text measurement.
- Measure status/badge text with its icon and padding, as well as action text. An application-owned
  header may reflow its regions, but a status container must not crop a complete localized label.
  Shorter translations alone do not qualify layout: include deliberately long French labels.
- In a constrained composition, reserve measured fixed-region space before arranging scrollable
  content. No child action may paint or receive input through a sibling footer. Qualify several
  stacked cards and variable-height action groups, not only an isolated group on an empty canvas.
- Wrapped Unicode labels/values expose complete text, preserve underlying values and respect text
  boundaries. Applications choose path separator preferences and own copy commands. Filename,
  filesystem metadata and operation policy do not belong in shared controls.
- A scrolling body with separately arranged actions supports short viewports. Reflow preserves a
  stable scroll/focus anchor, clamps offsets and makes the focused control reachable. The consumer
  supplies work-area constraints; a child control does not move or activate the host window.
- Disclosure preserves caller-owned state, exposes expanded/collapsed semantics and removes hidden
  children from navigation, input and rendering work. The chevron's rotation runs on its own animation ticks: it
  starts at the first one, so a state changed while the button or an ancestor is hidden rotates once it is shown
  again, from where it rested, and a gap in the ticks (hidden mid-rotation, or a stalled thread) advances it at most
  100 ms, so it resumes where it paused instead of jumping to the end. Reduced motion snaps it. Checkbox checked state remains distinct from
  focus/hover/pressed/disabled; checked paint and UIA Toggle always agree. Checkbox honors opt-in
  `SetMultiline(true)` for its complete caption. Measure Body text within the control width minus
  36 DIP and reserve 6 DIP of vertical padding; its default remains single-line.
- Grid summary rows are bounded and match hit/selection geometry. Complete selected-item text can
  be arranged in a separate wrapped detail view without duplicating the grid's data authority.
  Multiline cells honor `SetLineClamp` and available complete-line height, with an ellipsis when
  content is omitted. Explicit paragraphs follow the same contract as automatically wrapped lines.
  Trailing line breaks (CR, LF, NEL, VT, FF, LS, PS) and blank lines after them are not content: they
  add no ellipsis and do not shift centring, and the ellipsis follows the last visible character. When not even one line fits, the
  first line is centred and clipped to the text area like a single-line cell, never left blank or
  painted into neighbouring rows. A partially visible row keeps its full-cell layout and is clipped
  without reflow or recentering. Rendering does not shorten model, clipboard, tooltip or UIA values;
  hovering offers the full value whenever paint omits, trims or clips text, or a horizontally
  scrolled viewport hides part of it. Consumers reserve sufficient row height for readable text.
  Every visible multiline value keeps its shaped layout from paint to paint in a table keyed by value (identical
  values share one layout, and values whose visible text is the same share its omitted-tail layout): a repaint of
  unchanged cells shapes nothing and scrolling either way shapes only the rows that enter. The table grows while the
  values of the current and the previous paint crowd one of its sets, up to 16,384 entries, and returns what a paint
  no longer uses. Keys round the layout box to 1/64 DIP, so cells of one size share an entry wherever scrolling puts them (its
  layout keeps the exact box of the cell that built it, which the others differ from by far less than a pixel).
  A value shapes only what it can show: whole paragraphs until the lines that can show are filled (the clamp, or fewer
  when the cell's height holds fewer at 0.8 em a line) and, within them, a prefix that is final once it lays out a line
  beyond the one after those lines or, unwrapped, once it overflows the cell with no right-to-left or
  directional-control text (such text shapes its whole line). A first prefix sized from the font that falls short
  doubles at most three times, then takes its paragraphs. An unwrapped line's height, and so its centring, comes from
  the text it shows. An entry keeps the text it was shaped from, with how the value continues after it (no break, a
  break, a CR LF pair), so a value far longer than a cell can show is retained by that prefix, any value starting the
  same way shares it, and its repaint shapes nothing; a key longer than 4,096 units, or twice the first prefix of a
  larger cell, is laid out per use (a whole long right-to-left line). The omission marker ends the visible text in that
  text's own direction, read by character (an emoji or other symbol has none): in a left-to-right grid a
  right-to-left last line gets it at its left end. Trailing lines of white space or of default-ignorable characters
  (zero-width space and joiners, directional marks, embeddings and isolates, variation selectors, byte order mark, soft
  hyphen) add nothing. Layouts are shared by paint and the tooltip; clean composition does no shaping. Qualification
  is tracked in the grid overflow WIP plan.
- Single-line Grid captions keep their layouts in the same table, keyed by the whole caption (up to 4,096 units; a
  longer one is laid out per use), and paint exactly as a centred-text draw of the caption would: unwrapped,
  vertically centred and clipped to the text rectangle. A leading-aligned caption on one paragraph shapes only the
  prefix that overflows its cell, when that prefix holds no right-to-left or directional-control text; centred and
  trailing captions overflow by their whole line, so they shape all of it. The hover check reads the painted layout.
- A painting Grid keeps the layouts of what it drew last (its visible cells and those of a partly visible row, however
  far it has scrolled) and the string storage of the entries it released, so that later keys allocate nothing. A Grid
  that stops painting returns all of it, since no later paint will release what its last paint used: hidden itself or
  under a hidden ancestor (a tab page that is not selected, a collapsed panel or page host), in a hidden embedded view,
  removed from its host or given another model, it releases its layouts, their key strings and its tables at once, and
  showing it shapes only what it then shows, as its first paint did. `Control::OnHidden` carries the notice and panels
  and page hosts forward it; the painting path, its allocations and its layouts' lifetime while painting are unchanged.
  A hidden or minimized native window keeps its controls' layouts, as it keeps its swap chain for a quick show.
- In right-to-left flow a control's text format reads right to left, so captions and titles use leading alignment
  (their start side, beside a mirrored indicator or at a tab's right edge), never trailing.
- A control's flow direction and density are inherited through its parents (a root takes its host's density), and a
  parent's own change is announced to its children (`OnFlowDirectionChanged`, `OnDensityChanged`). Moving a control to
  another parent, a host's root or a page (`ControlHost::SetRoot`, `PageHost::SetPage`; `Control::Reparent`) announces
  the values it now inherits the same way: once, after it stands in its final place, and only when they differ. A
  control with its own flow direction or density, a child that inherits what its parent already has, and a tree being
  torn down hear nothing. So a control that keeps an arrangement for them (steppers, the color picker, tab headers,
  stack layouts, tree and grid row metrics) is current in its new place, and one that keys its layout on them (the
  menu bar) was never stale. A child leaves a panel by moving its owning pointer out of `Panel::GetChildren()` (while
  the panel and the child's host still exist); the empty slot is skipped by every panel operation, and
  `CompactChildren()` removes the empty slots in order: indices after a removed slot shift, a flex child keeps its
  options and a radio group its choice.
  PageHost participates in the same inheritance chain as Panel; its pages resolve through the PageHost rather than
  directly through the host. Root replacement snapshots the incoming control's previous inherited values before
  interaction-reset callbacks can retire its old parent, then reparents without dereferencing that old chain.
- TabControl stages title measurements, header geometry, attached-tab path geometries and its host palette and text-format resources before painting. Host transfer, DPI, content and overflow scrolling retire the affected cache and schedule visual preparation; the first subsequent prepared frame draws the current tabs without creating a title layout or rebuilding header geometry during Paint. Transitioning into a tab drag-reorder cancels any active pre-drag tab or close-button press so releasing after reorder completes without activating the pre-drag slot.
- Tree walks go through logical children (`Control::GetLogicalChildCount`/`GetLogicalChild`): a Panel's children and a
  PageHost's current page. Membership (`IsControlInTree`), Tab order, native text input and its text store, the
  ComboBox scroll-container lookup and the UI Automation tree all use that one walk, so the content of a page takes
  focus by Tab, receives IME and TSF input and has UI Automation elements exactly as the same content in a Panel does.
  Element paths index logical children. Logical-child accessors are stable, read-only traversal queries on the
  owning UI thread: they must not mutate the tree, invoke application callbacks or pump messages. Returned child
  pointers are borrowed until the next supported tree mutation; traversals do not support destructive getter reentry.

The consumer chooses information hierarchy and whether repeated text is useful. Shared controls
must support a single semantic heading with associated labelled values and complete exact-value
detail, without requiring hidden duplicate labels or repeated names to obtain full UIA text.
Filesystem name deduplication, pane navigation, operation decisions and recovery remain consumer
responsibilities. A pixel/bounds pass does not establish readable content or complete interaction.

Layout/measurement runs on invalidation outside clean composition. Cached resources and history
remain bounded; hidden content requests no repaint/tick solely to maintain a visual animation.
French long-sentence fixtures at 96/144/192 DPI and constrained width/height qualify these contracts
in both native and supplied-device hosts. Library fixtures are synthetic and consumer-independent.

Implemented and qualified, 2026-09-20: `ArrangeMeasuredActions` provides ordered, allocation-free
geometry from already measured sizes, with unchanged outputs on invalid/capacity/overflow failure.
Hidden `{0,0}` entries retain their index and receive empty bounds. The caller measures overlong
labels at the available width and reserves the returned action height before laying out body content.
`Button::SetMultiline` is opt-in for Standard text buttons, with 12/8 DIP per-side text padding.
`Button::SetContentFontSizeDip(std::optional<float>)` optionally sizes the caller's text or icon content in all
Button variants. Null preserves the existing role defaults (Body 13 DIP, Icon 12 DIP). Accept only finite
6..96-DIP sizes, normalized to 1/64 DIP; return `E_INVALIDARG` without mutation for invalid input, `S_FALSE`
for a normalized no-op and `S_OK` for a change. The getter returns the normalized optional value. Intrinsic
measurement, wrapping, glyph painting and hyperlink underline width MUST use the same requested size while
retaining the host role's UI/icon family, fallback, weight, alignment and flow direction. Internal dropdown,
selector, split and acknowledged disclosure chevrons retain their original chrome metrics. Selector buttons reserve an empty leading lane to balance the trailing chevron; leading icons and shortcut text are not rendered or measured for this variant. Consumers can
request 14-DIP chrome labels and 18-DIP line icons without changing global typography or creating local controls.
Reuse the host's bounded configured-format cache and common drawing/measurement helpers; stable painting MUST
not allocate new formats per frame. A changed override invalidates intrinsic measurement before requesting
paint, and a synchronous embedded preparation callback may measure the new state or retire its control; the
setter MUST stop touching a retired control. Native glyph capture, wrapped intrinsic metrics, cache stability,
resource-generation replacement and embedded callback tests cover the opt-in behavior.
`Label` text, multiline, typography/font-role and `Separator` orientation setters follow this callback boundary as well. In an embedded
view, measurement invalidation may synchronously reach the consumer's preparation-scheduling callback; the consumer
may retire or replace controls through a `ControlHost` reference borrowed before that callback. The callback must not
re-enter `EmbeddedHost` preparation, composition, input, device or lifecycle methods. A setter continuing after the
callback MUST check its captured weak lifetime before touching the control again, and MUST verify current host
ownership before continuing with host-specific work. Whole-host destruction from inside a callback is not covered.

An `IconOnly` base `Button` with exactly one valid Unicode scalar may retain one `IDWriteTextLayout` for its current
host format, flow direction and exact DIP extent. Prepare it through the visual-only owner preparation channel,
never lazily in `Paint`; this channel does not mark content geometry changed, publish text-input/UIA state or delay
input readiness. An owner preparation pass resolves the effective format and compares its exact COM identity with
the retained key before taking the warm return; only a changed key looks up the DirectWrite factory and creates a
replacement layout. The key holds the format by `com_ptr`, so an evicted host format keeps its identity and its address
cannot be reused by another format; the layout is never reused for a different format.
Paint the retained layout at the current origin with the current foreground brush and the same
DirectWrite draw options as the ordinary text path, so state/color changes do not rebuild it. The key retains the
effective format identity and host/resource/typography generation; text, format, size, flow, host detach, hide and
device/resource cancellation retire it. At most one layout is retained per eligible Button. Toggle and RadioButton
descendants keep their distinct paint paths and do not prepare a base-Button resource. Empty, multi-scalar and
malformed UTF-16 content, and any failed optional preparation, continue through the existing `DrawTextW` path.
Never change the caller's text or geometry to make the cache eligible. Exact-pixel tests cover supported glyph/fallback, flow, DPI, bounds, rendering
state and text-antialias cases against the original path; any unsupported case remains on that path.

The bounded configured-format cache evicts only formats neither of the last two frames used, and eviction marks no
visual preparation ([format and brush caches](../Core/Core_PerformanceAndResources.md#format-and-brush-caches)): a
format an IconOnly Button paints with stays in the map, and a key that no longer matches the map's format prepares one
replacement at its next owner pass. Eviction does not change geometry or input readiness; a clean composition does not
trim caches or schedule preparation.

Control callbacks that synchronously transfer native mouse capture use the same rule. Before transfer, publish state
needed by the ensuing capture notification and capture the requesting control's weak lifetime. The previous HWND's
`WM_CAPTURECHANGED` callback may replace the requesting host's root before capture returns; afterward the requester
MUST verify that its lifetime and current host ownership still match before reading members or continuing input.
A focused `TextField`, editable `ComboBox` or `RichTextEditor` blinks its caret at the user's caret blink time until the
caret timeout, through the host's [caret clock](../Rendering/Rendering_Win32Host.md#caret-clock); a read-only field draws
the same caret steady (shown in every frame, never blinking), as it does under reduced motion or an `INFINITE` blink time.
A multiline `TextField` draws its caret only inside its text viewport, at every DPI and editable or read-only: a caret on a
partly visible line is cut at the viewport's edge, and one the wheel scrolled out of view is not drawn. Its painted text
and selection wrap at the text viewport's own unsnapped width, the width its caret, hit-testing and line metrics use, so
at 125% and 150% every selection rectangle equals that text layout's hit-test range for the selection.
A `StatusStrip` section with `leadingEllipsis` measures the dots and its text in one layout and starts the kept tail at
the widest-fitting cut that is both a layout cluster boundary and a grapheme boundary.
Checkbox honors the inherited multiline option with the indicator/text geometry above. Disclosure
uses acknowledged state and exposes the ExpandCollapse contract in the input/accessibility domain.
Native x64/ARM64 Debug, Release and ASan suites, WARP scenes and reviewed five-theme gallery sheets
qualify these library capabilities. ARM64 Menu records nine foreground capability skips per profile;
real consumer screen-reader, physical mixed-DPI and application adoption remain separate gates.

DxUi owns the implemented controls in `src/Controls` and their standalone tests in `Tests/Controls`.
Source is edited in place here; historical import records do not freeze it. Consumer-specific bridges remain
separate work as recorded in capabilities.json.

### Public catalog and gallery

The public API exposes Panel, PageHost, CardPanel, Separator, Label, Button, Toggle, Checkbox, RadioButton, RadioButtons,
ProgressBar, PageIndicator, ThroughputGraph, Slider, Toolbar, MenuBar, TabControl, ColorSwatch, TextField, ComboBox, TagPicker,
StatusStrip, PopupLayer, StackPanel, ScrollPanel, TooltipLayer, Tree, Grid, Splitter, NumericStepper, ColorPicker,
FlexPanel, FormField, FormPanel, RichTextEditor and Expander.
GetControlCatalog returns immutable
descriptors; CreateControl constructs the selected kind and returns E_INVALIDARG for unknown kinds, leaving the
existing result intact on failure. Controls with models are configured by the caller; the factory does not invent
application data. Constructors and examples are ordinary code, with no source-code generator or second control copy.

Adding a control requires an aligned public declaration/implementation, catalog entry/factory case, meaningful
behavior tests and a populated gallery tile. `gallery.ps1` generates light, dark, rainbow light/dark and high-contrast
PNG sheets with interactive-state variants, plus a supplied-device toggle/slider image. Gallery rendering supplements
runtime tests; empty-control construction alone does not prove selection, keyboard, editing or accessibility behavior.

`Separator` is a decorative, nonfocusable control with horizontal and vertical orientations. It reports UIA Separator
control type and exposes neither Invoke nor a pointer hit target. In high contrast it uses the system border color;
`Toolbar::AddSeparator` uses the toolbar's existing divider color. `Label::SetTypographyOverride` and
`Tree::SetTypographyOverride` are optional; font size is bounded to 6–96 DIP and normalized to 1/64 DIP, weights are
100–900, and Label character spacing is bounded to −4..16 DIP. Invalid values leave the prior override unchanged;
`nullopt` restores role-default behavior. Tree current/focused rows use the configured current-row weight. Labels and
Tree rows use host-cached DirectWrite formats and do not mutate shared font-role formats.

### Page indicator

`PageIndicator` is a non-scrolling position strip. `SetPageCount` accepts 0 through 16. Fewer than two pages paint
nothing, report empty hit bounds, and ignore pointer and keyboard input. `SetSelectedIndex` clamps and does not invoke
`SetOnSelected`. A click on a dot, Left/Right, Home and End change the selected index and notify once. The control
does not wrap. Idle dots use subdued text; the selected dot uses the theme accent. Preferred strip height is
`PageIndicator::kStripHeightDip` (20 DIP). Consumers that draw a matching strip without hosting the control MUST use
the same DIP radius, selected radius and gap constants.

### Progress bar

`ProgressBar` paints a determinate fill, two segmented values or an indeterminate segment. The fill uses the selection
fill, except in a high-contrast theme where that colour does not reach 4.5 to 1 against the window background: there it
uses the accent when it does, the text colour otherwise. The track is 2 DIP, or
4 DIP while indeterminate, unless `SetTrackHeightDip` sets a height. The indeterminate segment is 40% of the track.
With motion it sweeps from before the track to past its end every 2,000 ms. An enabled, visible, unpaused bar requests host
ticks, and each tick advances the sweep by the elapsed time and invalidates the host. A long gap advances only by its
remainder of a loop. A tick time earlier than the previous one re-seeds the timing without moving the segment. Under
reduced motion the segment rests centered, from 30% to 70% of the track: the bar requests no ticks, `Tick` reports
false and every paint is identical. Restoring motion resumes the sweep at the next paint when animation is unpaused.
`SetAnimationPaused(true)` freezes the current indeterminate phase and requests no further animation ticks from the bar. `Tick` returns false while paused. Pause preserves the value, enabled state and indeterminate semantics. `SetAnimationPaused(false)` wakes an attached, enabled, visible indeterminate bar when motion is allowed; its first tick re-seeds the clock without adding the interval spent paused. Reduced motion retains its centered resting segment. Animation is unpaused by default. Consumers retain ownership of paused-status captions and scheduling of unrelated controls.
Value, minimum and maximum changes also mark native accessibility publication dirty, so subscribed range
properties and the next owner query reflect the current bounds without another unrelated mutation.

### Slider

Painted chrome and pointer geometry are independent. The gray chrome disc is ink only. Hit testing may be larger than any
painted disc so a fat finger can grab the thumb. Neither layer is sized from the other. While a touch contact drags the
slider, a translucent touch halo paints the 48 DIP grab area, so feedback shows around the finger that covers the thumb.

```
  cross-axis (horizontal slider, DIP)

  48  ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─  hit band (unpainted); touch halo while a touch drags
  24  ████████ chrome disc (fixed) ████████
  20                                           hovered inner thumb
  16                                           pressed inner thumb
  14                                           resting inner thumb
   6  ══════════════════════════════════════    track
   0
```

| Layer | Rest | Hover | Pressed | Role |
| --- | --- | --- | --- | --- |
| Track | 6 DIP capsule | — | — | Paint. Fill and remainder share that thickness with no extra stroke. Inset 12 DIP from each end. |
| Inner thumb | 14 DIP | 20 DIP | 16 DIP | Paint. Accent fill matching the track: visible at rest, with a thin chrome rim on hover and clear pressed feedback. |
| Chrome disc | 24 DIP | 24 DIP | 24 DIP | Paint. Opaque gray disc under the inner thumb. It does not scale with hover or press and is not the hit target. |
| Touch halo | — | — | 48 DIP while a touch drags | Paint. The accent at 24% opacity under the chrome disc. It grows from the disc to the grab area as the drag begins and shrinks away after the release; a cancelled drag removes it at once. High contrast draws it as an opaque 2 DIP ring in the selection fill, except where that colour does not reach 4.5 to 1 against the window background: there in the accent when it does, the text colour otherwise. Paint is clipped to the Slider's bounds and any active ancestor viewport and host clips; a short Slider shows only the part that fits and never enlarges its hit target. A mouse or pen drag never shows it. |
| Hit band | 48 DIP | 48 DIP | 48 DIP | Pointer only. Centered on the track. Clipped to control bounds when the control is shorter. Not painted. |
| Thumb grab | 24 DIP radius from thumb center | same | same | Pointer only. Half the hit band. A contact in this circle drags from the current value; a contact on the track outside it seeks. |

Keyboard and `RequestValue` ease the painted inner thumb to the new value, and so does a press on the track that jumps the
thumb (a release with no move lets that jump finish); from the first pointer move with the button held the thumb follows the
pointer exactly for the rest of the drag, and `SetValue` snaps. A touch press and its release never show the hover look:
the inner thumb goes between its rest and pressed sizes directly.
Under `Remove` every visual snaps; under `Reduce` the inner thumb's and the chrome disc's colors and the focus ring's
opacity fade, the touch halo fades in at its full size at a touch press and is gone at once at the release, and the
thumb's size and place snap. Keyboard steps still use `SetStep` / `SetLargeStep`. Consumers that need a
fat-finger target size the control to at least the 48 DIP hit band; they do not enlarge the chrome disc to match. Give the
Slider 48 DIP of cross-axis room to show the full touch halo and keep neighboring content outside its bounds; a scrolled
viewport or host edge clips both the halo and the control's rendering. Popup and menu overlay layers paint above the halo.
`SetValue` with the value the Slider already has does nothing, so an application that echoes the value back from its
change handler (two-way binding) keeps the thumb's motion toward it; a different value snaps. This changed in W5.4: the
same value used to stop a pending thumb animation, and no public call stops a running thumb motion in this version.
Non-finite values, range limits and steps leave the previous valid state unchanged. A range whose span overflows
also leaves the prior range intact. A release that invokes a preview callback revalidates its drag generation, host and capture owner before committing. A callback that transfers capture cancels only the old draft; a canceled and restarted drag retains its own capture and release.

Off-center thumb grabs retain the pointer offset, continue outside bounds under
capture, and restore the initial value on cancellation without a later release committing it.

Each control also requires accurate usage documentation in `docs/controls.md`. Code changes review affected docs
and regenerate changed visuals into `docs/gallery` under [the documentation contract](../Core/Core_Documentation.md).

### Splitter

`Splitter` is a two-pane separator whose panes the consumer positions from `GetFirstPaneBounds` and
`GetSecondPaneBounds`; the control owns no children. `SetOrientation` selects a vertical bar (first pane leading,
mirrored in right-to-left flow) or a horizontal bar (first pane above). The position is the DIP offset of the
separator's leading edge from the control's leading edge. `SetPosition` clamps between `SetMinimumFirstPane` and the
extent minus the thickness and `SetMinimumSecondPane`, repaints and does not notify; a position set before the first
layout keeps its value until bounds arrive. Only the separator plus `kHitSlopDip` (2 DIP) on each side is hittable;
the pane areas fall through to the controls beneath. Dragging previews (`SplitterChangePhase::Preview`), release
commits, Escape while dragging and capture loss restore the drag-start position and notify `Cancel`. Left/Right
(vertical bar) or Up/Down (horizontal bar) move `kKeyboardStepDip` (8 DIP), Shift moves `kKeyboardLargeStepDip`
(32 DIP), Home and End go to the limits; keyboard moves and `RequestPosition` notify `Commit` once. The separator
paints the theme border at rest, a border/accent blend when hovered and the accent while dragging, with a three-dot
grip; the horizontal or vertical resize cursor applies over the hit band and during a drag. UI Automation exposes it
as a Thumb (a focusable separator) with RangeValue: the position between the limits the pane minimums allow, small
and large changes equal to the keyboard steps, and `SetValue` committing once like the keyboard (refused mid-drag).
Consumers name it with `SetAccessibleName`. The persisted position is consumer state. In an EmbeddedHost the consumer applies pane bounds on its next preparation, not inside the change
callback. That bounds revision keeps the drag while the splitter stays in the tree and it and its ancestors stay
enabled and visible
([`Rendering_EmbeddedD3D11.md`](../Rendering/Rendering_EmbeddedD3D11.md)).

### Expander

`Expander` (W5.15) is a section header that reveals and hides one content child. The Expander is the header itself: a
focusable row of `kHeaderHeightDip` (40 DIP) with the title (leading), an optional leading icon, an optional trailing
summary and the disclosure chevron (`DrawDisclosureChevron`, at the trailing end, mirrored in right-to-left flow), drawn
with the subtle Button rules (hover, press, focus ring; High Contrast system colours). The summary takes its measured
width, at most 40 % of the room between the icon and the chevron, and the title the rest; each is trimmed with an
ellipsis where its box ends (the library's shared trimmed row text). The summary is in the subdued text colour, and in
High Contrast in the header's text colour. Given less than its parts need (under 40 DIP high, or narrower than the
chevron with its padding), the header shrinks the icon and chevron boxes to its height, leaves out a part with no room
and draws nothing outside its bounds. `SetContent<T>` replaces its one content child, which it owns like a Panel child and places below the header,
the width of the Expander and `SetContentHeight` high. With no height set, the Expander measures the content at its own
width when it expands and whenever `GetLayoutHeight` is asked, so a StackPanel, which measures no child, gets the
content's height too. `GetLayoutHeight` is the header plus, while expanded, the content; a measuring parent (FlexPanel,
FormPanel) does not ask it but measures the Expander, whose measure gives the same height, and an application that lays
out a StackPanel gives the stack that height from the changed callback and lays it out again. The content keeps its
expanded place below the header at every bounds change, collapsed too. The content is the first child: a child added
through the `Panel` base is owned and follows the Expander's host, flow direction, density and DPI; the Expander hides it
when it takes a content, joins a host and toggles, so from then on it is never painted, ticked or in the painted extent,
and it is never arranged, hit or focused (`SetContent` removes it). Nothing tells the Expander of a child added while it
is on its host: such a child shows until the next of those three events.

The state changes at the toggle and the layout commits once to it: `IsExpanded`, the measured height, the hit test, the
logical children (the Tab order and native text input), the UI Automation state and tree. Only the picture moves: one
reveal progress on `spring.spatial` clips the content to the height it shows and fades it by the same progress, and turns
the chevron; the siblings below glide through a parent whose layout transition is on (W5.5), so no layout runs during the
motion. An expand moves in every parent. A collapse moves only when the Expander's direct parent is a StackPanel,
FlexPanel or FormPanel whose layout transition is on (`Expander::CollapseMoves`, the one place of the rule): elsewhere the
siblings below move up at once over the content's place, so the collapse lands at the toggle, and a transition turned off
while a collapse moves lands it at the next tick. Only the direct parent is read: an Expander in a plain Panel inside a
gliding stack lands its collapse. A reversal continues from what is shown, with its velocity. A content height changed
during the reveal lands on the new height (the reveal is a progress of the content's height). While a collapse moves, the content is painted
(clipped, fading) but is already out of navigation, input and UI Automation; once it lands the Expander hides the content
(`SetVisible(false)`: the Expander owns its content's visibility), so collapsed content is not measured, arranged,
ticked, painted, hit or focused and has no node in the UI Automation tree (W3.4). Reduced motion (the reveal under either
form, the hover and the focus ring under `Remove`), a disabled or hidden Expander and one not yet painted land at once.
The reveal moves in High Contrast too; the hover and the focus ring land at once there.
Leaving the logical tree does not cut the content off from its Expander: in every state the Expander gives its content
the host it joins or leaves (a content set on a collapsed Expander before the tree is attached joins the host with it),
and passes on flow direction, density, DPI and hiding changes, as a `PageHost` does for its pages. The Expander paints a
collapsing content itself, under the content's own painting scope; the content's overlay drawing ends at the toggle of a
collapse, as it leaves the logical tree. A content set while a collapse moves lands the collapse and is never shown. A
frame in which only the hover or the focus ring moves repaints the header alone (with the ring's 3 DIP reach for the
ring); a frame of the reveal repaints the Expander and its content. The state and the reveal's rest are written together
before any call that can run application code, so a toggle that such code re-enters (an invalidation callback, a focus
handler, a second toggle) ends with the reveal resting or moving toward the state the Expander has.

A click on the header (press and release in it with the left button), Enter and Space toggle, at the key press and at
each repeat of a held key, as a `Toggle` does (no control of the library filters a key's repeats). A key pressed with Alt
is left to the system (Alt+Space opens the window menu): the Expander neither toggles nor reports it handled. A disabled
Expander is not hit: the host's hit test passes a disabled control by, as for any control, and the point reaches the
control beneath. Focus inside a content
that collapses moves to the header first; when the header cannot take it (the application made it not focusable), the
focus leaves the content at the toggle, as the host prunes a focus whose control left the tree. `SetExpanded` changes
the state and does not call back; `RequestExpanded(host, expanded)` is the user's path (pointer, keys, UI Automation),
through the host the user acts in: a disabled or hidden Expander, a request through a host the Expander is not in and a
toggle the application undid by moving the Expander out of its host during the focus move refuse it; in the default mode
it toggles and then calls `SetOnExpandedChanged` with the new state (only a state the Expander has); in the caller-acknowledged mode
(`SetCallerAcknowledged(true)`, as the disclosure Button's contract) it calls back with the requested state and changes
nothing until the application calls `SetExpanded`, so a refused toggle leaves no motion start. UI Automation exposes the
header as a Group named from its title with ExpandCollapse only (no Invoke); see `UI_InputAndAccessibility.md`. A group
that keeps only one section open is not part of the control.

### Numeric stepper

`NumericStepper` is a Panel that owns a `TextField`, an increment and a decrement icon button, an optional leading
label (`SetLabel(text, widthDip)`) and an optional trailing unit (`SetUnit(text, widthDip)`); label and unit are
painted, not child controls. Values clamp to `SetMinimum` / `SetMaximum` (default ±1e9) and format with
`SetDecimals` (0–6) using `.` as the separator; `ParseValue` accepts an optional sign, digits and one `.` or `,`
fraction with surrounding whitespace. Text that parses previews immediately (`NumericStepperChangePhase::Preview`)
and opens an edit whose start value Escape restores (`Cancel`). Enter, focus loss, the buttons, Up/Down (Shift:
`SetLargeStep`), `RequestValue` and `Nudge` commit once; text that does not parse reverts to the committed value,
and an open edit whose text no longer parses ends as `Cancel`, never committing the preview it abandoned.
`SetValue` clamps and is silent outside an edit. During a typed edit an unchanged clamped value is a binding echo:
it MUST preserve the edit, draft spelling, caret/history and pending terminal notification. A different external
value MUST first restore the edit-start value and, if any preview was published, report exactly one `Cancel`.
It then applies the external value without a value-change notification. Cancellation observers may retire the
stepper, start a newer edit or publish a different value; the interrupted setter MUST preserve that newer state
and MUST NOT touch a retired sender. `SetDecimals` re-rounds the value to the shown precision. A step finer
than the shown decimals still moves one shown unit. Text changed without focus (UI Automation's ValuePattern) has no
later Enter or focus loss and commits, or reverts, at once. The step buttons draw icon glyphs, so they carry UI Automation names:
English "Increase" and "Decrease" by default, and the consumer's complete localized names through
`SetStepButtonNames(increase, decrease)`. An
unchanged text is not rewritten, so the field keeps its caret and undo history. Disabling the stepper disables its
three children.
Right-to-left flow mirrors label, field, unit and buttons; label and unit read right to left with leading alignment.

### Color picker

`ColorPicker` is a Panel with a saturation/value field (`kFieldDip` square), a vertical hue strip, new and current
swatches, R/G/B `NumericStepper`s (0–255), a hex `TextField` (`#RRGGBB`, `RRGGBB`, `#RGB`, `RGB`) and OK/Cancel
buttons whose captions come from `SetLabels`; the library ships no localized strings for it. `Labels` also sizes the
R/G/B caption slot (`channelLabelWidthDip`, 14), the hex caption slot (`hexLabelWidthDip`, 26) and each swatch, whose
caption it fits beneath (`swatchWidthDip`, 44), so translated captions are not cut to the English widths; a picker
wider than `kDefaultWidthDip` leaves room for wider swatches. A width that is not finite takes its default, and the
widths stay within 0 and `kMaxLabelWidthDip` (4,096); the hex caption is drawn in the slot `Arrange` reserves for it.
`Labels` also names the channel steppers' step buttons (`increaseRed` … `decreaseBlue`, English "Increase red" …
"Decrease blue" by default) as whole phrases, since word order varies between languages. `SetColor` sets the
editing and current colors without notifying; `SetCurrentColor` changes the reference swatch only. Pointer drags on
the field or strip, typed component values, hex text and `SampleColor` (host eyedropper) preview
(`ColorPickerChangePhase::Preview`); OK, Enter and `Commit` copy the editing color into the current swatch and
notify `Commit`; Cancel, Escape, `Cancel` and capture loss during a drag restore the current color and notify
`Cancel`. Left/Right step saturation (mirrored in right-to-left flow) and Up/Down step value by 1/255, Page Up/Down
step hue by one degree; Shift multiplies by ten. Grays keep the last hue and black keeps the last saturation so the
field marker does not jump. `HsvFromArgb`, `ArgbFromHsv`, `ParseHexColor` and `FormatHexColor` are public helpers.
The field or component being typed in keeps its text, caret and undo history while the others follow; focus loss,
Enter, OK and Cancel normalize it (`#RRGGBB`). A canceled component edit restores its value and the picker follows it
with a preview. The field paints the pure hue under unit-space white and black gradients placed by a brush transform:
its three gradient brushes are created once per Direct2D device (held by reference, so a recreated device cannot
alias them) and neither hue changes nor layout moves recreate them; a host change releases them and the device
reference, and the next paint on the new host's device makes them again. A picker moved to another parent or host is
arranged for the flow direction its new place gives it (a move announces it, as the layout list above says: a picker
moved out of a right-to-left parent no longer keeps its children mirrored) and lays out and paints as one created
there, whatever the new host's dpi, theme or density. Alpha is always opaque.

### Consumer-selected popup row minimum

ComboBox exposes `SetMinimumPopupItemHeight` / `GetMinimumPopupItemHeight` for an optional per-instance DIP minimum.
Zero preserves the theme default. Non-finite, negative or greater-than-4096 inputs leave the prior setting unchanged.
The effective height is the greater of the theme row height and the minimum, consistently used for layout, painting,
hit testing, wheel/scroll geometry and keyboard visibility. Changing an open popup invalidates layout and hover,
ends thumb dragging and keeps the selected item visible. No change event or selection is generated by changing density.
Consumers provide sufficient viewport space or a larger selector view; DxUi never shrinks rows to conceal overflow.

### ComboBox popup layout

The popup is as wide as the widest of the field, each item that passes the filter (its display text in the Body role,
measured as one left-to-right line, plus the popup padding and row insets) and, when nothing passes, the no-matches text;
a scrollbar adds its thickness. Each item's width is measured once and retained: again only after `SetItems` or after the
host's typography revision moves (a new DirectWrite factory, as a device replacement brings). The measured width is in
DIPs and depends on nothing else, so DPI, density, flow direction, the filter, scrolling and hover never measure an item.
The no-matches width is measured once per string. A filter change recomputes only the maximum over the filtered items.

The first measurement of a popup costs one text layout per item and happens when the popup is first placed open: at open,
or for items replaced while it is open at its next placement (input, hit testing or paint, which an embedded host runs in
preparation, never in composition). A closed popup is not placed, so typing into a closed field measures nothing.

The placement (the popup bounds and its visible row count) is computed once per change of its inputs: the field bounds, the
host's client bounds and the containing scroll panel's visible bounds and offset, the theme density and row height (with
`SetMinimumPopupItemHeight`), `SetMaxVisibleItems`, whether the popup is open, its filtered and rendered row counts and its
content width. Equal inputs keep the placement; paint, hit testing and input handlers ask for it once each. Row and row-text
rectangles are then derived arithmetically from the placement and the scroll index: they measure, allocate and change
nothing, however often paint and hit testing ask.

### High-contrast primary buttons

Primary buttons preserve the opaque selection-fill/selection-text color pair in high contrast across idle, hover,
pressed and focused states. Decorative blends, animation strength and heuristic text-color substitution must not
dilute that pair. Disabled primary buttons use the button surface and disabled text, retain an opaque border and
hide focus. Enabled focus remains visible for pointer and keyboard and uses the undiluted palette focus color.
The normal light/dark appearance keeps its existing visual treatment.

### Tree rows at the viewport edge

A tree paints its rows only inside its viewport, the frame's interior within its 2 DIP inset. A row can straddle the
viewport's top or bottom edge: the viewport need not hold a whole number of rows, and a thumb drag can leave a fraction of
one. Such a row shows only its part inside: its fill, focus ring, text, badge and expander are clipped at the edge. The
same applies to rows an expansion or collapse animates. The reorder marker is clipped 1 DIP past the viewport, inside
the inset, so an insertion line on the edge keeps its full 2 DIP.

### Tree row hover

A change of the hovered row alone (the pointer moves from one row to another, or onto a row or off every row while it
stays over the tree) repaints the row that lost the hover and the row that gained it, each its row rectangle clipped to
the viewport as paint clips it, and nothing else: the hover's fill and the focus ring whose colour follows that fill lie
inside it, and a row out of view repaints nothing. The repaint reads no row and is declared for UI Automation, since the
hovered row is not part of the tree's record. A change that also moves the scrollbar's hot part, changes the tooltip,
comes during an expansion's glide (the rows are drawn away from their places) or comes while the host resets its
interaction state repaints the whole tree. When the pointer enters or leaves the tree itself, the host's own hover change
repaints the whole tree; the tree's leave adds only its hovered row to that.

The hover fill moves (W5.4, `spring.micro`, about 220 ms): the row that gains the hover fades its fill in from none and
the row that loses it fades it out, each a progress from 0 to 1 in one of four slots of the tree's motion block with its
item, never its row. Four slots hold the row entered and about three rows still fading out when the pointer enters a new
row every few frames; a change that finds them busy lands the fill nearest its landing, which repaints its row once, so
the block never grows and a frame allocates nothing. A row the pointer returns to continues from the fill it shows, with
its velocity. Only the fill moves: the text, icon, badge, expander and focus ring keep their resting colours, and the
focus ring of a row that is not selected does not follow the hover. A selected row shows its selection: a fade under it
goes on unseen (seen through while the selection look itself moves, "Tree row selection"), and a row unselected while its
fill moves shows the fill of that instant and goes on. In rainbow mode,
where the hovered row's text follows its fill, the hover lands at once, and so it does in High Contrast ("No color between two
system colors").
The change lands at once under `Remove`, before the first paint, without a host, on a tree disabled or hidden, and
while the host resets its interaction state; it makes one landing per row whose hover changed and reads no row. The row
left is known by the item whose fill fades in, else by one read of its identity. A scroll keeps each fade with its item
(the wheel does not move the hover); a change the model publishes (an expansion, a collapse, a reorder, any other) lands
the fill fading in, since the hovered row keeps its index, and the fills fading out go on with their items on the rows
the next paint finds them on; a fill whose item is gone from view lands at its time unseen; a new model lands them all.
A fill asks for frames only while the last paint drew it, and each frame repaints the rows of the moving fills alone,
as a hover change does, the landing frame included, then asks no tick; during an expansion's glide they repaint the
whole tree. At rest the tree holds no byte more: the slots live in the motion block, which goes once every field rests.
On a tree of 36 rows in view at 1280x720, a move from one row to another repaints 50,400 pixels on each of 16 frames
over 250 ms (806,400 in all) where it repainted 50,400 once.

### Tree row selection

The selection look moves (W5.4, `spring.micro`, about 220 ms): each row whose selection changes (selected now and not
before, or the reverse) moves its look from where it shows to its new resting look, by one progress from its unselected
look (0) to its selected look (1) in one of four slots of the tree's motion block with its item, never its row; the
hover's slots are its own. Every colour the selection changes moves with that progress, so no text flips over a fill half
way: the fill, the text, the icon, the expander chevron, the badge's fill and text (a dot badge is the text colour), the
focus ring's colour, and on a row not loaded the placeholder pill's colours or the failed-state text. The unselected end is
the row's look with its hover fill where that fill stands, so a hovered row that is clicked moves from its hover fill to its
selection while its hover fill may still move under it; at 0 and at 1 the row draws exactly its resting look. Four slots
hold the rows of a held arrow key, which moves the selection one row about every 33 ms; a change that finds them busy lands
the look nearest its landing, so the block never grows and a frame allocates nothing. The rows a change counts are the
rows in view, never the whole selection: with a single selection the change is the row that left and the row that joined
(two at most, each moving, a look the paint does not draw asking no frames); with a multiple selection the change first
records, on its own stack and never in the tree, the rows around the view (those the paint visits and one more on each
side, at most 128), each with its item and whether it was selected, and then compares those of them that are in view
after the change, stopping at the fifth that changed. Its work is bounded by the rows in view, never by the size of the
selection, and it allocates nothing (the ids come from the ids the change already collected, or from the model through a
reused row record). A change of more rows in view than the slots (a range such as Shift+End, `SetSelectedItemIds` of a
new set) lands at once for every row, with the looks in flight; a row out of view takes no look, so a click that
replaces a selection lying out of view moves the clicked row's look in. A change that scrolls (an arrow key at the last
row in view reveals and selects the next one, `SetSelectedItemId` of a row out of view) compares the rows in view at the
new scroll position: a row recorded before the change moves its look, and a row the scroll brings in from beyond the
record takes its new look at once; the record's extra row on each side holds the row a one-row scroll brings in, so an
arrow key at the edge moves both rows' looks. Select all (Ctrl+A) lands at once whatever the rows in view, and so does
every change of a multiple selection in a view with more rows around it than the record holds (more than about 125 rows
in view). A selection the application sets (`SetSelectedItemId`, `SetSelectedItemIds`) moves as the user's does. The change
lands at once under `Remove`, before the first paint, without a host, on a tree disabled or hidden, in High Contrast
("No color between two system colors") and in rainbow mode (the row's fill and text come from its own tint, as for its
hover); it makes one landing per row in view whose selection changed (one for a select all or a view the record does not
hold). A look in flight when one of these arrives is drawn at its
target from the next frame. A scroll keeps each look with its item; a change the model publishes (an expansion, a
collapse, a reorder, any other), a new model and a change of `SetMultiSelectEnabled` land every look (the tree repaints
whole). The selection itself, the delegate's callbacks and the UI Automation events are those of the change, raised as
before; the look's landing raises nothing. The first frame of a change repaints the whole tree, as before; the frames
after it repaint the rows of the moving looks alone, the landing frame included, then ask no tick; a look asks for frames
only while the last paint drew it. At rest the tree holds no byte more: the slots live in the motion block, which goes
once every field rests. On a tree of 36 rows in view at 1280x720, a selection moved from one row to the next repaints the
whole tree (921,600 pixels) once, as before, then 50,400 pixels on each of 15 frames over 250 ms (756,000 more).

### Tree expansion and collapse motion

Tree expansion and collapse retain their model, selection, focus, delegate and accessibility semantics at any model size.
The rows move on the [layout transition](#layout-transitions) recorder's band rule, at any row count: no row is captured,
copied or sorted, and there is no row limit. An expand or collapse glides only when the delegate published the change
before it returned, the toggled item kept its row and the row count moved the way the toggle moves it; any other change,
reduced motion included, appears at once. So does a toggle while the tree is not shown (it or an ancestor hidden, or on
the page a `PageHost` is changing away from): it starts no glide and makes no picture, and the tree shown again draws its
rows at rest. A toggle that does not glide and changes no row (a delegate that applies the edit later and publishes
nothing, a refused toggle, or a published toggle of an empty folder: it kept its row and the count, and the row after it
is not nested in it) leaves a glide in flight and its picture as they are. Any other toggle that does not glide lands
it: one that changes the count another way, and a published one that keeps the count but may have changed the rows (an
accordion delegate that collapses another folder of as many rows).

- **Expand.** The new rows slide down as one block from under the toggled row, clipped at its bottom edge and fading in
  (their opacity is the part of the block already shown), with the rows below them.
- **Collapse.** The rows that leave are drawn from one picture of the rows visible when the collapse starts, made before
  the model changes (the page transition snapshot, at device scale, on a device context of its own and never on the
  host's, its text through the host's text layout table), which slides up under the toggled row and fades out while the
  rows below follow it, touching its bottom edge; rows of the removed run below the viewport have no picture, so the rows
  below start from the viewport's bottom edge. The rows the picture shows are found from the row extents and the glide's
  offsets, not by walking the run, so a collapse reads and draws at most the rows a viewport shows (and one more per
  band) whatever the run's size, wherever the toggled row is scrolled; a run that ended above those rows, which only the
  published change tells, has no picture. The glide takes the picture only when the collapse glides: a collapse the
  delegate refuses, does not publish or that fails keeps nothing, and a glide in flight keeps its own picture. Without a picture (no painted frame yet, no device, the snapshot budget) the
  leaving rows go at once and the rows below still glide. A collapse near the content's end that makes the scroll offset
  clamp moves every row on screen by the clamp: that scroll is part of the change (the recorder's shift band, made in the
  same call as the collapse's band, so it never lands it, beside up to four bands in flight), so in its first frame every
  row and the picture are drawn where they were, and all glide to their places. A later toggle whose delegate scrolls the
  other way merges into the same shift, drawn from where it is. Exception: a clamp larger than the viewport (nothing of
  the old picture would stay in view) lands the change at once, with no picture.
- **Timing.** `spring.spatial`, drawn as a drawer that stops at its place: the spring's overshoot past rest (about 2 % of
  the distance) is not drawn, so expanded rows never part from the row above them and the rows below a collapse never
  slide under it. The spring's first arrival at a band's place (within half a device pixel) does not depend on the
  distance, so the time is the same whatever the row count. The glide lands one frame after the first frame that draws
  every band at rest: 333 ms (10 frames) at 30 Hz, 300 ms (18 frames) at 60 Hz, 292 ms at 144 Hz and 283 to 288 ms at
  240 Hz (`FX11`); no frame is asked after that, the landing's own repaint included. A second toggle mid-glide
  continues the rows from where they are drawn, with their velocity; a toggle at the instant of the previous one,
  before anything moved, leaves the rows where they are.
- **Drawing.** Each row is drawn at its final layout moved by its band's offset, rounded to whole device pixels, so its
  text keeps the pixel phase it has at rest; the picture moves with the rows below it. A toggle inside rows that are
  still sliding open keeps their clip and fade: a row is never drawn above the bottom edge of the row above any band
  that moves it, and its opacity is the product of the shown parts of every expansion whose new rows hold it (a
  collapse's picture, made there, likewise). A collapse of rows still fading in continues the fade they show, whatever
  the nesting (the folder's own expansion reversed, an inner folder's expansion too): the picture holds the rows at the
  alpha every band inside the run gave them, and fades from there, so its first frame draws them as they were; it then
  fades as its offset closes (for a reversed expansion, the shown part of the rows, never above the alpha they had). A row
  in motion draws its label,
  icon, badge and expander glyph with the box size it has at rest, so it lays no text out again while it slides
  ([retained text layouts](../Core/Core_PerformanceAndResources.md#retained-text-layouts)).
- **Hit testing and UI Automation** use the final layout during the glide: the glide moves pixels only.
- **Resources.** The glide holds one block (584 bytes in x64 Release), allocated at an animated toggle and freed when it lands,
  on `SetModel`, on a published change of another row count, at a toggle that lands it (above; one that changes the count
  whether published or not), when the tree or an ancestor is hidden (a hidden control is
  not ticked: the glide lands, and the tree shown again draws its rows at rest) and when the tree leaves its host; the
  picture and its device context are released with it, the picture also on the next toggle that glides and, after its device is
  lost or replaced, at the tree's next paint (nothing tells a control of a device loss at once; a glide in flight paints every frame)
  ([page transition snapshots](../Core/Core_PerformanceAndResources.md#page-transition-snapshots)).

A toggle reads the toggled item, finds it again after the change through the [lookup](#tree-item-lookup-and-model-notifications)
and reads it at its row; an animated toggle (or one while a glide is in flight) also reads the row after the item once before
the change, and an animated expansion that would glide reads the row after the item once more at the row the inserted rows
move it to. A delegate may change other rows in the same publication (an accordion that collapses another folder, a "one always
open" list that opens another): an expansion glides only when the row after the item moved down by exactly the change of the row
count, and a toggle that leaves the row count equal keeps a glide in flight only when the item showed no row of its own and the
same row follows it; any other publication lands the glide. A collapse that makes a picture reads the removed rows the viewport
shows, each into one scratch record, once to find where the run ends and once more to draw them; no other removed row is read. Nothing else is read for the motion: the rows it moves come from the model as the tree
paints them, and a row that comes into view during the glide is read and laid out as one scrolled into view would be.
Limit: a collapse cannot know before the change how many rows it removes, so a collapse whose publication also changes rows
below by another count (it opens another folder) still glides as a plain removal of the rows the count lost.

### TextField supplementary character input

Character input buffers a UTF-16 lead surrogate privately until its matching trail arrives, then inserts and publishes the complete pair as one edit. An orphan trail is consumed without changing text. Caret or selection commands, pointer input, focus changes, text replacement, text-store imports and read-only transitions cancel a pending lead; no change callback or accessibility publication exposes it alone.
`VK_PACKET` key-down/key-up and bare Shift/Ctrl/Alt/Windows modifier transitions preserve that pending lead in
TextField, editable ComboBox and RichTextEditor. Each Unicode unit's packet transition is transport rather than
an editing command. Native message and embedded dispatch preserve the same order and commit one whole scalar;
navigation/erase/undo/paste/Enter and non-trail characters retain their cancellation rules.
### Grid keyboard paging and column identity

Page Up and Page Down use the body viewport height and prepared row/group geometry, with at least one-row progress where possible. Unhandled keys return before querying the model or enumerating rows. A model refresh compares the cached column IDs; when those identities change, widths, display order and current-cell index are rebuilt for the new columns rather than retained by position.

Growing a Grid or Tree clamps its retained scroll to the new viewport. When all rows fit, the offset is zero and
the first body hit identifies the first authored row. Changed Grid header busy/sort state and Tree selection
setters request repaint from their attached host, and so does a CardPanel corner radius set to a new value (once; the
same value requests nothing). Pending content in an unrelated sibling does not retire another
control's capture or preview.

A wheel notch scrolls Grid, Tree and a multiline TextField by the lines the user chose in the mouse settings
(`SPI_GETWHEELSCROLLLINES`, 3 when it cannot be read). A window host reads it at first use and again whenever it
receives `WM_SETTINGCHANGE`; an embedded host, which receives no window messages, reads it again before each wheel event
it dispatches, so its controls always use the current setting and it still owns no timer, thread or window. "One screen at
a time" (`WHEEL_PAGESCROLL`) scrolls one page: the rows (lines) the viewport shows, as Page Down moves. A setting of 0
scrolls nothing and leaves the wheel unhandled. Grid accumulates partial deltas exactly: it keeps the unrounded offset
the wheel's deltas lead to and draws the row boundary nearest to it, so four 30-unit precision-touchpad deltas scroll
what one 120-unit notch scrolls and four opposite ones return to the starting row. A delta that moves only that target
is handled without a repaint; one that cannot move it (at either end) is unhandled. Any other change of the offset
(keys, scrollbar, reveal, a model or size change) restarts the target from the new offset. Tree steps whole notches.

Grid borrows its model. After a normal SetModel return the caller may destroy the previous model; subsequent
geometry and input use the replacement. Unexpected C++ allocation/callback failures use the
[fatal policy](../Core/Core_FailureHandling.md) and cannot return with an uninstalled replacement.
A Tree and a Grid call nothing of their model, their delegate or their row availability interface while their host
resets its interaction state (it detaches, is destroyed, replaces its root, or `ResetInteractionState` runs): a hover
fill or a selection look in flight lands there with no row worked out, and the whole control repaints.
### Tree refresh and input routing

A model refresh reconciles identities and clamps the scroll offset without moving the viewport to an unchanged focus.
It also keeps the rows in view where they were when rows were inserted or removed above the viewport: the tree looks up
once, by id, the first row its last paint drew and moves the offset by the distance that row moved, then clamps. When
that row is gone, or a wheel spring, fling, bounce or pan is moving the list, the offset is only clamped. At a reorder
drop that row is forgotten before `OnTreeReorder` when the drag carries it (the pressed row or a row under it; when
the pressed row belongs to a multiple selection, another selected row): the change published inside the call, or
before the tree's next paint, only clamps the offset. The view then does not follow the dropped rows, and the rows
after them close the gap, as at a drop of another row in view; a row the drag does not carry anchors as at any change,
so dragged rows taken from above the view leave the rows in view where they were. A row under another selected row is
not recognised as carried, and a move published after the next paint anchors on what that paint drew. An expand or
collapse the tree asked for anchors nothing. Typeahead cycles after the current row on a fresh one-character search and retains the current match as the prefix grows. A first keyboard action that selects the first row reports that selection; movement reports its final landing once. Ctrl and Shift row-selection gestures do not trigger single-click invocation. Replacing the model or delegate, or disabling single-click invocation while a row pointer gesture is armed or active, cancels that gesture and releases host capture before the next pointer release. A wheel event directed outward at a scroll extent bubbles to an enclosing scroller, including partial detents.

### Tree item lookup and model notifications

A tree finds the visible row of an item id (the focused item on each key, the selected and focused items after a model
refresh, a toggled item, the dragged row, a parent for Left) in one of two ways, and never both for one model:

- **The model's own lookup.** A model that overrides `ITreeModel::FindVisibleItemById` is asked every time. Its answer is
  authoritative and the tree keeps nothing per row, so the tree's memory stays independent of the row count.
- **The tree's id index.** A model that keeps `ITreeModel`'s default lookup (a scan that reads each row up to the match) is
  answered from an index the tree owns: every distinct visible id in ascending order with the first row that carries it,
  12 bytes per distinct visible id (an 8-byte id, a 4-byte row) in two arrays of exactly that size. A duplicated id
  therefore resolves to its first row, as the default scan does, and an id that is not a visible row to none. The index is
  built by reading every visible row once, on the first lookup after a change, and lookups then read no row. It holds
  no pointer or view into model storage. `SetModel` and the retained-cache drop release it; it is not built for more
  than 2^32 - 1 rows, where the model's lookup is used.

The tree tells the two apart on its first lookup after `SetModel`: a lookup that reaches the default implementation marks
the model as using it, also when an override delegates to it for that id. That first lookup scans the model as the default
does, up to the match; from the second lookup on a model with the default lookup is answered from the index, so an
expand or collapse whose delegate publishes the change, which finds the toggled item again after it (animated or not,
reduced motion included), reads every visible row of the model once to build it. The index is rebuilt on the next lookup after
any of these:

| Change of the visible rows | What the tree sees |
| --- | --- |
| `NotifyDataChanged`: new data, order, filter or sort, an expand or collapse the model or the application made, rows added or removed | the model revision moves |
| `SetModel`, `SetDelegate` | the model revision moves; `SetModel` also forgets which lookup the model uses |
| An expand or collapse the tree asked for (pointer, keys, double-click, UI Automation, `RequestExpandedState`) | when `OnTreeToggleExpanded` returns, the tree drops an index built before the callback, whether or not the delegate published the change; a toggle whose delegate published it builds the new index from the rows after the change when it finds the toggled item again |
| A drop (`OnTreeReorder`) | when the callback returns, the tree drops an index built before it |
| The model's visible row count differs from the index | the index is rebuilt |
| `NotifyItemPresentationChanged` | nothing: by its contract ids, order and membership are unchanged |

Every other change of the visible rows must be published with `NotifyDataChanged` before the tree next receives input
or a request, which selection, focus, scroll and accessibility reconciliation already require. Between a silent change and
its publication the index answers for the rows as they were, so a key may start from the row the focused item had. The
diagnostic verified mode (`Tree::DebugSetIdLookup(Tree::DebugIdLookup::Verified)`) compares every index answer with the
model's own default lookup, uses the model's answer and counts each difference (`Tree::DebugGetIdLookupMismatchCount`);
the `Tree` suite runs in it and requires none. `Tree::DebugIdLookup::Model` restores the model-only lookup for comparisons.

Up, Down, Home, End, Page Up and Page Down read from the model only the row that takes the focus; Left, Right, Enter and
Space also read the focused row, and Right the row after it. None reads another row when the model answers lookups
itself or the index is current. `SetFocusedItemId` looks its item up once.
### Tree row drag

`Tree::SetReorderEnabled` arms a pointer drag on a row (not the expander or the scrollbar). After the pointer moves
at least 4 DIP, the tree draws an insertion line on the top or bottom half of the row under the pointer, or highlights
the row when the pointer is in its middle and that row has children. Release calls `ITreeDelegate::OnTreeReorder`
once with the source id, the target id and `TreeDropPlace` (`Before`, `After` or `Inside`). The tree does not change
the model; the change the application publishes for the drop glides the rows in view to their new places
([Layout transitions](#layout-transitions), "Tree reorder drop"). The dragged row's own visible descendants (the
deeper rows that follow it) are never targets, so a drop cannot make a row its own ancestor. Escape and capture loss
cancel and do not call the delegate; so do disabling or hiding the tree or an ancestor, and `SetModel`.
`NotifyDataChanged` during a drag re-resolves the dragged row by id and clears the target until the next pointer move;
a removed row ends the drag. A wheel scroll during the drag
retargets the row now under the pointer, and moving within one drop zone repaints nothing. The release point
decides the drop, a second (right) button cancels, and model id 0 is an ordinary row. A click that does not travel
4 DIP selects as before, does not reorder and reports its release unhandled. Row drag is pointer-only: consumers
provide the keyboard or command equivalent. Row `iconText` in the private-use range uses the icon font; any other
icon text keeps the small UI font, as in Grid. With multi-select the drag keeps this single-source contract: see
the next section for how a press on a selected row and a drop relate to the selection.

### Tree multi-select

`Tree::SetMultiSelectEnabled(true)` opts a tree into several selected items. It is off by default. The call is silent.
Enabling starts with the selected item alone; disabling keeps the focused item if it is
selected, else the last selected one, else nothing. The selection is a `GridSelectionModel` (the class Grid uses), so
its ids, anchor and gestures are Grid's; the model stays UI-thread only.

The focused (current) item and the selection set are distinct. `GetFocusedItemId` reports the focused row, which owns
the focus ring and is where the keys start. `GetSelectedItemId` reports the primary selected member; focus-only moves
do not change it. A replacement or range gesture makes its row primary, toggling or adding a row makes that row primary,
and removing the primary chooses the last remaining selected row in visible order. A model change preserves the primary
while it remains selected, otherwise choosing the last remaining member. Ctrl+A preserves the primary, or uses the
focused row if no primary exists, falling back to the last visible row when there is no focus. `GetSelectedItemIds` returns the selection in
visible order and `IsItemSelected` tests one id; both also answer for a single-select tree (its one item, or none).
`SetSelectedItemId` selects one item alone, `SetSelectedItemIds` selects the listed ids that are visible rows (the last
listed visible row is the primary, focus and anchor) and `SetFocusedItemId` moves the focus alone; all are silent.

| Gesture (multi-select on) | Effect |
| --- | --- |
| Click | Selects the row alone; it is the anchor. |
| Ctrl+click | Toggles the row and focuses it; the touched row becomes the range anchor, including when toggled off. |
| Shift+click | Replaces the selection with the visible range from the anchor to the row, which is focused. With no anchor the focused row is one; with neither, or when the anchor is no longer a visible row, the row alone. |
| Up, Down, Home, End, Page Up, Page Down | As before for a single tree: select and focus the row reached. |
| Shift + those keys | Range from the anchor to the row reached, like Shift+click. |
| Ctrl + those keys | Moves the focus alone. |
| Left, Right | Collapse or expand the focused group and leave the selection alone, even with Shift or Ctrl held. Where they move to the parent or to the first row of an expanded group they follow the keys above (plain selects, Shift extends, Ctrl moves the focus alone). |
| Ctrl+Space | Toggles the focused row (Space alone still invokes it). The space character it sends is not typeahead. |
| Ctrl+A | Selects every visible row. The primary stays if still selected; otherwise the focused item becomes primary, or the last visible row if there is no focus. Focus stays, or moves to the first row if there is none. |
| Typeahead | Selects the match alone, as a plain key does. |
| Expander | Expands or collapses and focuses its row; the selection is untouched, even with Ctrl or Shift held. |
| Right-click | On a row of a multi-selection it keeps the selection and focuses the row, so the command applies to `GetSelectedItemIds`; on any other row it selects that row alone. |
| Double-click | Activates as before; with Ctrl or Shift held it leaves the selection alone. |

A first key on a tree with no focused item starts from the first row, which only takes the focus, so that
Ctrl+Space selects it and Shift+Down selects it and the next. Grid's current row is also independent of its selected set.
Ctrl with any movement key moves Grid focus without changing membership, Ctrl+Space toggles the focused row, and Space
toggles a checkbox in the active row. Shift movement extends selection from the anchor. In both controls Ctrl
toggles the touched row and makes it the new range anchor. A tree has no checkboxes and a focused item apart from its
selection, so it follows the list-view convention in which Ctrl with a movement key moves the focus and Ctrl+Space
toggles the focused item. Shift (range from the anchor, replacing the selection), Ctrl+click (toggle), Ctrl+A, the
right-click rule and the anchor are Grid's.

`ITreeDelegate::OnTreeSelectionChanged(id)` reports the primary selected member when nonempty membership changes;
focus-only moves use `OnTreeFocusedItemChanged(tree, id)`. `OnTreeSelectionSetChanged(ids)` reports the full membership
change (default no-op, so existing delegates compile), including an empty single-select selection. It is called once per
change after the primary callback when that callback has a member to report; `ids` is an owned copy in visible order.
The same selection is never reported twice: a click on the one selected row, Ctrl+A on a full selection, and a model
change that only moved rows notify the set not at all. State is complete before each callback, so a delegate reads the
finished selection from the tree, may change it, or may destroy the tree (nothing is touched after the call). The setters,
`SetMultiSelectEnabled` and `SetFocusedItemId` call nothing.

The selection survives what the model does to other rows. `NotifyDataChanged` and `SetModel` drop selected ids that are
no longer visible rows (removed, or hidden by a collapsed ancestor: a collapse that hides selected rows deselects
them, and expanding does not bring them back, as a single selection always behaved) and put the rest in the model's
order. A dropped focused item is cleared without a callback, as before. Scrolling changes nothing and a click after it
toggles the row under the pointer. After `NotifyDataChanged` the set holds visible rows only, and its membership tests are
linear in its size, as in Grid.

Row drag and the selection: a press with Ctrl or Shift is a selection gesture and never starts a drag. A press on a
row outside the selection selects it alone and arms the drag. A plain press on a row of a multi-selection (with
`SetReorderEnabled(true)`) keeps the selection while the pointer is down; the row takes the focus, and if the press
becomes a drag the drop names that row alone (`TreeDrop::sourceId`) and leaves the selection as it was, so a delegate
that finds the source in `GetSelectedItemIds` may apply the drop to all of them (the library moves nothing and invents
no multi-item drop). A release that never became a drag selects that row alone (one `OnTreeSelectionSetChanged`, no
second `OnTreeSelectionChanged`). Escape, capture loss, a second button, `SetModel` and a removed row cancel the drag
and leave the multi-selection intact. Without `SetReorderEnabled` a press on a selected row selects it alone at once,
as in Grid.

Painting: every selected row takes the selection roles (`selectionFill` and `selectionText`, or `selectionInactiveFill`
with text checked against its painted fill while the tree lacks focus; rainbow mode tints each selected row by its own
hash), and only the focused row shows the focus ring, even when it is not selected. Inactive Tree text prefers `text`
and Grid text prefers `selectionText` when the configured ink reaches 4.5:1 after compositing; otherwise it uses the
most contrasting neutral. High contrast retains the supplied HighlightText pair. A selected Tree focus ring contrasts
with the actual resolved row fill, including its rainbow tint.

UI Automation reports the selection set. The tree's Selection pattern reports `CanSelectMultiple` true and lists every
selected item in visible order; each selected item reports `IsSelected`; only the focused item reports
`HasKeyboardFocus`. `SelectionItem.Select` replaces the selection, `AddToSelection` adds the item (and focuses it;
adding a selected item changes nothing) and `RemoveFromSelection` removes it and leaves the focus; each goes through the
same callbacks as the gesture it stands for. `SetFocus` on an item moves the focus and leaves the selection. The events
follow WPF's rules for its selectors: a selection that became exactly one item that was not selected before raises
`ElementSelected` for it, any other change raises `ElementAddedToSelection` and `ElementRemovedFromSelection` per item,
and more than 20 changed items, or a selected item that left the tree, raise one `Selection_Invalidated` on the tree
instead; items named one by one also raise the `IsSelected` property change, and a republish that changed no
selection, or rows that only moved, raise nothing. A tree without multi-select reports what it always did, and its one
selected item raises the same events when it changes (`ElementSelected` for an item that became the selection,
`ElementRemovedFromSelection` when it is cleared), as a Grid's rows do; turning multi-select off removes the items it
drops. The events are raised with the same publish that raises focus changes (window hosts after the focus
announcement, embedded hosts from `UpdateAccessibility`). They reach a client subscribed to the window in a window whose
only semantic control is the tree as in any other: the window's root element stands for the tree, is the parent of its
items, and is where the invalidation is raised (see the collapsed semantic root and the
[selection events](UI_InputAndAccessibility.md#selection-events) in Input and accessibility).

### Grid focus, selection and inspection

Grid focus is a stable row identity independent of selected membership. The focused row draws a focus ring of its own,
selected or not, while keyboard focus is visible (always in high contrast while the grid has focus), with Tree's ring
metrics and contrast rule. `RequestFocusRow`, Ctrl with any movement key (Up, Down, Home, End, Page Up, Page Down) and
UIA `SetFocus` move focus without selecting a row or changing the range anchor. `RequestFocusCell(row, column)` also makes
that column current and reveals it horizontally; Ctrl+Left and Ctrl+Right choose the current column in display order,
mirrored in RTL (a one-column grid leaves both keys unhandled), and once the keyboard chose a column the focused row
also outlines its cell until the next click or a new model. None
of these alters selection or anchor. `GetFocusedRowId` names the focused row. A selection the application publishes
(`GetSelectionModel()` then `NotifyDataChanged`) leaves the focus as it is, so a focus the application cleared stays
cleared and publication raises no focused-row callback; `SetSelectedRowIds` silently selects the listed visible rows and
makes the last one the focused row and the anchor. The keys start from the focused row, else from the last selected row,
else from the first row. A normal row gesture replaces membership and moves the anchor to that row; Shift extends from the anchor;
Ctrl toggles the touched row and moves the anchor there, even when it toggles the row off. Ctrl+Shift, with a click or a
movement key, follows the Windows list convention: it adds the visible rows from the anchor to the row (the rows of
collapsed groups are not visible and are skipped) to the selection, focuses that row and keeps the anchor; an anchor
that is no longer a visible row adds the row alone and anchors there, and with no anchor it toggles as Ctrl does. Only
the rows that joined raise `ElementAddedToSelection`. Ctrl+Space toggles the focused
row. Ctrl+A selects all visible rows and focuses the final row in visible order. A single-selection Grid permits an
empty selection through Ctrl+Space or UIA removal. UIA AddToSelection is idempotent for an already selected row and
preserves the current anchor; in single-selection mode it refuses to add another row while one is selected.

When every row is hidden by collapsed groups, the first group header is the implicit keyboard position.
Unmodified Home and Down acknowledge that header without selecting a hidden row. The logical expand arrow
(Right in LTR, Left in RTL), Enter and Space MUST request expansion of that first group through the ordinary
group delegate and callback-lifetime guards. Other groups remain collapsed. Unrelated or modified keys retain
their ordinary admission rules; no visible row is fabricated to escape the collapsed state.

Selection callbacks report membership changes and focused-row callbacks report focus changes. State is committed before
callbacks; callers stop if callback reentrancy retires the Grid or replaces its model or delegate. A callback that
refreshes the model or changes any control's layout does not end the gesture: its remaining reports, reveal, context
menu, checkbox toggle, group restoration and UIA result follow, with rows re-resolved by stable id (see
[the architecture contract](../Core/Core_Architecture.md)). The same holds for Tree. Model reconciliation drops rows that
are no longer visible and clears an anchor whose row left the visible model. UIA focus and selection operations do not
activate rows.

Only the left button holds a gesture of the Grid: the drag of a column's edge or of a scroll thumb, a header press and
a header reorder drag. Releasing the right button during one does nothing to it and leaves its capture alone, and
`OnMouseUp` returns false; the gesture goes on to the left button's release, unless a lost capture or a change of the model
ends it first. A gesture whose left release never came ends as a lost capture ends it: at the right button's release when
`MK_LBUTTON` is not among its keys, and at a pointer move without `MK_LBUTTON` when no capture carries the gesture any
more. The right press itself keeps its own meaning: over a row it selects the row and asks for its context
menu, also during a gesture, and a menu that takes the capture ends the gesture.

Ctrl+C copies the selected rows in visible selection order and columns in displayed order. Fields containing quotes,
tabs or line breaks use quoted TSV syntax and embedded quotes are doubled; all other Unicode values are preserved. With
nothing selected Ctrl+C is left unhandled and the clipboard keeps what it holds. The grid binds no key to full-value
inspection, since F1 is the application's Help: `InspectFocusedCell` reveals the focused row's cell in the current
column and opens the persistent, scrollable inspection surface on its full value, and returns false when nothing is
inspected (no focused visible row, no column, an empty value, or a grid outside a host). `IsFocusedCellClipped` reports
whether that cell draws less than its whole value, so that an application offers an Inspect command (typically in its
context menu, which a touch press-and-hold also opens) only when it helps. A touch double-tap activates its row, as a
double-click does. After a selection callback, activation resolves the touched stable row again, and a checkbox double-
click resolves a nonempty column ID again. Removing that row or column, or replacing the model, cancels the action.
Unnamed columns retain their ordinal contract. Group collapse reports
any replacement focus through the focused-row callback and stops when that callback retires the Grid.
RTL mirrors column geometry, adornments, keyboard left/right behavior and horizontal
scrollbar direction; offscreen cell focus reveals the cell using the same logical scroll offset.

### Grid data caches

A Grid reads its model's groups and column descriptions once per data revision and answers painting, geometry, hit
testing and keyboard navigation from those copies. The model rule is the one the Grid has always stated: the application
calls `NotifyDataChanged` after it changes the model. Which notification makes the Grid read what again:

| Change | Notification | Read again |
| --- | --- | --- |
| Rows (count, order, stable ids), groups (count, ranges, order, titles, collapsed state), column descriptions (ids, titles, widths, kinds, alignment), a sort or a filter the application applied | `NotifyDataChanged` | groups and columns, at their next use |
| Another model, or the same one again | `SetModel` (the old model's copies are released at once) | groups and columns |
| Another delegate | `SetDelegate` | groups and columns |
| A group toggle the Grid asked for: a header click, the collapse or expand key, `ApplyGroupLayout` | none: after each `OnGridGroupToggled` the Grid reads the groups again, whether or not the delegate published the toggle | groups |
| A column layout | `ApplyColumnLayout` | columns |
| A row, group or column count that differs from the copy | none: a safety net, not a substitute for the notification | the copy of that count's data |
| Cell values and row styles | none: never copied, every paint asks the model | nothing |
| DPI, typography, density, flow direction, bounds, scroll, sort glyph (`SetSortSpec`) | none: the copies hold model data and integer offsets; geometry is computed from them at use | nothing |

A change to groups or columns that is not published shows the previous ones until the next notification. Diagnostics
builds verify the rule: under `Grid::DebugSetDataPathVerification` every cached group layout and column description,
and every row top, hit row, keyboard target, Shift range, membership answer and selection report derived from them, is
computed again the uncached way and compared; a mismatch is counted and logged, and `Fatal` ends the process through the
[failure policy](../Core/Core_FailureHandling.md). The Grid suite runs `Fatal`, so a model or a cache that breaks the rule
fails a test instead of painting stale rows.

Asking the model for cell values allocates nothing of the Grid's own (plan item `W10.1`): a paint and a pointer move
hand `GetCellData` a `GridCellData` that lives on their own stack, never inside the Grid (a callback may destroy the
Grid and still write the cell it was handed), but whose string buffers the Grid reuses: they are moved into the cell
when the paint or the move starts and, while the Grid lives, emptied and moved back when it ends (no text kept, the icon
bitmap released). The cell is reset before each call (every field at its default, the strings empty but keeping their
capacity), and a paint collects the rows and headers in view into a list it reuses. A model that assigns into the cell's
strings therefore allocates only while they grow. The buffers keep the largest capacity a cell's text, icon text, badge
and tooltip have needed (one cell of a million characters keeps about 2 MB) until the Grid is hidden, leaves its host or
gets a model (`SetModel`), which release them. A move over a cell that has a tooltip (its tooltip text, or its text when
the row clips it) hands that text to the host's tooltip with its storage, on every move, whether or not the tooltip
changes (the host takes the string by value, and the tooltip follows the pointer): such a move may allocate (the
tooltip's own work, and that buffer again at the next query); a move over a cell with no tooltip does not. A model callback that re-enters the
Grid gets a cell whose buffers are its own, and a list of its own.

A pointer move or leave that changes only the hovered row (or the hovered cell within a row) repaints the row left and
the row entered, each clipped to the body, and nothing else of the view; a change of the header's hover, a scrollbar's
hot part or the tooltip repaints the whole Grid, and so does a move onto a cell whose column no longer resolves (the
model dropped it without `NotifyDataChanged`): the row stays hovered and shows no tooltip. Everything a row draws (its
fill, separator, cells and focus ring) lies inside its rectangle clipped to the body; multiline cell text, whose stacked
marks may reach past the cell's insets, is clipped to its row in every paint. A partial paint is a paint of a region
rectangle that leaves out part of what can be seen of the Grid: of the part its ancestors' clips (a `ScrollPanel`'s
viewport, a render-effect clip) and the view leave visible, mapped and snapped to device pixels as the Grid's own
invalidation is. A region rectangle that holds all of that part (the Grid's own invalidation under a viewport that cuts
it) paints the Grid whole. A partial paint draws only the header and the rows and group headers its clip meets, and
asks the model only for those rows (plus the hovered cell's own query of the move). The clip is the rows' rectangles
snapped outward to device pixels: with rows on whole pixels it meets the two rows of a hover change only, and with rows
between pixels (120 or 150 %, or a fractional scroll offset) also a neighbour on each side that shares a pixel row with
them, so such a hover asks for at most the columns in view times four rows, plus the move's own queries of the hovered
cell. The bookkeeping of the last whole paint stands until the next one: such a paint keeps every retained cell layout
and glyph run and emits no paint statistics of its own, and it keeps the motion loop going until the next tick. It keeps
the Grid's answer whether an animated cell is shown and only adds to it (a drawn animated cell sets it; no scroll of the
Grid or of its viewport is a region paint, so none takes an animated cell out of view): the tick asks the model about the
visible cells only when no paint or tick has found the answer yet. A whole paint
starts a text generation, sweeps and counts the animated cells as before. The frame verifier's reference paint and its
repaint of a differing frame do none of this bookkeeping, whatever they cover.

The row hover moves (W5.4, `spring.micro`, about 220 ms): the row that gains the hover fades its hover look in and the row
that loses it fades it out, each a progress from 0 to 1 in one of four slots of the Grid's motion block with the row's
stable id (`GetStableRowId`, the row's index for a model that does not override it), never its index. Four slots hold the
row entered and about three rows still fading out when the pointer enters a new row every few frames; a change that finds
them busy lands the fill nearest its landing, which repaints its row once, so the block never grows and a frame allocates
nothing. A row the pointer returns to continues from the fill it shows, with its velocity. Only the row's fill moves, in
the standard look (the fill blended toward `hoverFill`) and in the folder view (`hoverFill` over a row with no tone), and
so do the colours drawn from that fill on a row that is not selected: a marquee's track and a swatch's border and
translucent fill; the text, icons, badges, checkboxes, separators and focus ring keep their resting colours, as none of
them follows the hover outside rainbow mode. A selected row shows its selection: a fade under it goes on unseen and lands
at its time, and a row unselected while its fill moves shows the fill of that instant and goes on. In rainbow mode, where
a rainbow row's text follows its fill, the hover lands at once, and so it does in High Contrast ("No color between two
system colors"). The change
lands at once under `Remove`, before the first paint, without a host, on a Grid disabled or hidden, and while the
host resets its interaction state, with one landing per row whose hover changed. A row entered that is not Ready (pending
or failed) or whose hovered cell does not resolve shows its hover at once, and so does a row left that is not Ready: no
fade reads its cells. What the move asks the model is unchanged in cells (the hovered cell's own query); it learns a row's
id by `GetStableRowId`, which reads no cell: the row entered's, and the row left's unless it is the row whose fill fades
in (a row left is asked `GetRowRun` first when the model reports row states). An application's model is asked for the
cells of a hovered row at each frame of its fade, as a scroll asks for the rows in view at each frame: each frame repaints
the rows of the moving fills alone, as a hover change does, the landing frame included, and asks the model for those rows'
cells alone, then asks no tick. A fill asks for frames only while the last paint drew it; one the last paint did not draw
(its row out of view, selected, or moved away) asks one tick at its settle, which lands it unseen. A scroll keeps each
fade with its row id; a change the model publishes (`NotifyDataChanged`: a sort, a filter, an insert, a reorder) lands the
fill fading in, since the hovered row keeps its index, and the fills fading out go on with their ids on the rows the next
paint finds them on; a group collapsed or expanded, a touch pan and a new model land the fill fading in with the hover
they clear (a new model lands them all). At rest the Grid holds no byte more: the slots live in the motion block, which
goes once every field rests. On a Grid of 1280x720 (four columns, rows of 20 DIP), a move from one row to the next
repaints 50,720 pixels and asks for 8 cells on each of 16 frames over 250 ms (811,520 pixels and 128 cells in all) where
it did so once; the move itself asks for the hovered cell, as before.

The row selection look moves (W5.4, `spring.micro`, about 220 ms), decided as the Tree's ("Tree row selection"): each row
in view whose selection changes moves its look in or out, a progress from 0 (unselected) to 1 (selected) in one of four
slots of the Grid's motion block with the row's stable id, and every colour the selection changes moves with that one
progress: in the standard look and the folder view, the row's fill, its text and captions, a spinner's glyph, a
marquee's track and band, an icon glyph, a checkbox's fill, border and check, a swatch's fill and border, a badge's fill
and text, and the focus ring and the current cell's ring, whose colour depends on the selection. A bitmap
icon and the separators do not change with the selection. A hovered row that is clicked moves from its look with its
hover fill where that fill stands, while the fill may still move under it; at 0 and at 1 the row draws exactly its
resting look, so a selected row at rest shows its selection whatever its hover. The change is compared over the rows in
view, never over the whole selection, and copies nothing: before it, the Grid records on the change's own stack the rows
around the view (the rows in view and one more on each side, at most 128), each Ready row's stable id (one
`GetStableRowId` per row) and whether it was selected; after it, it compares the recorded rows in view at the scroll the
change made, and the focused row (an arrow key reveals its row after the selection callbacks, where the Tree has already
scrolled), up to the fifth row that changed. Single and multiple selection are compared the same way (the Tree compares a
single selection's two rows). A change of more rows than slots (a range, select all, a selection the application sets),
a view of more rows than the record, High Contrast (system colours, between which no colour lies), rainbow mode,
`Remove`, before the first paint, without a host, on a Grid disabled or hidden, while the host resets its interaction
state, a change of selection mode, a new model and a change the model publishes or a group shown or hidden land every look
at once. A row out of view, a row the scroll brought in from beyond the record and a row that is not Ready (pending or
failed) take their look at once and are never read for the fade. What a selection change asks the model in cells is
unchanged; it asks one id more per Ready row around the view (36 on a Grid of 1280x720 with rows of 20 DIP). The first
frame repaints the whole Grid, as a selection change did before; each later frame repaints the rows whose look moves
alone and asks the model for those rows' cells, as the hover fade's frames do: a click from one row to the next repaints
50,720 pixels and asks for 8 cells on each of 15 frames. Its UI Automation selection events are raised at the change,
never at a frame or at the landing. At rest the Grid holds no byte more.

The header draws in this order: its fill, then each column header's fill, separator and title, then the line along its
bottom edge (the Grid surface's header border, one hairline of the Grid's hairline width at the header's snapped bottom
edge, over the whole header width). The line comes last, so it shows under every column header and beyond the last
column, whatever fill a column header takes (plain, hovered, pressed, being dragged or being resized); the vertical
separators between column headers end at it. It moves nothing: the header's height, the first row's top, the hit areas and
the UI Automation rectangles do not depend on it. A paint whose clip misses the header draws none of it, the line included,
and a paint of the region of one column header leaves the line whole.

Rows have one height, so a row's top is its index less the rows of collapsed groups before it, times the row height,
plus the group headers above it: the copy keeps the collapsed rows before each group, and a top, a visible ordinal and
the row at an ordinal are binary searches over the groups. The vertical arithmetic (a row's top, the body height, the
rows and headers in a viewport, the row at a point, Page Up and Page Down, bringing a row into view, the clamped,
aligned and resting scroll offsets) goes through the private [list extents](../Core/Core_PerformanceAndResources.md)
the `Tree` uses (plan item `W10.1`): one item per visible row or group header, one default extent, the row height, and
an exception per header only when the header height differs. The Grid keeps these extents beside its group copy and
builds them again, at a cost in groups, when the groups, the row count or a row or header height change
(`lists.gridRowExtentsBuilds`); an ungrouped Grid holds none. Arrow keys, Home, End, Page Up and Page Down, the nearest
visible row after a collapse and hit testing list no rows and allocate nothing; a Shift range lists only the rows it
selects, Ctrl+Shift the rows it adds. Stable ids name one row each: a range ends at the model's row for the anchor's id.
The copies are O(groups) and O(columns), never O(rows). `GridSelectionModel::GetEpoch` moves exactly when the ordered
selection changes, so a gesture reports a selection change by comparing epochs instead of copying the selection;
`AssignInOrder` and `SetSelectedRowIds` answer membership through an ascending copy behind a table of bits, as a hash set
did (repeated ids once, ids no visible row has never). A steady frame collects no groups and asks the model for no column
description; after a select-all a Down key or a click allocates nothing, except the two one-id buffers the selection's
give-back rule ([performance and resources](../Core/Core_PerformanceAndResources.md)) takes for the gesture that
replaces it. The retained-cache registry drops both copies, so the incremental-versus-fresh oracle covers them.

### Grid asynchronous rows

Status: implemented (performance and motion plan W10.3) for the `Grid`; the `Tree`'s asynchronous rows are the next
section. `DXUI_HAS_ASYNC_MODELS` marks headers with `ModelRowState` (`Ready`, `Pending`, `Failed`), `ModelRowRun` and
`IGridRowAvailability`. A Grid model that also derives from `IGridRowAvailability` reports which rows it has; the Grid
finds it once, in `SetModel`, and a model that does not derive from it makes exactly the calls it made before.

- **Identity stays synchronous.** A row that is not Ready keeps its identity: its stable id, the counts, the groups and
  the columns are read as always. Hit testing, selection, ranges, select-all, keyboard navigation and focus are
  unchanged for it. Its content is never read: no `GetCellData` and no `GetRowStyle`, by the paint, by the Grid's other
  readers (hover, tooltips, the clipboard, inspection, metrics) or by UI Automation
  ([UI_InputAndAccessibility.md](UI_InputAndAccessibility.md)). Every reader asks `GetRowRun` once per run of rows that
  share a state, never once per row. `GetRowRun` and `RequestRows` are called on the owner thread, never block, throw
  or call back into the Grid; a row reported Ready stays readable until control returns to the application's message
  loop or the model publishes a change.
- **Placeholder.** A Pending row draws its fill, separators, selection, hover and focus, and in each cell a
  placeholder bar instead of content: 8 DIP high with a 4 DIP radius, in the cell's content rectangle, from the leading
  edge of the column's alignment (mirrored right to left), 40 to 85 % of the content width chosen by a hash of the row
  id and the column, so a row always draws the same bars; a checkbox column draws a 12 DIP rounded square. Its colour
  is opaque: the row's text over the row's opaque fill at 10 % (12 % in a dark theme, 25 % on a selected row). High
  Contrast draws no fill but an outline in the row's own role (the row's text on a selected row, else `disabledText`).
  No bar is drawn before the pending episode is 150 ms old, so rows that arrive quickly show no placeholder at all;
  data that arrives is never delayed.
- **Failed row.** A Failed row draws its fill, its row separator, selection, hover and focus, and, instead of bars
  (a bar says that content is coming), its failed-state text (`SetFailedStateText`, default "Unavailable") as one text
  for the whole row: in the Grid's cell font, from the leading edge of the visible columns' extent clipped to the body,
  inset 8 DIP on each side as a cell's content, vertically centred in the row, one line ended by an ellipsis at the
  trailing edge of that extent. Right to left, it starts at the right edge and reads right to left. The text crosses
  the cells, so a Failed row draws no column separators. Its colour is `errorText`, or the row's own text on a selected
  row (the selection's text); High Contrast uses the same roles (`errorText`, the selection's text). Where `errorText`
  would not reach 4.5:1 over the row's painted fill, the row's own text is drawn instead (measured: the hovered row of
  the light default theme, `BF0000` over `B4D6F0` at 4.27:1, draws the row's text). The text is drawn from the
  first paint that meets the row, with no grace, and never pulses. Its layout is made once and kept by the Grid,
  renewed when the text, the theme's format, the DPI or the extent's height changes, or when the width no longer fits
  the text; a frame with failed rows in view allocates nothing for it.
- **Pulse.** A Pending row's bars pulse slowly on the `curve.loop` period (2,000 ms): full opacity at the instant
  the bars show, half at mid-period, full again, as `1 - 0.5 * (1 - cos(2 pi phase)) / 2`; every bar of the Grid is
  in one phase, and a row that becomes pending later joins it. The pulse advances in steps of 50 ms, each a deadline
  of the motion schedule and never a frame: a step repaints the rows that show pulsing bars and nothing else, reads
  no cell and no row style, calls the model for nothing, allocates nothing and changes nothing for UI Automation.
  A Failed row has no bar and asks for no step. Under reduced motion every bar stays at full opacity and no step is
  asked. A Grid that is hidden, out of its host or in a window that is not seen asks no step.
- **Requests.** When a pending row it painted lies outside its last want, the Grid calls `RequestRows` for the rows in
  view with one viewport of overscan on each side; each want replaces every earlier one. A want is one range in the
  model's row order, from the first row in view to the last: the rows of a collapsed group that lies between two groups
  in view are inside it although none is shown, so a want can be far larger than the view. The Grid does not ask again
  for a pending row inside its last want; the model may load a want in the order it likes and answer in several calls.
  While the list moves fast the want is held until the scroll has rested 50 ms. A Grid hidden while it is still in its
  host sends one empty want (count 0). Removed from its host, moved to another host or torn down with its host, it
  calls nothing on its model and forgets its want; the model keeps the last want until the Grid asks again, which it
  does at its first paint in a host that meets a pending row. Nothing is sent to a replaced model. Each want carries a
  generation, `GetRowRequestGeneration()`, which moves with every model assignment and published data change.
- **Arrival.** The model answers later, never from inside `RequestRows`, with `Grid::NotifyRowStatesChanged(firstRow,
  count, generation)`: the Grid repaints only those of the rows in view, each repaint declared for UI Automation, and
  reads nothing. Every accepted arrival of at least one row marks the Grid's name, so the next publication re-reads it
  from the previous generation, including the rows it publishes outside the view (selected rows, rows a client asked
  for), which are never left published with their old state. The call returns false and
  does nothing for another generation, for a model that is not an `IGridRowAvailability`, and from a thread other than
  the one that assigned the model (refused with `ERROR_INVALID_THREAD_ID` and reported). The same call reports rows
  that failed or went back to pending.
- **Interaction.** A hovered pending row draws hover but shows no tooltip, also when it arrives under the pointer (the
  next pointer move shows it). A tooltip does not outlive its row's content: a notice whose range holds the hovered row
  begins the tooltip's hide, and one whose range holds the focused row of a focused Grid ends a keyboard inspection
  (`InspectFocusedCell`); a notice whose range holds neither leaves them. A press on it selects and focuses it and
  reads no cell, so it is never a checkbox press; a double-click activates it; `ToggleCheckboxCell` and the checkbox
  key refuse it. Ctrl+C with any selected row pending or failed is refused: the key stays unhandled, the clipboard
  keeps what it has, and nothing is requested. `InspectFocusedCell` and `IsFocusedCellClipped` answer false for it,
  `GetCellLayoutMetrics` gives the metrics of an empty text cell, and `GetVisibleWorkMetrics` counts its cells in
  `visiblePendingCellCount` (and in `visibleCellCount`, in no other count). The animation probe skips pending rows, so
  a Grid resting on them asks for no frame beyond its pulse steps. The debug visual states of a row and a cell report `pending`, `failed` and the placeholder's colours.
  For a Failed row these are still the colours of the bars it no longer draws; its text's colour is not reported there.
- **Cost.** The asynchronous-row state lives in one block allocated only for a model that is an `IGridRowAvailability`:
  any other Grid grows by one pointer. Work counters `lists.gridRowRuns`, `gridRowRequests`, `gridRowArrivals`,
  `gridStaleArrivals`, `gridPlaceholderCells` and `failedRowTexts` (the failed rows' texts drawn, shared with the Tree)
  count the work.

### Tree asynchronous rows

`ITreeRowAvailability` is the Tree's `IGridRowAvailability` (plan W10.3), addressed by visible index as `ITreeModel`
addresses rows. A Tree finds it once, in `SetModel`; a Tree whose model is not one allocates nothing for it and makes no
call per row.

- **Identity and content.** A row the model reports Pending or Failed is still read with `GetVisibleItem`: its `id`,
  `parentId`, `depth`, `hasChildren` and `expanded` are used as for any row. Its `text`, `iconText`, `badgeText`,
  `badgeTone`, `badgeIsDot` and `tooltipText` are dropped right after the read and used by no reader. Paint asks
  `GetRowRun` once per run of rows in view that share a state, a frame of an expansion's glide included; a count beyond
  the rows asked for is cut to them, there and in the UI Automation record.
- **Placeholder and pulse.** The row's fill, focus ring and chevron are drawn as for any row; in a Pending row's text
  rectangle one pill 8 DIP high, 60 % of the rectangle wide (at most 160 DIP), from the leading edge, in the Grid's
  placeholder style (`ResolveGridPlaceholderVisualStyle`). The episode, its 150 ms grace and the pulse (50 ms steps over
  `curve.loop`, depth 0.5, none under reduced motion) are the Grid's, from the shared `PlaceholderPulseOpacity`; a pulse
  step repaints only the pending rows' rectangles. A paint that meets no pending row ends the episode: the step already
  asked may wake the Tree once more, which then repaints and asks nothing.
- **Failed row.** A Failed row draws no pill: in its text rectangle (the label's place, after the indentation and the
  chevron) it draws its failed-state text (`SetFailedStateText`, default "Unavailable") in the label's font, from the
  leading edge, vertically centred, one line ended by an ellipsis at the rectangle's trailing edge, mirrored and read
  right to left in a right-to-left Tree. Its colour is the Grid's failed-row colour: `errorText`, the selection's text
  on a selected row, the row's own text where `errorText` would not reach 4.5:1 over the row's painted fill; High
  Contrast uses the same roles. It is drawn from the first paint, with no grace, never pulses and asks for no step; a
  collapse's picture draws it as the live paint does. Its layout is made once and kept by the Tree, renewed when the
  text, the theme's format, the DPI or the rectangle's height changes, or when a width no longer fits the text; a
  frame with failed rows in view allocates nothing for it.
- **Wants.** When a pending row painted lies outside the last want (or its generation is gone), the Tree sends the rows in
  view with one viewport of rows before and after. A want counts visible rows, so the children of a collapsed node are
  never inside one (the Grid's want across a collapsed group has no counterpart here). A hidden Tree sends one empty
  want; removed from its host, moved or torn down with it, it calls nothing on its model and forgets its want (the
  model keeps the last one until the Tree asks again). There is no held want during a fast scroll (the Grid's 50 ms
  rest).
- **Arrivals.** `Tree::NotifyRowStatesChanged(firstVisibleIndex, count, generation)` is taken only on the thread that
  assigned the model and for the current generation (`GetRowRequestGeneration`, moved by `SetModel`, `SetDelegate` and
  `NotifyDataChanged`); it reads no row and drops the Tree's text-measurement caches. Every accepted arrival of at least
  one row marks the Tree's name, so the next publication re-reads it from the previous generation: the Tree publishes
  every visible row of its model, not the viewport's, so a row that changed state out of view is never left published
  with its old state. Only an arrival that meets the rows in view (laid from the scroll offset; during an expansion's
  glide, any arrival) repaints the Tree, with an invalidation declared for UI Automation; an arrival out of view repaints
  nothing. The focused row of a focused Tree announces its change of state by its Name change alone. A model that also
  supplies prepared accessibility rows is published from that source alone, state text included: the Tree adds none and
  raises no such Name change (`UI_InputAndAccessibility.md`, the Tree's row availability).
- **Readers.** Hit testing, selection, keyboard navigation, focus, expand and collapse, and reorder drags use identity only
  and treat the row as any row. Hovering it shows no tooltip; a notice whose range holds the hovered row begins the
  tooltip's hide, and the row, ready again, shows its tooltip at the next pointer move. Type-ahead skips it without
  reading it.
  `GetItemLayoutMetrics` and `DebugGetRowVisualState` describe its structure alone (no icon, no badge). A collapse's
  ghost draws it as the live paint drew it at that instant: no bar within the grace, then the bar at the pulse's
  opacity. The Tree has no copy command, so there is nothing to refuse.
- **Expanding a node whose children are pending.** The Tree invents no row. The model publishes one child row of its own,
  reports it Pending and replaces it, with `NotifyDataChanged`, when the children arrive; focus, selection and the first
  row in view are kept by id, as for any data change.
- **Cost.** Work counters `lists.treeRowRuns`, `treeRowRequests`, `treeRowArrivals`, `treeStaleArrivals`,
  `treePlaceholderRows` (pending rows' pills), `failedRowTexts` and `treeRowContentReads` (rows whose content a paint,
  tooltip or type-ahead used) count the work.

### Localized built-in text

Consumers supply owned per-instance strings through `ComboBox::SetNoMatchesText`,
`Tree::SetEmptyStateText`, and the existing `Grid::SetEmptyStateText`. Empty overrides restore
English defaults (No matches / No data). ComboBox remeasures an open empty-result popup when
its string changes; Tree/Grid invalidate their empty view. String updates do not alter selection,
query text, focus or callbacks. DxUi does not load consumer numeric resource IDs or cache a
process-global language. Each product/module provides its current translated strings.
`Grid::SetPendingStateText` sets the accessible status of the rows its model reports Pending
([Grid asynchronous rows](#grid-asynchronous-rows)); empty restores the English default (Loading).
`Grid::SetFailedStateText` does the same for the rows reported Failed; empty restores the English
default (Unavailable).

## Intended rich-text editor contract

The [owned Unicode rich-text editor plan](../Plans/Done/RichTextEditor_2026-10-17.md)
tracks the retained RichTextEditor v0 preview now implemented in the library and
catalog. It is bounded to the existing 64 Ki UTF-16/128-history model, with D2d
shared native/embedded source TSF/IME/UIA adapters. Full rich-text/Markdown and
real OS/AT qualification remain pending; prototype evidence alone never
qualifies DxUi behavior.

The intended control owns source revisions, structured rich projections, edits,
selection and history; its source/formatted/read-only views preserve unchanged
Markdown bytes and unsupported content. It uses public DirectWrite/Direct2D and
existing host services without a hidden Microsoft editing/layout engine. Native
and embedded text/geometry/accessibility contracts, themes/DPI, cancellation,
read-only/disabled state and control lifetime remain mandatory. Embedded hosting
adds no private HWND/device/swap chain/worker/timer, and composition performs no
layout/raster/allocation/I/O/wait. Application persistence and assets stay app-owned.

Before full rich-text support is published, migrate canonical source/tests once, pin parsing and
extension conformance contracts, populate catalog/gallery/design-system/docs,
and close the native/embedded/platform/resource/performance gates. Consumer pin
and product adoption remain separate from library implementation.

## Implemented bounded rich-text preparation core

The reusable v0 source now belongs to DxUi: RichDocument.h, RichMarkdown.h and
RichTextLayout.h in include/DxUi and DxUi.RichDocument/RichMarkdownProjection/
RichTextLayout.cpp in src/Controls. The [core guide](../../docs/rich-text.md)
records exact API/limits. This additive preparation API is distinct from the
retained RichTextEditor preview above; it remains independently usable without a host.

The source model must preserve Unicode scalar/CRLF boundaries, immutable shared
snapshots, transactional selection/history and failure atomicity. Piece-aware
boundary/slice/edit operations must not flatten complete old/new source text.

Logical rich navigation and mouse hit stops use the shared Unicode 17.0.0 default
extended grapheme service. Prepared layout computes those stops in one forward
pass; glyph shaping and explicit ACP caret/range geometry remain DirectWrite
operations. Source edits and text services may retain valid scalar/CRLF offsets
inside an element. This does not qualify visual bidi/word navigation or physical
IME/assistive-technology behavior. Password mask indexing uses the same forward
walker rather than repeatedly recovering the entire preceding context.

PreparedLayout::DeletionRange validates its display offset and readiness, returns
the complete containing grapheme for an interior ACP, and uses the existing
prepared stops without allocation. Clear retires this query along with geometry.
At exact boundaries, backwards/forwards deletion chooses the ordinary neighbor;
an empty edge yields an empty range. Explicit source-range replacement remains
independent of this collapsed keyboard policy.
Immutable storage is a persistent B+ piece tree with maximum fanout 32 and at
least 16 entries per non-root node. Exclusive cumulative ends index pieces and
subtrees. Offset lookup is O(log P) for P pieces; a slice of K intersecting pieces
visits O(log P + K) entries. Edits copy boundary paths, share untouched subtrees,
skip fully removed middle subtrees, coalesce rewritten contiguous buffer slices
and rebalance before publication. Only the final root may collapse height.
No per-read cache or mutable shared index is retained. Worker reads use a captured
immutable snapshot, not a concurrent call into a mutating Document.
`Document::ReplaceWholeText(text, selection)` accepts complete service text but
records only the scalar/CRLF-safe changed interval, sharing untouched source
pieces. It MUST use the same interval comparison as transient preview updates,
with ordinary one-transaction undo/redo semantics and exact supplied selection.
Equal content MUST preserve source identity/revision/history and acknowledge
selection without allocating source/history storage. Checked invalid-input and capacity
refusals MUST leave source, selection, revision and both histories unchanged. Unexpected C++ allocation
exceptions enter host fatal diagnostics.
Notifying RichTextEditor service imports MUST use this localized recording path;
preview/cancel imports retain transient semantics. Other controls keep their
existing adapters. Comparison of bounded complete text remains indivisible;
this is not a large-file or total constant-time claim.
Validate future selections against the virtual old-prefix/insertion/old-suffix
before allocating source storage/history, including a newly joined CRLF. A
same-content replacement only acknowledges its exact valid selection; it allocates
no source/history, advances no revision and preserves undo/redo. Stage every
changed tree and required history copy before publishing. Checked admission
refusals preserve state; unexpected C++ allocation exceptions during replacement,
transient replacement, reset, undo or redo enter host fatal diagnostics.
An active changed transient preview keeps history entries but makes undo and redo
unavailable until its entry source is restored. A recorded edit that supersedes
the preview records the entry source, not uncommitted preview text, for undo.
Document source-taking operations borrow std::wstring_view synchronously and
copy changed source into immutable owned buffers before returning. Recognize
valid no-ops before creating owning strings or staging history. This avoids
Debug iterator-proxy allocations from string moves and unnecessary default
history containers. Never retain the caller's view.
Default, moved-from and fully deleted snapshots behave as empty queryable values.
ChangedRangeFrom reports an unchanged source, a tracked conservative replacement
interval or a whole-source fallback. Both coordinate spaces preserve scalar/CRLF
slice boundaries, including CRLF newly joined by replacement. Tracked intervals
can contain unchanged context. Immutable revision metadata retains a 32-edit
active page and at most three sealed numeric pages: the latest 96 edits are
always available, with at most 128 retained. Undo/redo and copied-document
branches resolve a bounded common ancestor; reset and missing history fall back.
Transient previews carry edit metadata without creating undo/redo or retaining
intermediate preview buffers. Queries allocate nothing and mutate no cache.
Whole-text transient input must be validated, then narrowed by common prefix/
suffix to a source replacement with scalar/CRLF-safe boundaries. Compare shared
fragments without flattening old source; reuse untouched buffers and tree paths.
Same-content previews acknowledge selection without allocating source/history or
advancing source revision. No caller view is retained after the call.
Stage source, revision metadata and history before publication; failed metadata
allocation or page rollover preserves all state and reports no phantom change.
Current storage is bounded at 64 Ki UTF-16 units/128 history items. The earlier
projection-block checkpoint did not establish incremental geometry, host scheduling
or large-file acceptance. The guarded retained-geometry candidate below is now
connected to both hosting modes; its remaining qualification is explicit.

PreparedProjection prepares the same v0 grammar as Project in immutable physical
source-line blocks, including CR/LF/CRLF endings. Source/display prefixes index
local coordinates; every source ACP, display unit and both source affinities must
match the canonical flat projection exactly. Adjacent equivalent styles coalesce
to the same flat runs. Local block revisions are zero; the service's revision and
mode identify the complete preparation. Source identity matters independently of
the caller's numeric revision, including copied-document sibling branches.
Tracked changes widen to complete old physical lines plus a neighbor on each side;
unchanged outer payloads remain shared. Reset/missing ancestry/mode changes rebuild
the complete bounded source. Two empty sources may remain semantically unchanged
across unrelated identities. Adjacent equal physical lines may share one immutable
payload. Preparation statistics count processed/reused block slots and the widened
source slice, not individual parser calls or timing acceptance.

Tracked edits may reuse a proven unchanged closed Markdown root and its complete source-correlated subtree; prefix roots require an unchanged document-owned separator, and shifted suffixes retain their unchanged continuation through EOF. Unsupported or ambiguous closure, reference-definition staging, incompatible profiles and source-region parses use the normal parser. Reuse is cooperatively prepared, publishes only a complete parse, and rebuilds inline resolution and identities against the new source; cancellation leaves the prior immutable result intact.

Stage every new payload and prefix index before nonthrowing publication. Failure
must preserve the entire prior state, revision, statistics and block identities.
Clear releases all owned prepared state; default/moved/retired services reject
content/mapping queries. Valid mapping and unchanged preparation allocate nothing.
DisplayText is explicit materialization; ordinary updates slice only changed
context. Prefix-index rebuilding remains linear in physical line count. This
line-local widening is not valid for an unimplemented CommonMark block parser.
Preparation is owner-thread work; the service owns no worker/device/window/timer.

Prepared DirectWrite state uses WIL ownership, caller font settings and borrowed
factory/target services. Invalid projection/style/settings must leave the prior
projection/geometry generation intact. Explicit retirement rejects geometry while
preserving the separate document. Raster drawing is preparation; embedding must
not call it from composition. No HWND/device/thread/timer/worker belongs to the
core. The caller supplies scheduling and stale-result/lifetime checks until the
retained/shared preparation integration is implemented.

While a delayed tooltip waits for its show delay, a request for the same text at a
different origin only stores that origin: it reports no change, neither invalidates
nor wakes the native or embedded host and keeps the deadline, and the tooltip shows
at the last requested pointer origin. A shown delayed tooltip with the same text
still follows a moved origin.

Rich view exposes an authored link or image title through the host's delayed
supplemental tooltip when its visible content is hovered. Editable editors require
Ctrl; read-only editors do not. A nested image title takes precedence over its
containing link title. Otherwise the control's consumer tooltip remains eligible.
Tooltip selection does not mutate source, selection, history or focus. Source
changes, scrolling, hiding and control detachment retire the previous title.
Editor setters commit before clearing a visible title tooltip; synchronous
embedded invalidation may call a newer setter, and that newer state wins.
After clearing visible tooltip content, the host resolves the hovered target and
text again before publication. This also applies when a generic consumer tooltip
was visible: its invalidation callback may replace the candidate rich document.
An expanded inline source owner's edit help is not an authored hover title.

Hover lookup cost (performance and motion plan W7.9). Semantic geometry indexes
its hover spans when a preparation publishes, with the geometry generation: the
titled link, image and abbreviation spans (an expanded source owner excluded) and
the link, footnote reference and backlink spans that hover underlining uses, by
display range. Where titled spans nest or overlap, the hover title is the
smallest span containing the hit and, on equal length, the later element; the
underlined link is the first containing span in element order. A pointer lookup
is one binary search and scans no semantic element, however many the document
has. The host remembers the last resolved title with its editor, pointer point,
modifiers and the editor's hover key (geometry generation, text viewport,
horizontal translation, vertical scroll, whether the layout is current, enabled,
visible and editable) and resolves again only when one of them changes, so an
animation tick with an unchanged pointer resolves nothing. A document edit,
scroll, zoom, width change, density change or re-preparation changes the key; a
colour-only theme change leaves every input of the title unchanged. The
remembered title is a registered retained cache.

## Retained RichTextEditor v0 preview (D2c)

Diagnostic native math corpus cases observe recursive parser entry addresses on the actual thread stack and require 128 KiB remaining for the 64-level array, arrow, infix, general-fraction, unary-accent and math-style fixtures, including mixed nesting. The shared corpus also prepares 64-level arrays, fractions and structured binary expressions on the ordinary thread stack. This sampled entry-address guard is not a complete stack high-water measurement. Matrix and substack rows accept either the double-backslash or `\cr` separator. Double-backslash separators accept nonnegative row-spacing dimensions in pt (0–64), em or ex (0–4), using the mathematical absolute-unit scale for pt. Unsupported dimensions and dimensions after `\cr` retain complete formula source.

The bounded math parser supports one `\over`, `\atop`, `\choose`, `\brace` or `\brack` infix operator per math group; nested groups independently admit an operator. Ruled and ruleless fractions and the three fenced forms retain their distinct geometry. Duplicate operators reject the complete formula to source. General fractions and above accept nonnegative bounded rule dimensions in pt (0–64), em or ex (0–4), and general fractions accept single-character delimiters and style selectors 0–3. Unbraced native delimiter commands and braced above dimensions are accepted; unsupported values, units and delimiters reject to source. Semantic layout accepts a finite `mathAbsoluteUnitScale` in (0,16], default 1, applied only to point dimensions; the editor supplies its zoom and geometry reuse includes this value. v0 text layout ignores the semantic-only option. Continued fractions use display style and reserve a numerator strut; optional alignment rejects to source. The array environment accepts 1–64 l/c/r columns with independently aligned cells and bounded rectangular padding; single solid or dashed vertical and horizontal rules stage between or beside cells; repeated rules reject to source. Dashed rules cap each rule at 128 segments and the formula at 32,768 staged lines. Display align, alignat, gather and equation environments support one text tag or starred tag per row. Independently prepared labels align to their actual matrix-row baselines and the containing semantic box trailing edge; duplicate row tags, nested row tags, unsupported environments and inline tagged formulas retain source. Row labels are staged under the shared geometry budget and reused on width-only reflow. Nonumber and notag are consumed without an atom because the profile does not synthesize automatic equation numbers; explicit tags remain independent. Alignat and alignedat admit 1–32 column pairs, pads incomplete rows and adds no automatic inter-column gap. Starred matrix families accept a bounded optional l/c/r cell-alignment argument and retain their fence family. Subarray accepts one l or c column and stages script-style cells; darray uses the bounded array column/rule grammar with display-style cells. Native rcases place the brace on the right; dcases and drcases use display-style contents, with at most two columns. Dot and double-dot accents stage filled circles with their actual ink bounds. Single italic-glyph accents use the logical glyph center plus half the font italic correction, capped at one quarter em; compound bases retain box-centered placement. Native over/under left, right and bidirectional arrows, over-harpoons and double right arrows stage directed strokes; over/under line segments retain both end bars. Native check, widecheck, breve, acute, grave, mathring, underbar and utilde accents stage bounded, direction-specific geometry during preparation. When no usable font variant exists, hat and widehat retain a triangular vector fallback; ring strokes reserve their small-size ascent. Over/underbrace and over/undergroup stage distinct outline geometry and above/below script placement. Textup, textmd and textnormal groups reset the appropriate inherited font attributes; text family, weight and shape groups may nest within the normal depth bound. Flat text and colored text accept single-scalar TeX accents as base-plus-combining sequences; malformed and multi-scalar arguments retain source. Textsf and texttt use configured body and code font families; textrm returns to the math family. The generation-scoped format key distinguishes these roles; emph toggles inherited italic style. Poor-man bold retains the source font, stages an offset glyph overprint and includes that ink in prepared bounds. Scoped legacy math font switches are bounded and respect nested explicit alphabet overrides; bold/frak/Bbb consume one argument. Mathscr accepts uppercase Latin letters in a distinct Segoe Script face only after the system family and complete alphabet coverage are verified; missing coverage refuses the exact formula source. Its system face is an approximation of the pinned KaTeX script font. Unsupported text-family nesting preserves source. Bounded extensible left/right, bidirectional, double, hook, double-headed, opposing, single and paired harpoon, maps-to and equality relations stage their shafts and independently positioned upper and optional lower labels.

The bounded retained-geometry component is functionally qualified:
PreparedDocumentLayout stages immutable projection clones and DirectWrite chunks
jointly. Geometry chunks ordinarily target 1,024 source units at physical-line boundaries.
At larger source lengths, the target grows enough for compact plans to fit the same 127 chunk
slots. One optional whole-layout compatibility slot keeps the published layout cap at 128.
Source edits make geometry unavailable immediately while retaining old chunks
for owner-thread reuse. Full retirement discards the active graph. Options,
factory identity, source identity/change interval and mode govern reuse; equal
numeric source revisions alone never establish compatibility. A nonfinal chunk's
phantom terminal line must not add height. Native/embedded geometry, exact WARP
pixels, complete observed C++ allocation schedules and source-limit resource
evidence pass in all three x64 profiles, with all ARM64 cross-builds and tooling.
The [qualification packet](../../Measurements/RichText/README.md)
retains original failures and exact source/artifact bindings. It provides no shared
worker, arbitrary-thread DirectWrite access or complete Markdown engine.
Chunks are position-independent (W7.3): each DirectWrite chunk layout is laid out
at its own origin 0 from exactly its projection text, with no private units, and the
document places it at the double-precision sum of the line heights of the chunks before it,
rounded once to single precision. Carets, hit tests, selection rectangles, visible ranges and drawing add that
placement, so every consumer of absolute positions (paint and clipping, caret and
selection, scrolling and anchoring, find, UI Automation ranges and rectangles, IME
candidate rectangles, drag selection) receives document coordinates, now measured from the
exact sum of line heights (the line-top bound of
[performance and resources](../Core/Core_PerformanceAndResources.md)). An unchanged chunk
is reused whatever its new position, so a height-changing edit re-lays only the chunks
containing it. An explicit line-height multiplier, in Source and in Rich v0 alike, and
any script run space every chunk with the whole document's largest run size and script
flag, as one whole layout would; uniform spacing MUST NOT force whole-document shaping.
An empty displayed suffix after other chunks retains canonical whole geometry,
including terminal-font behavior. Chunks meeting the owner's viewport are laid first and
published first as a partial publication, every other chunk standing in as its previous or
stale geometry or an estimated placeholder; a partial publication is not current for any
geometry consumer and only paints its laid chunks, as stated in
[performance and resources](../Core/Core_PerformanceAndResources.md).
Private semantic DirectWrite preparation consumes bounded display text and runs without fabricating source identity arrays; public Projection preparation retains its strict source mapping validation. Semantic staging remains transactional, and matching public headers and library builds remain required.

Semantic paint stages order-preserving viewport interval indexes for box frames, element decorations, code numbers, heading rules and table rows as part of its unpublished geometry. Draw queries them without allocation and preserves authored paint order even for overlapping bounds. The query includes a 3-DIP paint outset so strokes and antialiasing crossing a viewport edge remain visible; rebuilding an index stages its replacement before publication. Application-supplied decoration rectangles use the same order-preserving interval index to cull offscreen work. Selection normally uses the prepared union mask and draws one viewport pass; if that resource is unavailable, its per-rectangle fallback remains correct and benefits from indexed viewport culling, but may redraw a box more than once.
Whole-layout preparation/reuse/source units are reported separately and cannot be
credited as bounded incremental work. Original height/raster failures remain
retained. All three x64 profiles pass geometry and 108 exact WARP pairs each,
including default/fractional/large-origin cases, height-changing edits, hidden-only
suffixes and real FFFC source. Default 13-DIP native/embedded editors avoid whole
work; native/embedded UIA scrolling preserves exact source. All six build profiles
pass; ARM64 remains compile-only. The [positioned-line record](../../Measurements/RichText/README.md)
retains the unchanged five-trial observations without timing acceptance. Shared
preparation, full syntax/semantic editing and platform/performance gates stay open.
Clear must not construct
STL containers inside noexcept retirement. Geometry staging fills fallibly
constructed projection storage in place rather than depending on optional NRVO;
the original Debug point-173 termination remains retained.

The control on DxUi.h owns bounded source/selection/history, one guarded
PreparedDocumentLayout and a vertical scroll offset. It borrows ControlHost DWrite/D2D,
Body/Monospace typography, brushes, theme/DPI, focus, capture, Unicode clipboard,
invalidation and event-driven caret animation in both hosting modes. It creates
no HWND, device, swap chain, thread or timer. All mutation/preparation is owner-
thread work. Rasterization belongs to preparation, never composition.

Source offsets include hidden markers and obey scalar/CRLF boundaries. View
changes preserve bytes/history. SetText resets history without notification;
source commands notify only after an actual committed change. Notifications and
clipboard operations recheck lifetime/revision/selection where applicable; no
callback may resume an old mutation after owner retirement/rebinding. Standard
notification failures leave the committed edit intact. Read-only permits selection/
copy while rejecting mutation; disabled controls reject input. Incomplete UTF-16
character pairs never enter the model. AltGr Unicode entry remains accepted.

`SynchronizeReadOnlySourceSnapshot(snapshot, selection)` is an owner-thread setter for a read-only Source view.
It shares the immutable source tree without materializing a replacement string or copying source revision counters.
Changed source advances the target's own monotonic revision, clears only its undo/redo history, and retires the same
highlights, image/source-edit state and accessibility as `SetText`. It invalidates stale geometry while retaining reusable immutable chunks and the mirror scroll offset, clamped to the new extent; ordinary selection/text-service
publication runs last. The parser remains independent and publishes at the target revision. Same-snapshot selection
changes follow `SetSelection`, including clearing visual caret affinity; identical snapshot/selection is idempotent.
An absent snapshot, invalid scalar/CRLF boundary, exhausted target revision or incompatible target profile returns
false without mutation. Valid empty documents are admitted. Detached and embedded setters need no private HWND.
Callers must revalidate their owner/control/source identities after callbacks before continuing a larger update.

`TryAdoptReadOnlyMarkdownSyntax(snapshot, syntax)` optionally reuses a completed canonical parse after source
synchronization. It requires the exact current immutable snapshot, read-only Source mode and matching configured
profile/extensions. Region-scoped syntax is refused even when its resolved region is empty. A mismatch returns
`S_FALSE` without changing pending or published work. Unexpected C++ allocation failure uses the host fatal
diagnostic path; this adoption operation has no checked allocation-refusal result. Ordinary independent parsing
remains available whenever reuse is refused.

Successful adoption shares only immutable source/AST collections through one flattened canonical owner. Its
wrapper publishes the target's revision and a fresh document identity; node identities are meaningful only with
that document identity. It retains no publisher control, host, worker or graphics resources. Subsequent ordinary
parsing starts a fresh identity namespace rather than reconciling foreign node IDs. Cancel retains publication;
Clear releases it; repeated same-owner/snapshot adoption keeps the same wrapper without allocation.
The setter changes no source, selection, history, text/selection notifications, literal glyph geometry or scroll.
Only syntax-dependent ink/analysis is retired, and preparation is scheduled last. The caller must revalidate
control/root/source ownership after scheduling, which may re-enter or retire its owner.

RichTextEditor document-file metadata MUST be an explicit canonical absolute
Unicode path or empty (unsaved); it MUST NOT infer a base from process CWD or
change source/history/composition. Prepared canonical Rich-mode file-reference paste
MUST generate escaped Markdown images for recognized image suffixes and named
Markdown links for other files, relative to the document parent;
unsaved/cross-root paths MUST use an absolute file URI. Component case MUST be
preserved, including case-sensitive directory correctness. Code/HTML/metadata,
active source scopes and partial atomic inline contexts MUST retain literal
paste. Multiple files MUST preserve clipboard order, including mixed images and links. Ordinary paragraphs use blank
paragraph separators; list and quote continuations retain their containing prefixes,
and a table cell uses a single space so no row or table is split. Ambiguous or
cross-container source selections MUST refuse rather than alter surrounding structure.
Image descriptions use the filename stem; text link
labels retain the complete filename. A path exceeding the 512-component lexical
reference budget is unrepresentable, even when it fits the clipboard size limit.
If any structured path is unrepresentable,
the complete original list MUST remain quoted literal text; Rich-mode source escapes
Markdown punctuation while opaque/Source mode retains raw spelling. One paste MUST record one transaction
and preserve exact undo/redo and backward selections. Path construction is
lexical, bounded and fallible; no control-owned I/O, file copy/move or remote
fetch is implied. Display requires caller-serviced immutable image resources;
unserviced or declined resources retain their alternative. File links retain
the existing inert link presentation. Paste MUST NOT activate/open a file, query
existence or register drag-and-drop; classification uses the path suffix only.
An opt-in bitmap-paste handler may save validated owned DIB bytes and return a
supported absolute image path. It runs after clipboard release; the editor
rechecks source, selection epoch, binding, focus and composition before the
same one-transaction file-reference insertion. Invalid, canceled or stale
results do not mutate source. The application owns any asset side effects.

The file-drop transport uses the same displayed-image/relative-file-link
policy as paste. Its insertion target MUST be a prepared source caret at the drop point;
preview MUST NOT move the existing selection, and one accepted file list MUST
produce one atomic insertion whose undo restores that selection. Native and
embedded transports MUST share path/context rules and the application-owned image
pipeline. Native and embedded applications own OLE registration and routing;
the library provides the bounded adapter and guarded insertion services. The
[file-drop plan](../Plans/Done/RichTextFileDrop_2026-10-20.md) retains current-source
qualification and consumer adoption separately from implementation.

Pure structural command/deletion planning MUST reject syntax carrying a
presentation-only source-region hint before staging any document change, even
when the requested selection lies outside that region. Callers obtain canonical
syntax for structural planning.

Raster image resources MUST be immutable premultiplied BGRA, fully decoded before
owner publication. Separately enabled SVG resources retain immutable admitted
bytes and use the bounded preparation contract below. The raster profile uses the built-in PNG/JPEG/BMP/GIF/
TIFF codecs and first static frame; GIF canvas placement/transparency/background
and valid JPEG/TIFF EXIF orientation MUST be preserved. Missing, malformed or
unsupported optional orientation metadata MUST fall back to unrotated decoded
pixels; out-of-memory remains a failure. Unsupported resources MUST keep
the source-exact alternative. Admission is at most 16 MiB encoded, 4096 per side,
4,194,304 decoded pixels, 32 unique active image sources and 64 MiB unique retained
CPU pixels. Admitted image placements, mathematical expressions and diagrams
share a source-ordered limit of 128 objects. An image beyond that limit retains
its text alternative and authored title, and reports an ImageCapacity diagnostic
over its original source. Rejected objects do not consume an admitted slot.
Shared immutable pixel objects MUST be counted/uploaded once. Other source/format
capacity contracts are unchanged; process/driver and transient staging overhead
require separate measurement.

`RichImage::Decode` MUST read the caller's encoded span in place, borrowed for
the call only: no WIC object or lazy source may outlive the call, and every
published pixel is copied out before it returns. `LoadFile` decodes from its own
read buffer, so one decode holds at most one encoded-size buffer. A GIF first
frame is copied into its logical canvas at its offset and composed in place, and
EXIF orientation is applied in place for every square image and for the
non-transposing orientations; only a transposing orientation of a non-square
image may hold one additional decoded-size buffer. Peak tracked C++ storage per
decode is therefore at most the encoded plus the decoded size, plus that one
buffer, plus bookkeeping of at most 2 KiB (the image object and, for a file,
its path strings). Cancellation points, size and dimension caps, results and
decoded pixels are unchanged.

Local destination resolution MUST use explicit document metadata, strict UTF-8
URI decoding and bounded lexical Windows paths. Encoded separators/NUL, device
names, ambiguous extended/trailing-component spellings and malformed/unrecognized URI
schemes MUST NOT become local-file requests. Drive/server root case is insensitive;
directory/share/file component spelling remains exact. Relative paths require
a saved base; the control MUST NOT query CWD or perform file/network I/O.

Remote image admission MUST be disabled by default. Explicit
network-file destinations include UNC paths, `//host/...`, file URLs with any authority (including localhost),
and relative paths resolved beside a UNC document. They MUST NOT become `LocalFile` requests. When remote
permission is enabled they produce `RichImageSourceKind::NetworkFile`, with a canonical path in `Source()` and
an empty `FilePath()`. Applications MUST branch explicitly on this kind before transport I/O and may decline it;
the SDK does not grant credentials, access a share or imply supported SMB/WSL/cloud locations. Revoking remote
permission cancels/evicts both HTTP and network-file jobs/pixels while retaining local drive files.
Explicit
`SetRemoteImagesEnabled(true)` MAY expose absolute HTTP(S) destinations as
`RichImageSourceKind::RemoteHttp` requests. `Source()` retains the URL's exact
path/query while normalizing ASCII scheme/host case; `FilePath()` MUST be empty
for a remote request. Admission accepts ASCII DNS/punycode and bracketed IPv6
hosts, rejects credentials, fragments, controls, malformed percent escapes and
unsupported schemes, and bounds each URL to 8,192 UTF-16 units. This is lexical
admission, not network authorization or a fetch implementation. A caller MUST
apply its own transport, TLS, timeout, cancellation and encoded-size policy,
then reuse the existing bounded `RichImage::Decode` utility on its worker.
The library MUST NOT own HTTP, DNS, a worker, a proxy, cookies or a network cache.
Disabling the policy MUST immediately cancel remote jobs and evict their retained
pixels. Local jobs/pixels MUST retain identity and admissible completion during
the policy-only bounded preparation rebuild. Re-enabling remote admission creates
fresh remote identities; old completions MUST never republish pixels. Every policy
transition MUST preserve exact document source, selection, history and IME state.

Data image admission is independently disabled by default. When enabled with
`SetDataImagesEnabled`, a bounded, well-formed opaque `data:` destination
produces a `RichImageSourceKind::Data` request whose `Source()` preserves the
exact spelling and whose `FilePath()` is empty. Admission does not decode or
authorize its media type: the application owns validation and decoding under the
same image limits. Disabling it cancels its jobs and evicts its pixels without
retiring local, remote or wiki jobs; toggling the remote policy likewise retains
data jobs. Stale completions cannot publish after cancellation.

An application may register an image activation intent callback. Ctrl+click
and Ctrl+Enter request activation on a current prepared image; an enclosing
link retains its existing navigation priority. The callback borrows the exact
semantic source range, destination, title and alternative while the immutable
publication is held. A stale publication or active composition is refused;
the library performs no navigation or source/history mutation. Image UIA source
editing retains its existing action and is not changed into activation.

Animation timing and decoding remain application-owned. The owner may submit a
bounded immutable replacement frame against a completed image request and the
exact current acknowledged semantic document. Stale source, binding, pending
preparation or composition refuses the replacement; a refused frame leaves the
current pixels intact. Frame publication shares the existing image count and
decoded-byte limits and does not mutate document source, selection or history.

SVG image completion is separately disabled by default. Callers MAY explicitly
construct an immutable SVG resource with nominal dimensions and enable the
editor policy. Admission accepts ASCII XML in the SVG namespace with `svg`,
`g`, `path`, `rect`, `circle`, `ellipse`, `line`, `polyline` and `polygon`
and attributes `viewBox`, `width`, `height`, `x`, `y`, `cx`, `cy`, `r`, `rx`,
`ry`, `x1`, `x2`, `y1`, `y2`, `d`, `points`, `fill`, `stroke`,
`stroke-width`, `opacity`, `fill-opacity`, `stroke-opacity`, `stroke-linecap`,
`stroke-linejoin`, `fill-rule` and `transform`. It rejects DTDs,
entities, style sheets, references, embedded images, scripts and animation; in
particular `use` is not supported. This profile is bounded to 262,144 encoded
bytes, 2,048 elements, depth 64 and 65,536 aggregate path/point units; embedded
images have a zero budget. The existing dimension, pixel-equivalent and total
retained-byte limits still apply. XML admission belongs on a caller worker.
Direct2D SVG document, stream and private same-device context creation occur in
preparation, and one private context serves every SVG raster of a preparation. The
bounded SVG raster is prepared at the authored, viewport-clamped
size and current DPI in budgeted pixel tiles: each tile walks the whole document, so
the tile size is planned at every turn from the picture's pixel count, an estimate of
its elements and that turn's whole upload budget, so a tile never exceeds the budget
of the turn that draws it, and one that fits the turn's budget but not what the turn
has left waits for the next one. Its logical BGRA pixel bytes and
source bytes share the existing candidate retained-image ceiling; identical resources share a raster
only at the same pixel dimensions. Completed GPU bitmaps are private to the
device generation; Draw uses the ordinary bitmap path, with no SVG parsing,
device queries or SVG-specific resource creation. Unsupported targets, oversized
rasters or unsupported SVG content keep that object's alternative; device loss
follows normal preparation recovery. Disabling SVG evicts SVG resources.

In the opt-in Subtle Markdown style, fenced and indented code blocks have a neutral themed fill and a six-DIP inner frame; narrow viewports clamp horizontal insets to retain a one-DIP text width. Their source caret and selection use the inset content geometry. A fenced block with a language token of at most 128 UTF-16 units shows that token in a nonselectable prepared header; longer labels are omitted. When the frame has room for both its font-scaled gutter and at least 56 DIP of content, a nonselectable gutter displays prepared physical line numbers, aligned after wrapping and mirrored for right-to-left layout. Preparation admits at most 4096 number layouts per document, omits blocks with more than 4096 visual lines and stops numbering when that cap is reached; narrower frames omit the gutter. Default presentation retains its original code frame.

Applications can enable native clipboard copy with `TrySetNativeCodeCopy` and a localized accessible
name. In Subtle style a pointer over a fenced or indented code frame reveals Copy code in its header.
Ctrl+Shift+C invokes the block containing the source caret. UI Automation exposes a named button with
its own Invoke action. All three inputs write the rendered code body, preserving indentation and
normalizing line endings. On successful copy, the icon animates into a check on the host's clock and
then stops requesting frames. Its stroke is a movement, with no color or opacity that fades: under both reduced forms of
motion (`Reduce` and `Remove`) the first frame after the copy shows the whole check and no tick is asked for it. A refused write
leaves confirmation inactive. Copy controls are editor chrome and are omitted from document replay.

`SetOnCodeCopyRequested` remains available for applications that supply their own clipboard transport.
It exposes an always-visible header action in Subtle style and sends a borrowed counted code view with
normalized line endings, including any NUL. The existing code element's Invoke opens source editing.
A stale gesture or peer cannot invoke a replacement owner. Copy preserves focus, selection, exact
source and undo history.
Source presentation may disable wrapping and opt into physical line numbers and space, tab and line-ending guides. The line-number lane grows with source length and zoom, clamped to preserve at least half the available text viewport. The gutter and guide coordinates are staged cooperatively from the exact counted source and current geometry; they do not add source units, selection, or text-service content. CRLF is one physical ending, and the trailing empty line remains addressable. Published guides use the current viewport and font, support high contrast, and Paint reads cached layouts/coordinates. Horizontal extent and offset apply to unwrapped Source and opt-in overflowing Rich tables; scrolling changes neither source nor history, translates painting, hit testing, TSF and UIA geometry together, clamps to the available extent, and notifies the registered owner callback. Shift+wheel may scroll horizontally; edge input bubbles. Source right-to-left scrolling follows the opposite visual direction.
An optional code tokenizer receives borrowed language and rendered code views on the owner preparation thread. Built-in JSON, C-like, PowerShell and diff tokenizers supply bounded comment, keyword and literal spans; a block with more than 4096 spans keeps its first 4096 in source order and leaves the rest of its code in ordinary ink. Application results must contain at most 4096 sorted, disjoint, nonempty UTF-16 ranges within the code body, without splitting surrogate pairs; a declined result or invalid returned ranges use ordinary ink. Unexpected exceptions escaping the tokenizer enter host fatal diagnostics. The editor stages all ranges until the current semantic publication is complete, validates owner, binding and source after every callback, and invokes at most one code tokenizer per preparation turn. Paint uses the cached ranges; selected text and high contrast take precedence. Changing the tokenizer requests a fresh owner preparation without editing source or history.

Paginated manuscript presentation (`DXUI_HAS_MANUSCRIPT_TYPESETTING`) prepares title, byline,
author details, columns, and running header from the caller's immutable appearance. Page numbers
are consecutive from 1 when enabled. Header text and digit measurements are prepared resources.
Draw and print replay use the same physical placement. The viewport scales the prepared page
without changing line breaks. Proportional manuscript leading lets an inline object affect its own
line. Justification applies to wrapped column prose when enabled. An explicit reference section
range and generated bibliography paragraphs stay leading-aligned.
Content before `wideUntil` uses the full printable width; what follows reads down each column. A paragraph or
code block that begins before `wideUntil` keeps the full width to its end. A callout panel that contains
`wideUntil` closes at the width of its last content. A full-width region that follows columns starts at
the left margin, below the lowest column. A quote's frame passes its content by 6 DIP on both sides at either width.

The paper heading may supply a citation style and a key-sorted table of reference records.
`TrySetAppearance` refuses with `InvalidSource`, and changes nothing, an unknown citation style, a table that is not
in ascending order of exact key, and a record whose key, author, year or entry is not valid UTF-16 or holds a NUL.
Equal keys are accepted and the first record is used. A direct user of `SemanticBuilder::SetPaperHeading` owes the
same table as a precondition: a malformed string that the text cites is a contract failure when the block is prepared.
Changing the heading object retires pending and published semantics and stale UIA children, keeps in-flight image
requests, and tries again a manuscript that the previous heading carried over a semantic limit. It changes neither
source nor history.
Successful citations and figure links own their authored source spans as single transformed display
ranges. Figure labels number in source order. The caller supplies file and bibliography policy.
The linked-scroll anchor is a source offset and fractional leading-line displacement computed
from current geometry. Applying it MUST preserve selection, focus and undo, and use only already
prepared geometry. Note, Information, Warning and Stop callouts use theme-specific panel brushes
prepared outside Draw. Note uses blue, Information uses green, Warning uses amber, and Stop uses red. In high contrast all four use system colors.
`INFO` and `INFORMATION` select the Information status. Panels keep their stroked edges inside the
column clip, with space below the last body line and between the panel and following content.

Paginated code preparation uses the physical page viewport and its overscan. It maps visible
column slices to semantic flow coordinates and prepares each intersecting code block once per window.
Image requests MUST execute in caller-owned scheduling, with callback-free
cancellation and source/base/binding/visibility validation at owner completion.
The caller authorizes file access, including any UNC policy. Source replacement,
presentation withdrawal, hide/rebind/destruction MUST cancel old jobs; completed
pixels MAY survive unrelated edits and device replacement. For a tracked edit, an in-flight request MAY remain active when at least one prior image source range is untouched; completion stays private until the new semantic document confirms its source and binding. An affected source range or untracked replacement cancels the old request. Failed/capacity
completion MUST remain cached across unrelated source edits while preserving editable source/alternative. Explicit reload, document location or remote-image policy changes retry failed sources. Resource statistics count only actual failed completions as failed sources; canceled requests are neither pending nor failed while awaiting re-admission.
Replacing accessibility labels without changing source retains eligible in-flight image requests and already-staged pixels privately until the new semantic document rebinds them. Resource-only completion MUST NOT edit source/history/selection or cancel IME. Multiple accepted image completions before the next owner preparation stage pixels privately and publish one immutable resource snapshot. The publication is replaced only after snapshot staging completes; unexpected C++ allocation exceptions enter host fatal diagnostics.
Request preparation processes at most four image candidates per owner turn;
the editor's image-work diagnostic counts actual visits separately from geometry block work.
caller adapters MUST wake valid queued work when draining or cancel-pruning
results frees a completion reservation; closure MUST serialize posting with
owner retirement without joining a codec/filesystem call.
Identity-orientation raster decoding writes into the unpublished owned pixel
buffer and publishes that buffer only after successful decode and cancellation
checks; it does not allocate a second full decoded image merely to copy pixels.
Non-identity orientation and GIF canvas composition retain their bounded staging.
GPU preparation performs at most one data upload per turn and never exceeds
`LayoutWorkBudget::maximumUploadBytes` (4 MiB by default, minimum 4 bytes for
image-capable semantic geometry; text-only/v0 services ignore this budget).
An image fitting the budget uses one bitmap creation/upload. Larger images
allocate private bounded bitmap storage, then copy complete pixel tiles across
turns; even a budget smaller than one source row makes progress. Bitmap allocation
itself is indivisible and remains subject to image dimension/decoded-byte bounds.
Only complete bitmaps can enter a published geometry; duplicate placements share
the completed bitmap. Reflow or image-snapshot publication on the same semantic
document, factory, target, compatible options and resource epoch reuses completed
raster bitmaps by immutable pixel identity (and SVG raster size), without another
upload or tile copy. Completion or frame replacement uploads only changed pixels;
snapshot pointer identity alone never invalidates unrelated image/math resources.
A target or epoch change rebuilds
the target-bound bitmap. `LayoutAdvance::uploadedBytes` reports transferred BGRA
pixel bytes, excluding unused source-row padding. Native image
geometry MUST use actual inline baseline/aspect rather than the larger SDK line
selection cell. Text ACPs, UIA alternatives and structural atomicity remain intact.
Only the private SDK layout buffer MAY neutralize image-alternative code units
to equal-length object placeholders; authoritative source/display strings,
alternative names and maps MUST remain unchanged. This prevents script/emoji
analysis from splitting one atomic image into multiple native rectangles.
Reused placements MUST consume exactly one preparation event, without an extra
common phase-tail count. Invalid zero layout/event budgets or semantic upload
budgets below four bytes MUST preserve staging
and create no bitmap. Bitmap memory/device HRESULT failures MUST retire staging,
preserve the prior complete geometry and permit an explicit current retry.
`D2DERR_UNSUPPORTED_OPERATION` for an image upload is target-local: preparation
uses the image alternative, tries duplicate shared pixels only once for that
preparation, and permits a retry when the preparation key changes.

The [guide](../../docs/rich-text.md) lists exact navigation/format/clipboard
commands and v0 limits. Layout survives palette/selection repaint, rebuilds on
source/mode/width/typography/flow/DPI changes and releases on hiding/rebinding.
Caret reveal and wheel scroll remain within the text viewport. D2d enables the
shared native TSF/IMM and embedded source text adapter plus Document/Text/Text2/
TextEdit UIA, mapped source geometry and single-transaction composition. Actual
IME/AT/physical/platform qualification remains separate under the input contract.
The capability is explicitly a preview, not complete rich-text/Markdown support.

Cooperative preparation: content owners
opt into ControlHost's shared preparation traversal. S_FALSE retains one pending
owner request for a later turn; failure permits explicit retry without an
automatic retry loop. Rich text stages one immutable source/geometry request
and publishes it atomically. Source/mode/binding/width/typography/resource changes
cancel obsolete work. Geometry queries must not drain preparation; unavailable
current geometry returns the existing optional/error result. Source text, Unicode
logical edits, history and IME transactions remain available while reflow is
pending. Pixel completion precedes text-service/UIA geometry notification.

Native window hiding and either zero-size dimension cancel retained content,
including a height-only resize whose shaping width stays unchanged. This does
not discard the native swap chain on WM_SHOWWINDOW/WM_SETREDRAW. The next real
visible/sized owner preparation rebuilds the current request; source, selection
and history survive suspension.

BeginPreparation still constructs the bounded v0 projection/indexes at once.
Logical pending edits may project bounded source without DirectWrite; neither
path is a resumable complete Markdown parser. These limits and indivisible
long-paragraph/whole SDK calls remain pending performance work.

### Lossless Markdown analysis preview

`MarkdownSyntax.h` supplies immutable exact source, a root source partition,
a linked container/leaf tree and an independent complete lexical partition.
`Nodes()[0]` is the document; revision-local parent/firstChild/nextSibling indices
express source order. Container ranges include their raw prefixes and contain
child ranges. Blank trivia belongs to Source/Blocks rather than semantic nodes.
Node content-line spans exclude container prefixes and retain any unconsumed
columns of a partly consumed tab. Delimiters, original line endings and unknown
content are never reconstructed from decoded values.

Block recognition includes nested quotes and ordered/bullet lists, empty items,
lazy continuation, interruption precedence, tight/loose lists, indented/fenced
code, ATX/setext headings, thematic breaks, paragraphs and multiline reference
definitions. Reference label/destination/title ranges and prefix-stripped lines
remain exact source; global label folding and resolution follow the block pass.
The pinned dialect's seven HTML-block forms are opaque literal source, with
container/EOF termination and their appropriate closing/blank-line conditions.
CommonMark 0.31.2 textarea/search behavior remains distinct from strict GFM 0.29.
Resolved inline forests and GFM extension metadata are implemented in M3; its
bounded profile qualification is retained in the [sealed M3 packet](../../Measurements/RichText/README.md). Later bounded semantic rendering and editing are implemented as specified below; final-source qualification remains separate.
BlockStatistics records deterministic prefix-inspection and container-finalization
work. Indentation lookahead stops at its required threshold; a line's marker
metadata rejects incompatible thematic suffixes without rescanning each nested
list suffix. Open containers share a deferred accepted source end and finalize
once, preventing lazy lines from updating every ancestor. These counters cover
the named work, not complete parser CPU or a latency guarantee.

DocumentIdentity scopes nonzero node identities to one parser lifetime until
Clear; move transfers that scope, and reuse of the moved-from parser creates a
new one. Revisions retain immutable old trees. The older projection's line-local
widening is unsafe for fences/containers/references; an incremental parse instead
reuses only what the stable-cut rules below prove unchanged, and its publication
MUST equal a fresh parse of the same text in every published field (blocks, nodes,
lines, empty lines, lexemes, inlines with their resolution, diagnostics, footnotes
and capacity refusal); only node identities differ by lineage.

Incremental parse reuse (plan items W7.2 and W7.1). A parse keeps its source and records as immutable blocks, one per
root partition entry (a top-level node or one trivia line), or the smallest run of entries whose node and inline indices
interleave, in one store per parse. A two-level index (leaves of 32 to 64 blocks whose bases are relative to the leaf,
and a root of one 64-byte entry per leaf with absolute bases) gives each record its absolute positions and indices when
it is read, so every public record is exactly a fresh parse's. A parse with a compatible previous publication (same
profile and extensions, no source-region request on either, an unchanged-prefix/suffix correlation that does not
discard identities) parses a window of top-level blocks, not the document: from the block enclosing the edit back to a
block the block recognizer began with nothing open, and on to the first old block where it again has nothing open (a CR
and an LF are never split, and a document start never moves). The text before the window and the edit are read from the
snapshot. Every other block of the new parse is the previous parse's block, shared by pointer: its text, nodes,
inlines, lexemes, empty lines and diagnostics are not copied, and its records are stored relative to the block, so a
shift of the edit delta changes nothing in it. A block that began with nothing open parses identically from that
state, which is the state the new parse has at its shifted start; a block born from the tail of a paragraph (a table
whose header was the paragraph's last line), from reference-definition extraction or from a container's leftover
depended on what was open before it, so the window reaches back over it. Lazy continuation, setext underlines, lists
and block quotes that absorb the next line, open fences, unterminated HTML blocks and table rows keep a container or
leaf open and widen the window to the next cut. A closed front-matter envelope before the edit is a cut without a
following blank line when its closing line, line ending included, precedes the edit. The edit window is the trusted
correlation envelope with unchanged edge units trimmed, and the lexical margins stop at a line break.

Link reference definitions and footnotes have a document-wide effect. A window parse resolves links and footnotes with
the previous parse's document-wide tables (the footnote tables moved to the new indices) and is admitted only while the
window defines the same link references and footnote definitions as the old window did, in the same order and with the
same labels, destinations and titles, and spells its footnote references as before; any other edit of a definition, a
label or such a spelling parses the whole text again, counted as a full inline reparse
(`rich.markdownInlineFullReparses`). Nodes of shared blocks keep their previous identities; the window's nodes are
paired with the old nodes of the old window, which form one contiguous index gap, by binary search on source start,
taking the first unconsumed match in old index order, so each old identity is used once. A gap whose starts are not in
order (a paragraph that keeps text after a link reference definition comes before the definition in node order and
after it in source order) is first indexed: its old indices sorted by source start and old index, built over units of
work (16 old nodes read or 64 entries moved per unit) and searched by bisection, which chooses the same twin. The
pairing so reads at most 2 * old + 2 * new * (ceil(log2(old + 1)) + 4) old nodes per parse, whatever their order. A closed
front-matter envelope in a shared block carries its previous validation result and is not validated again; creating,
editing, unclosing or destroying the envelope validates it. The incremental and fresh parses refuse the same documents.
A block keeps its parse's text buffer only if it uses at least half of it; any other block gets a store of its own (the
copy is counted), so the text a publication keeps alive is at most twice its live text plus the text of its last full
parse, however many edits it has had. The parse counts what it copies: `rich.markdownSourceUnitsCopied` (the window, and
each small block's own copy) and `rich.markdownBytesCopied` (the bytes it writes into its publication beyond the blocks
it rebuilt: index leaves, root, the storage object and the document-wide tables). It copies no node: every block outside
the window is the previous parse's own object, which the tests compare by pointer.

Prefer Begin(SourceSnapshot, ...):
tracked source ancestry distinguishes equal paragraphs and pending sibling edits.
Trusted unchanged/tracked/full-replacement snapshot metadata MUST be honored
before reading source units for common-prefix/suffix correlation. A full
replacement MUST NOT populate an old-child identity index that cannot be reused;
the parser's document-root identity remains stable and old child identities are
discarded. String-only input still needs the existing UTF-16 unit comparison.
This removes redundant correlation work, not source materialization, line scans
or the remaining bounded parser stages; it is not a wall-clock deadline promise.
Map unchanged prefix/suffix and compatible enclosing nodes under the same parent
identity; changed kinds, reparented nodes, lost ancestry and newly created nodes
receive new identities. Deleted identities are not resurrected from an unbounded
syntax history. At edit boundaries prefer an exact surviving prefix/suffix node,
then a compatible enclosing node; deleting its first/last scalar must not replace
the identity of a paragraph which remains present. Distinct generated missing
table cells can share one empty source range: reconcile equal keys in their
source traversal order, consuming each prior identity at most once. Unchanged
cells retain distinct identities across unrelated edits and undo/redo.
String Begin uses deterministic
common-prefix/suffix mapping and
cannot infer which equal paragraph an external caller removed. Profile changes
may replace node identities; Clear explicitly starts a new document namespace.

Every result carries its CommonMark0312, Gfm029 or RichMarkdown target, extension
options and source revision. M3 supplies base inline parsing and specified GFM
extensions. Later sections define the implemented bounded RichMarkdown math, Mermaid, footnote, front-matter and semantic editing profiles; full conformance and final-source qualification remain separate.
The Gfm029 HTML declaration block start requires an uppercase ASCII letter after
`<!`, as in its pinned grammar; CommonMark0312 and RichMarkdown accept either
ASCII letter case.
When a quote prefix fails to match, a valid list marker starts a new block
outside that quote, including an empty item or a non-one ordered start. A
type-seven HTML opener closes that quote in Gfm029; CommonMark0312 and
RichMarkdown preserve the lazy paragraph continuation.
For a valid GFM table delimiter after a multi-line paragraph, only its last
physical line becomes the table header; preceding lines remain a paragraph,
and each block retains its original source prefixes and EOLs.
When reference definitions are split from a following paragraph, each block
owns its own physical-line prefix and EOL; prefix-stripped content coordinates
remain distinct from the complete source range.
Begin validates and owns at most `Document::MaximumUnits` UTF-16 units, accepting raw NUL and rejecting
unpaired surrogates. Reference-label folding replaces raw NUL with U+FFFD before
matching, consistently with normalized inline text; exact Source() stays intact.
The RichText document, UTF-8 codecs, text-service state and UIA retain counted NUL as an exact source unit. Clipboard CF_UNICODETEXT cannot represent counted NUL: copying a selection containing one fails without changing clipboard or source. Other controls retain their own admission rules.
Equal source/revision/profile/change requests coalesce.
Snapshot admission uses bounded source materialization and tracked change queries;
unchanged completed snapshots avoid materialization. Invalid/failed Begin keeps
the old request; failed Advance cancels staging and keeps the prior publication.
One staged and one published syntax are retained. Source/lexical scanning, root
partitioning and identity indexing/reconciliation resume at stored cursors.
Zero budget does no work. Budgets count steps: physical-line transitions,
paragraph-reference finalization, construct lookahead, emphasis resolution, sorting, comparisons and allocations
remain bounded indivisible work, not per-character or wall-clock guarantees.
Lexical candidates cover ASCII escapes, semicolon named/numeric references,
line endings and NUL replacement. Code/HTML/link/delimiter context must resolve
candidates before their values can become formatted text.

HTML recognition and standard expected HTML are independent of product rendering.
The intended native formatted renderer uses an explicit safe supported subset;
scripts, event attributes and automatic remote resource loading do not execute.
Unsupported/active HTML stays visible editable source. There is no browser DOM.
This stage supplies syntax metadata and does not implement semantic HTML display.

### Resolved inline and GFM analysis

`MarkdownSyntax::Inlines()` is a dense immutable forest rooted by each leaf's
`firstInline`. It resolves ASCII escapes/entities, Unicode punctuation flanking,
emphasis/strong and the rule of three, exact-length code spans, inline/reference
links, nested-link exclusion, image alternatives, URI/email autolinks, inline
HTML and soft/hard breaks. Code and HTML remain opaque to entity/escape decoding.
Code values normalize physical line endings to spaces and apply the standard
single leading/trailing-space rule. Exact source spelling is retained separately.

`MarkdownExtensions` defaults to None for CommonMark, All for Gfm029 and
RichAll for RichMarkdown. Explicit options select Tables, TaskLists, Strikethrough, Autolinks,
TagFilter and the RichMarkdown-only Highlight, Superscript, Subscript, Inserted, WikiLinks,
DefinitionLists and Abbreviations flags; the latter two are opt-in and are not
included in the existing RichAll default. RichOptionalMask is the full admissible
RichMarkdown bit mask. `SetMarkdownAnalysisExtensions` selects an explicit mask
for the editor's current profile, or null to restore its default; changing profile
resets the explicit mask. The mask participates in syntax adoption, cancellation,
semantic publication and reuse identity; changing it preserves source and history;
unknown bits and unsupported profile/option combinations are rejected
atomically. Options participate in request coalescing/publication identity.
RichMarkdown resolves exact `==...==`, `^...^`, `~...~` and `++...++` delimiter
runs as marked, superscript, subscript and underlined insertion respectively;
`~~...~~` remains strikethrough. Delimiters obey inline flanking and nesting,
code/HTML/math ownership and exact source mapping. GFM/CommonMark keep the new
spellings literal. Invalid run lengths remain literal. The existing script
renderer prepares typography and falls back to the exact owning source leaf if
the target cannot draw script content; a matching resource-key change retries.
RichMarkdown WikiLinks accepts `[[target]]`, `[[target|alias]]` and their
`!`-prefixed image embeds. Targets and labels are counted, case-sensitive
unresolved text of at most 2048 UTF-16 units each. Empty, nested, escaped,
multiline, control-bearing or multiply separated candidates remain literal;
code, HTML and math retain precedence. Link activation exposes the target,
label and wiki identity to the application instead of following local fragments.
Wiki embeds create bounded `WikiTarget` image requests with an empty FilePath;
the application resolves the target and supplies immutable pixels. Neither
path performs filesystem, vault or network resolution. Lookahead work is
cooperatively bounded and amortized linear over a leaf.

With DefinitionLists enabled, one plain term line followed by 1–16 `: `
description lines in the same paragraph projects a source-owned definition
list, term and descriptions. Descriptions support single-line Markdown inline
formatting; HTML and inline owners crossing lines stay ordinary. Each line is
at most 1,024 UTF-16 units; empty, over-bound, malformed or aggregate-capacity
rejected forms retain normal Markdown presentation. A term inside a list or footer
retains the first visible paragraph's inherited marker and ownership. A callout
header uses the same prefix step; its clipped body never repeats that marker.
Later nested lists retain their independent markers. With
Abbreviations enabled, up to 128 unique top-level single-line declarations of
`*[KEY]: expansion` are recognized; keys are 1–64 ASCII letters/digits, and
expansions are 1–512 UTF-16 units without controls or angle brackets. Their first
accepted declaration is hidden only in semantic presentation. A matching exact,
case-sensitive standalone ASCII word gets a source-owned abbreviation element,
its authored expansion as UIA HelpText and the ordinary read-only/Ctrl hover title.
Code, transformed tokens and words adjacent to Unicode or Markdown delimiters
are left ordinary. Paper text matches citations and figure references first, and an
abbreviation beside them in the same text is recognized like any other; a reference key
is never one. Duplicate, malformed or over-capacity declarations remain
visible as ordinary Markdown. Accepted hidden declarations retain F2 source
editing. Declaration collection and text matching, that of citations and figure references
included, yield cooperatively. Changing
the extension mask preserves same-source in-flight image requests. No source,
selection, history, or network behavior
changes, and CommonMark/GFM cannot enable these two flags.

GFM tables are recognized before cell inlines, retain alignment/header metadata,
unescape cell pipes even in code, pad missing cells and retain ignored excess
source. Task metadata belongs to the list item, requires its first paragraph
and marker whitespace, and does not yet supply an interactive checkbox command.
Strike requires two tildes under this pinned profile.
If reference extraction removes an entire candidate paragraph, clear the active
leaf before processing the table delimiter line. A definition-only paragraph
cannot serve as a header or be extended/extracted again after retirement.

Extended autolinks respect bracket/code/HTML ownership, consume URL interiors
before remaining emphasis, and retain literal entity/escape spelling inside the
URL. Text surrounding them is contextually decoded. Opaque Html values carry
`filteredHtmlOpeners`: UTF-16 value offsets whose '<' is filtered by the GFM
tagfilter rule. This is metadata, not sanitization or a browser execution API.
Tagfilter matches complete names followed by GFM ASCII whitespace (including VT),
`>` or `/>`; a slash followed by other text is not a tag terminator.

Label comparison uses locale-independent full default Unicode 17 case folding,
without Unicode normalization. First definition in source order wins. CommonMark
collapses label spaces/tabs/line endings; legacy GFM also includes VT/FF under
its ASCII-whitespace definition. CommonMark treats Unicode P/S as punctuation;
strict GFM uses ASCII punctuation plus Unicode P. Inline declaration rules also
remain dialect-specific. The pinned GFM printed short-comment expectations are
retained even where adjacent older prose differs. Strict extended domains require
a period/nonempty segments and reject underscores in their final two segments;
Unicode letter/number domains are recognized from pinned data.

Inline indices are revision-local; block identities do not validate inline
semantics. Any reference edit reparses dependent inlines even when the referring
paragraph's source/identity did not change. `value`, `destination` and `title`
are semantic strings; even Text can contain decoded escapes/entities. `source`
is the enclosing raw span, not an interior ACP map. M4 must provide transformed,
generated/repeated/object editing affinities before renderer integration.

`LexemeSourceAnchor` keeps transformed-value leading/trailing affinity explicit,
including a named reference producing two Unicode scalars. Original spelling
always remains available. Text lexical ACPs are not automatically legal editing
boundaries; callers retain the model's scalar/CRLF checks. These lexical anchors
do not replace a complete semantic map.

### Semantic coordinate and transaction primitives (M4a/b)

`RichSemantic.h` adds a preparation-only `SourceDisplayMap`, independent of v0
Projection's monotonic constraints. Its immutable source/display strings and
display-ordered spans distinguish exact source-backed spelling, atomic transformed
values, generated text with empty source ownership and atomic source objects.
Every display unit belongs to exactly one nonempty span. Primary source ownership
is disjoint; repeated spans require an exact primary source range and kind.
Display order may differ from source order. Before allocating text copies or an
index, admission caps source at `Document::MaximumUnits`, display at
`SourceDisplayMap::MaximumDisplayUnits` and spans at `SourceDisplayMap::MaximumSpans`.
Malformed UTF-16, scalar/CRLF splits, unknown enums, incomplete coverage and
ambiguous primary ownership are errors.

Leading/trailing affinities resolve shared edges, hidden source and transformed
interiors explicitly. Source caret lookup uses the declared primary occurrence;
display hits on a repeated occurrence still resolve to original source. Hidden
source interiors use the next/previous primary edge, with display end/start as
outside fallbacks. Exact owned span edges retain their corresponding display
edge. These are scalar/CRLF coordinates, separate from logical grapheme navigation.
`SnapDisplayBoundary` moves an arbitrary bounded ACP to the chosen side of an
atomic span or scalar/CRLF join.

`DisplayRanges` and `SourceRanges` return sorted merged fragments, rather than
an enclosing endpoint interval. Generated spans contribute no source-selection
glyphs or replacement ranges. A nonempty intersection with a transformed/object
span expands to its entire opposite range; empty ranges stay empty. Repeated
source fragments are deduplicated, so a visual deletion cannot accidentally
replace unrelated source between reordered occurrences. Callers normalize a
backward selection before range lookup while retaining its anchor/caret direction.

`ApplySourceEdits` requires the exact immutable expected SourceSnapshot and the
current Document revision. Numeric revision equality and equal foreign spelling
are insufficient; `SourceSnapshot::IsSameRevision` compares immutable ownership.
Edits use ascending disjoint source ranges; touching ranges are allowed but two
edits with the same start are rejected. Replacement strings are borrowed only
for the synchronous call. Validate ranges, replacement Unicode and resulting
capacity, stage one replacement envelope preserving all untouched gaps, then
delegate future-selection/join validation and publication to Document.Replace.
A source change records one revision/history entry; unchanged spelling only
updates a valid selection. Explicit checked refusal preserves source, selection, revision and both histories;
an unexpected exception instead follows host fatal diagnostics. This helper does not bypass a retained control's editable,
notification or lifecycle guards. RichTextEditor exposes its own ApplySourceEdits
adapter through the existing Changed/SelectionChanged path, enforcing those
guards and invalidating stale parser/geometry access before notification. It
preserves the pure helper's single history entry and exact source coordinates.
Command-state list membership covers the complete selected source interval,
including nested items and unlisted gaps, rather than sampling only endpoints.
The query uses a small bounded stack and parent-link recovery at deeper nesting;
the latter may add ancestor-depth work. It does not allocate or build edit strings.
Heading availability shares the planner's source and container-prefix admission,
including task-list restrictions, Setext conversion and resulting source capacity.
Its prefix proof uses a bounded stack with parent-link recovery at deeper nesting;
the recovery can add ancestor-depth work. Inside resolved footnote definitions,
an unprepared positive command availability remains unknown until the planner's final physical
prefix checks can also be proved without constructing edits. Consumers needing
exact availability for an arbitrary command and its payload may call
`PrepareMarkdownCommandState` on the owner thread, then read the same request
with `QueryMarkdownCommandState`. Preparation uses the actual command planner,
owns the request payload and keeps at most one result. Allocation follows the checked/fatal failure contract.
It does not commit an edit or notify consumers, and preserves the previous prepared result on explicit checked
refusal. An unexpected exception must not become a recoverable preparation result. A false preparation result means the owner or semantic input
is currently unavailable. Query remains allocation-free: an unprepared request
has unknown availability unless a cheap proof applies, while a matching prepared
result reports the planner's exact availability. The key includes source and
syntax identity, selection epoch, attachment, path policy and the current table
caret site and geometry. Source, selection, presentation, enabled, read-only,
attachment and geometry retirement discard the cached result. Composition
always refuses command execution and reports unavailable during composition;
if it ends without changing the keyed inputs, the same prepared result remains
valid. Consumers must prepare again when a key changes.
When a focused native input session has an active or indeterminate composition,
command-state availability is false for every structural command, matching
execution; current style and list presentation remain queryable.
At the start of a heading's visible content, `JoinBackward` removes its ATX or
setext heading spelling through the same structural heading conversion; inside
the heading it remains unavailable. The operation is a single undo transaction.
In Rich view, a Backspace at that boundary can arrive before preparation for a
preceding grapheme deletion. When the source change is a tracked deletion confined
to the heading's first body line, the editor preserves the structural Backspace.
It validates the retained heading against the source change and applies the
marker edits to the exact current revision. Erasing all visible ATX title
content removes its opening and closing heading markers in the same edit.
Preserve the enclosing prefix and physical line ending. Delete at a plain
paragraph's end can join the following ATX sibling and preserve its authored
inline formatting. Undo restores the original direction of the selection.
Explicit source editing and source fallback use their visible source ranges.
A Ctrl word deletion can reuse the
retained inline ownership after an exact tracked visible erasure. It is a single edit and removes
formatting delimiters when their visible body becomes empty.

In current Rich geometry, Home and End use the displayed line. End and a trailing-edge pointer hit
retain upstream affinity at a soft wrap. Both the painted caret and text input caret geometry use
that affinity. Vertical arrows use the same visual line and keep their preferred horizontal position.
Ctrl+Up and Ctrl+Down navigate visible paragraphs. Ctrl+Shift+Down extends to the current paragraph
end, then the next paragraph end. Ctrl+Shift+Up extends to paragraph starts. Ctrl+Home with a collapsed
caret goes to the first graphical insertion site, so Backspace can demote a leading heading. Shift
retains the selection anchor. Document-extending shortcuts retain exact source endpoints. Source
views use logical source lines for Ctrl+Up and Ctrl+Down. Table cell ranges keep their own Shift+Arrow
navigation.

At the first paragraph of a quote, a backward join outdents the entire quote
only when its outer prefixes are proven; parser-owned lazy continuation lines
remain exact. Otherwise it leaves the source intact. The nearest quote or list
container determines which level is removed. At a task label boundary reached by a tracked
first-line erasure, Backspace can also use the retained join plan while geometry is pending.
Validate the current source, exact visible boundary, and that all edits and the resulting
caret precede the erased text. For sibling items, keep the previous checkbox and join their
labels in a single Undo step separate from the grapheme erasure.
`SourceSnapshot::LocationAt` and `RichTextEditor::GetSourceCaretLocation` return
zero-based logical source line and UTF-16 column, treating CRLF as one break.
They visit immutable source pieces without allocating or flattening, in time
proportional to the inspected prefix. Invalid snapshots, offsets and edit
boundaries have no location; visual wrapping and reordered content do not alter it.
`GetPreparedCaretWordSourceRanges` requires current prepared layout and returns
the caret's UIA word expanded to complete Unicode graphemes as source-owned
ranges. Hidden delimiters and generated display text do not become source;
transformed spans retain their complete source owner and disjoint ranges stay
separate. Queries copy a local prepared-display window, expanding only until
word and grapheme boundaries are proved; an unusually long word or cluster may
require the full bounded display. A stale layout or storage failure
returns no result.

### Semantic document preparation (M4c bounded preview)

RichSemanticDocument.h defines an immutable SemanticDocument and an owner-serialized
SemanticBuilder. This CPU component does not enable the retained renderer by
itself. Begin retains immutable MarkdownSyntax; Advance
resumes block/inline events and publishes one complete map, style partition,
role graph and ordered geometry-paragraph metadata. Held publications remain
immutable. Identical syntax ownership coalesces; a different syntax object with
an equal numeric revision remains a different request. Failed Begin preserves a
previous pending request; failed work retires staging and preserves publication.
Cancel keeps publication; Clear releases builder ownership without invalidating
held documents. No worker, graphics object, HWND or timer belongs to this service.

Admission bounds the combined block/inline graph to 32,768 nodes and geometry
paragraphs to 4,096, in addition to Document and SourceDisplayMap capacities.
These are preview admission limits, not larger-document or all-input latency
qualification. Counted source NUL is retained by Document/codecs/text services;
the Markdown normalization rules replace it only in the derived display value.
Each event is counted; leaf normalization, value tokenization, image alternative
flattening and final map/index construction are bounded indivisible operations,
not hard time deadlines. Empty/padded cells use generated content; amplification
must fail before SDK work. Ordered list numbering visits each sibling once.

Every resolved Text/Code/Html value must be reproduced from normalized source
tokens before publishing its interior map. Literal URL labels retain contextual
entity/escape spelling; ordinary Text decodes lexical references/escapes. Code
retains opaque spelling, normalizes line endings to spaces and hides its fences
and standard trimmed spaces. Removed container prefixes stay outside glyph spans.
Virtual tab columns are generated, not duplicated source ownership. Soft breaks
default to flow spaces; opt-in `SoftBreakPolicy::LineBreak` displays them as
line breaks while retaining the exact source range. Hard breaks remain line
breaks. Changing this policy retires the semantic publication without changing
source or history. Generic source fragments
do not by themselves implement grammar-aware line joining or empty-format cleanup.

#### Block-incremental semantic projection

A `SemanticBuilder` with a current publication prepares the next syntax from it. A publication stores its elements,
geometry paragraphs, headings, navigation, diagnostics, display text, spans, style runs and source format runs as one
immutable body per top-level syntax block (plus one for the footnote footers), every value relative to its block:
display offsets to the block's display start, indices to its first records, source offsets to its top-level node and
syntax indices to that node's index. A two-level index holds each block's bases: leaves of 16 to 64 blocks whose bases
are relative to the leaf, and a root with each leaf's absolute bases (the node bases come from the publication's own list
of top-level nodes). A reader adds the bases, so every record and every map query returns what flat absolute storage
returned; an in-order read keeps the block it last read and any other read searches the index. The three partitions
(spans, runs and source runs) keep their pieces merged inside each block, and the index records whether a block's first
piece continues the previous block's last by the builder's own merge rule, so the merged records and their indices equal a
fresh build's. An element's name, destination and title are read from its block's display text, from the current syntax's
source or from the block's own string pool; heading slugs live in a small table per block.

The two sources' common prefix and suffix form the edit envelope. Top-level blocks are paired by range: leading blocks
with the same kind and source range inside the prefix, and trailing blocks with the same kind and range shifted by the
length change inside the suffix. Only the blocks between them are built from syntax, into per-block staging, and turned
into bodies at publication; every paired block is the previous publication's own body, shared by reference: no element,
display unit, span, run or record of it is copied, so building and copying are both proportional to the edited blocks,
not to the document. Only the leaves holding the rebuilt blocks and the first block after them are re-chunked, the other
leaves are shared, and the root is rewritten. That is what a keystroke copies (`semanticBytesCopied`): the index entries
of the shared blocks in the re-chunked leaves, the root and the document-level math, image and diagram records. On
`FX8` it is at most 24 KiB (about 12 KB measured), and on a document whose index root is largest it grows with the
number of leaves, as stated below. A trailing paired block is shared only when the state where its output starts (last
display unit, pending native HTML insertion) matches; otherwise that block is rebuilt and the next one is tried. A
heading edit that renumbers later slugs gives those blocks new slug tables while their bodies stay shared. Blank trivia
that is not one unformatted source run keeps its pieces in the block after it, which is then never shared. Each rebuilt
block is admitted with the public map rules, and a publication whose spans leave a block's range (the footnote footers)
is admitted whole. A paired block is shared only when its top-level node lies at the same place of the same stored block
of the parse (compared by pointer: the parser shares an unchanged stored block, which is immutable), so its whole subtree,
every record and every block identity, is the one the old body was built from; a block of a parser's reparsed window, or
of another parser, is built again. Debug and Release decide this with the same code. Debug then checks every element and
paragraph of every shared block against the new syntax (kind, shifted range, subtree and block identity); that check
decides nothing: it counts, and the test programs fail the test under way and the suite on any failure.

The display obeys one rule at span edges, and so at block seams: a CR that ends a span is never followed by an LF of
another span. A run of CRs that ends a block's display, or that another span's LF would follow, is shown as transformed
LFs over the same source (one line break each, as its CR line ends were), so a block's display never ends with a CR and no
CR LF pair is split between two spans, which the public whole-map admission refuses.

The result must equal a fresh build of the same syntax: every element, paragraph, heading, navigation target,
diagnostic, run, source format unit and native object record, and the map in both directions at every offset. Element
indices, syntax node indices and block identities are those a fresh build assigns. Constructs with document-wide effect
build the whole document and count the cause: footnotes or footnote references in either revision; a link reference
definition, front matter or (with the extension) an abbreviation definition in an edited block; a refused object, record
or diagram admission, or an admission or definition-list capacity margin a copy could change; a scoped source block,
source region, native fallback or changed disclosure override; and blank trivia before the first shared trailing block
that keeps format pieces (`Structure`). A parse whose stored blocks are not the previous parse's (another parser, a
cleared parser) shares no block and builds every block again. A different profile, extension set, label set or soft-break policy has no compatible publication. Previous
publications stay immutable: a held publication reads the same after the next edit, and a shared block is the same
body in both. The document-level math, image and diagram records are copied into each publication (immutable formula
trees are shared); a copied diagram model carries the new syntax revision, as a fresh build's does. The publication
records one block cut per top-level block (where its output starts, and which old block it was shared from) as the
old-to-new pairing later
preparation stages follow instead of an identity map of all nodes. Pairing assumes that every node of a reused top-level
subtree moves by the same index offset as its top-level node: an incremental parse must keep that numbering or replace
the pairing, or every edit becomes a full build counted as `Structure`. Every publication, copied or built, is checked
against the public map admission rules in every configuration before it is published, and a refusal is a fatal
contract failure ([failure handling](../Core/Core_FailureHandling.md)).

What a keystroke builds, shares and copies, with the limits that are stated and not met (plan item W7.1). On `FX8` (7,936
units by default, 65,280 units in full) a one-character insert or an Enter press builds at most the edited block's elements
plus the document root and writes at most its display units, copies no element or display unit, copies at most 24 KiB
into the semantic publication (`semanticBytesCopied`) and parses a window of blocks that copies no node, at most the
enclosing top-level block plus the next in source units and at most 24 KiB beyond the blocks it rebuilt
(`markdownBytesCopied`); every block it does not rebuild is the previous publication's or parse's own, and neither side
falls back to a whole-document build or parse on these inserts. The 24 KiB figures are committed for `FX8`, not for every
document. They are not met in three places. (1) The index root is rewritten on every edit and grows with the number of
blocks: a document at the editor's cap made of the smallest blocks writes 68,584 to 71,288 bytes of parser index per insert
(about 65,500 blank lines, one block each, 1,024 leaves, mostly the 64 KiB root; the most at the document's end and on the
last block of a leaf, where two leaves are rebuilt). The semantic root, measured at the cap over the shapes that reach the
most top-level blocks (`TestSemanticSeamIndexAtTheCap`): a shape with paragraphs publishes at most about 4,080 top-level
blocks (`MaximumParagraphs`), 64 leaves and a root of 5,632 to 5,720 bytes, and an insert copies at most 12,688 bytes; link
reference definitions, which make no paragraph, publish 9,362 top-level blocks in 65,534 units, 147 leaves and a root of
12,936 bytes, and every edit of them is a whole build (`References`). (2) A document whose list items hold the
inserted text, such as FX8 with a list added, copies 201 source units on average and at most 222 for an insert in a
list item against 121 to 160 for its enclosing block and the next, the price of the rule that bounds the text a publication keeps alive (a block keeps its
parse's buffer only if it uses at least half of it). The parser's index at the cap and this list document are limits the
developer accepted on 30 November 2026. (3) An edit that changes a link reference definition, a footnote
label or the spelling of a footnote reference parses the whole text again and builds the whole semantic document, and the
first open of a document parses and builds all of it.

`SourceDisplayMap` stores no per-unit anchors. A semantic publication's map borrows the immutable syntax source, which
it keeps alive, and reads its display text and spans from the publication's blocks, which neighbouring publications
share; source-to-display lookups binary-search the primary spans, which
are already in source order unless the projection reorders them (a footnote footer) or more than 16 non-primary spans
follow one another, in which case the map also keeps their source order; a lookup visits O(log n + 16) spans. A map from the public `TryBuild` owns a copy of its source. Results equal the former dense anchors.
Since API revision 6 (plan item W7.1) a publication's map is a `SemanticDisplayMap`, not a `SourceDisplayMap`: it has
the same coordinate queries with the same signatures and results, but no `Source()` (the source is `Syntax()->Source()`,
and `SourceLength()` its length); its display text is a `TextSequence` read by unit (`DisplayUnitAt`) or by range
(`DisplayText(range, buffer)`, a view when the range lies in one stored piece), and its spans a `RecordSequence`. The
publication's records (`Elements`, `Paragraphs`, `Headings`, `Navigation`, `Diagnostics`, `Runs`, `SourceRuns`) are
`RecordSequence` values computed on read with absolute positions and indices; element and heading strings are views
borrowed from the publication. An out-of-range record index, display unit or display range is a fatal contract failure
(`E_BOUNDS`) in every configuration. Library code that needs a contiguous range of display text reads it through an
internal window over `Display()` that assembles only when the range crosses stored pieces.
Semantic geometry pairs previous boxes with new paragraphs by order within a bounded window (64 candidates of the kind,
256 boxes in all), or through the block pairing when alignment is lost, and compares a candidate layout's input with the document's display text and runs in
place before building any input copy.

#### Prepared objects across edits

Semantic geometry carries prepared native objects from its published generation into the next one, whatever document
that generation holds, so an edit outside an object prepares and uploads nothing for it. A carried object must be the
object a fresh preparation of the new document would build, so each kind carries only under a key that covers every input
its preparation reads:

| Kind | Inputs its preparation reads | Carry key | Rebuilt by |
| --- | --- | --- | --- |
| Raster image bitmap | decoded pixels (orientation and premultiplied BGRA applied at decode), the raster target | the same immutable `RichImage`, the same target, resource and typography epochs, factory and options apart from width | a new decode, another target or device, any option other than width (conservatively DPI too, although the bitmap is DPI-independent) |
| SVG raster | the SVG bytes and nominal size, the raster size in pixels (from width, DPI and authored size), the target's device | the same `RichImage` and raster width and height, plus the raster image key | a raster size change (a width below the image's size, DPI, authored size), another device |
| Formula | expression source, display or inline mode, font size at its position (body, code or heading), DPI, math, body and code font families, locale, absolute-unit scale, the DirectWrite factory; explicit colors bind brushes on the target | the exact source string the expression was parsed from, the mode and the font size, plus the raster image key | an edit inside it, a move that changes its font size (into a heading or code), any of those options, another target or epoch |
| Diagram | graph source, body font family and size, locale, reading direction and automatic direction, label width, absolute-unit scale, both factories, epochs; authored colors bind brushes on the target | the exact graph source with those options; the authored-color palette also needs the same target | an edit inside it, any of those options or epochs; the palette also by another target |

The keys rely on two purity rules that must stay true: a formula's expression is a function of its source alone
(`ParseMath` reads no macro, label, counter or other document-wide state; equation tags are explicit in the source), and
a diagram model is a function of its body alone (`NativeFlowchartParser` reads only the body). Diagram preparation reads no
DPI. Theme colors, text rendering parameters and the window's monitor are bound at paint, not at preparation, so they are no
key. A diagram model's `revision` names the syntax revision that parsed it and is not part of its content: a model is a
function of its source, so a diagram carries across revisions by source. Each previous object carries to at most one new
one, in document order: equal formulas or diagrams keep one prepared object each, as a fresh preparation gives them,
while equal images share one bitmap as they always do. Hit-testing, selection, hover titles and accessibility read the
new document and the new placements, never the carried object's previous element.

The carry reads only the published generation: never an abandoned preparation and never an older generation. A
preparation holds a shared reference to each object it claims; what it does not claim stays owned by the published
generation until the new one is published, when that generation and every unclaimed object are released. So deleting a
formula, diagram or image releases its prepared object at publication, not before, and the objects held never exceed
what the previous publication held plus what the new document adds. A superseded preparation (a further edit before
publication) releases only what it built; the next one carries from the publication again. Destroying the geometry
releases a pending preparation before the publication it reads. Only finished objects carry, so a published generation
never shares an object that another preparation still advances. The incremental-versus-fresh oracle's fresh scene
carries nothing (`SetFreshPreparationForTest`).

The role graph retains headings, quotes, lists/items, code, tables/rows/cells,
links, images, task objects and rules. Cells retain header/alignment/row/column
metadata. Source task markers and image alternatives are atomic source objects;
list markers and padding are generated. Destinations/titles are inert metadata;
no resource fetch, script, DOM or implicit navigation follows. The current pure
builder uses the bounded native HTML policy below, with balanced validation and
source-preserving literal fallback. Rendering, source caret sites,
structural commands are specified in M4e below. The semantic UIA contract is in
[input/accessibility](UI_InputAndAccessibility.md). The bounded M4f implementation
is [functionally qualified](../../Measurements/RichText/README.md);
physical IME/AT, native ARM64 runtime and D4c performance acceptance remain open.

`AccessibilityLabels` is immutable, callback-free configuration for library-generated
semantic names/help: footnotes, equations, diagram vocabulary/fallbacks, metadata
diagnostics and source-entry/exit hints. `SemanticBuilder::SetAccessibilityLabels`
and `RichTextEditor::SetAccessibilityLabels` accept a shared const dictionary;
installing a different identity schedules retained native or embedded preparation,
while reinstalling the same identity leaves settled work unchanged. The host
scheduling callback may retire the editor; it is the setter's final owner access.
Null uses byte-identical English defaults. Entries copy their construction-time
views and require a unique known `AccessibilityTextId`, nonempty valid UTF-16 with
no NUL and at most 1,024 units per entry. Missing entries use their English default.
Footnote name/help templates contain `{0}` exactly once. Return-reference
name/help templates contain `{0}` (reference ordinal) and `{1}` (footnote ordinal)
exactly once each, in any order; no other braces or format directives are accepted
in numbered templates. Other entries are literal text. Invalid configuration
must be refused explicitly before installation. Construction and preparation follow the checked/fatal allocation
contract; a constructor throw is not the validation protocol.
Native diagram headers and help include pie slice and Gantt task vocabulary,
identifying/non-identifying ER relationships and empty family diagnostics.
Timeline keeps the literal `timeline` keyword and uses the dictionary's
`DirectionLeftRight` and `EnterSource` labels for direction and source help.
Display and fenced math closing-delimiter diagnostics use
the same dictionary. Authored titles, labels, dates, values and TeX remain exact.

Changing dictionary identity retires pending/published semantics and stale UIA
children before rebuilding. Held documents retain their own immutable dictionary.
The same dictionary is a no-op. A retained editor preserves exact source, selection,
history, source-editing region and focus, and emits no text-change callback.
Authored names, labels, destinations, titles and descriptions remain authored
text; localization changes no visible projection or source/display ownership.
UIA reads use only immutable document data and invoke no application localizer.

These pure primitives remain independent of graphics. The explicit retained
rendering preview below consumes them. M4e adds source-exact structural editing;
semantic UIA uses the acknowledged document and prepared source-format runs.
Profile-only analysis keeps v0 rendering.

### Retained semantic rendering preview (M4d)

`SetMarkdownRenderingEnabled(true)` explicitly opts a RichTextEditor with a
non-null analysis profile into the semantic native geometry backend. The default
and profile-only analysis retain v0 pixels. Clearing the profile disables this
option. Source view always displays exact raw source; the requested Rich view is
preserved when semantic admission instead requires SourceFallback.
`GetMarkdownRenderingStatus` distinguishes Disabled, Pending, Semantic and
SourceFallback. `GetSemanticDocument` returns only the completed current syntax
owner's immutable CPU document and never prepares work. Geometry readiness is
separate: a completed semantic document can precede its SDK layouts.

The backend stages independent paragraph/cell DirectWrite layouts, styles,
indentation, equal-width table columns with declared physical alignment, RTL
column placement, quote/rule lines and code/image/cell outlines. Destinations are
inert; images display caller-supplied native pixels when available and otherwise
their owned alternative. The control does not download media. Links use
native underlining in inherited text ink. Generated list/task markers are preview
text; M4e task gestures commit exact source checkbox edits through the host.
Every host turn bounds SDK calls and metadata events independently. Layout,
row placement, source line indexing and element bounds must complete before one
publication; input/paint/geometry queries never drain staging. No HWND, worker,
timer, graphics device or scheduler belongs to this backend.

`ScrollSourceRangeIntoView` is a geometry query. It validates the current owner,
enabled state and source boundaries, then returns `false` while the prepared
layout is unavailable. Pending geometry is normal control flow: the query does
not throw, advance or reschedule owner preparation, or change scroll, selection,
history or source. With a current layout it retains the existing caret reveal
and source-range scrolling behavior.

#### Native markers, links and HTML (M4d.3)

RichTextEditor presentation is library-owned. `SetAppearance` MUST validate its
complete value before publication and preserve source/history/selection. The
default input frame, host body/code families, density inset and native line
spacing remain compatible. Opt-in borderless/window-background presentation,
centered maximum text width, font overrides, line-height multiplier and heading
scale or per-level heading sizes/heights MUST govern the same geometry used for drawing, caret, selection, pointer
hit-testing and accessibility. Invalid/nonfinite values cannot leave partial
state. Appearance geometry changes retire pending/current geometry; paint-only
changes invalidate pixels without reparsing or editing. Explicit line height is
font-size-relative (for example 16 DIP * 1.65); inline image/math ascent/descent
must still fit completely. Borderless presentation retains a keyboard-visible
focus outline and a persistent outline while focused in high contrast.

`RichTextLinkUnderlinePolicy::Always` is the default. `HoverOrCaret` MUST apply
the underline to a complete semantic link while the pointer is over an actual
visible glyph fragment or the focused caret is inside its source range. Blank
space within a multiline link's union bounds is not a link hit. Explicit
Underline style and high contrast MUST remain underlined. Pointer leave, scroll,
hide, detach and source/layout replacement MUST retire stale hover state.
Theme accent link ink is opt-in. Link decoration changes MUST preserve native
layout generation, source maps, hit geometry, source bytes and undo history.

Source search highlights are bounded source intervals, painted below selection
without changing source/history. Any source mutation clears stale highlights.
Focus mode is optional: inactive paragraphs use subdued ink while the caret's
paragraph retains normal ink. High contrast disables dimming. Neither feature
introduces a worker, timer, HWND or idle activity.

Native no-wrap prefix measurement establishes a shared maximum marker advance
per list. Ordinary marker/body layouts share a first baseline; wrapped lines and
loose continuation paragraphs retain the body's leading text edge. Nested list
gutters accumulate with the existing bounded container indentation, mirror for
RTL and apply to nested table frames/clips as well as glyphs. Existing standalone
marker rows before first-child list/table/code/HTML/rule blocks remain explicit.
Marker and body layouts count separately toward the 4,096 native layout ceiling.
Owned checked/unchecked task glyphs MUST use the same monochrome symbol face
(`Segoe UI Symbol`) within marker layouts. Their advance, baseline and hit-target
geometry MUST be independent of checkbox state: toggling cannot move the bullet,
body caret or wrapping, including a list with only one task. Generated ordinals
and body text retain the requested fonts; ordinary body Unicode is unaffected.
Generated marker ink has no owned source selection glyphs. Native movement across
boxes preserves logical direction; equal ACPs are separate stops only for explicit
source sites such as padded cells. Home on a text body uses its text edge;
Ctrl+Home retains the exact raw document start.

Only the following native HTML subset is projected. Tag and attribute names use
ASCII case-insensitive matching; opening/closing tag identities must balance.

RichTextEditor font zoom is an owner-thread presentation option in `.25..4`.
It scales inherited/explicit body, code and heading font sizes, clamping the
effective configured sizes to `1..512` DIP. It preserves source, selection,
history and focus and is allowed in read-only views. Ctrl+wheel and Ctrl+Plus,
Minus and zero adjust/reset the same option. Non-finite/out-of-range public
requests refuse atomically. Optional `sourceMonospace` uses the configured code
family/size in Source view; false retains the existing body-font presentation.
`tabStopDip` is zero for the SDK default or `1..4096` DIP, independent of the
number of spaces inserted by source Tab commands. All typography options are
part of retained layout/reuse keys and require owner preparation before drawing.

| Form | Native behavior and validation |
| --- | --- |
| b, strong, i, em, u, s, del, code, span, kbd, ins | Attribute-free nested styles: bold, italic, underline, strike, code font or a transparent span. Keyboard text uses the code font; inserted text is underlined. |
| mark | Attribute-free highlighted text, combinable with the nested styles above. Source delimiters remain hidden with exact source ownership. |
| sup, sub | Attribute-free text scripts use a 0.75-size native font and a shifted baseline, retaining every authored source ACP, selection and undo operation. Ordinary nested inline text styles and links are supported; nested conflicting script tags and embedded images or math keep the complete leaf literal. Color-font runs require a compatible color-glyph render target; if unavailable, that HTML leaf alone falls back to exact source and retries when its target changes. |
| img, img/ | Exactly one quoted src, optional quoted alt/title, and no other attributes. The complete tag owns one atomic image alternative and uses the ordinary bounded image resource pipeline. |
| hr, hr/ | One standalone attribute-free rule in its HTML block, with only surrounding whitespace. It uses native thematic-break geometry, accessibility and source editing. Inline or attributed forms remain literal. |
| a | Exactly one quoted href and optional quoted title, with no other attributes. Destination/title references are decoded; the resolved label is an inert underlined link. |
| br, br/, br / | Attribute-free void break, mapped atomically from its complete raw tag to one native LF. A closing br tag or another self-closing style tag is unsupported. |
| p, div, h1-h6, pre | At most one outer wrapper in an HTML block, outside which only whitespace is permitted. `p` and `div` optionally accept one quoted `align` attribute with `left`, `center`, or `right` (case-insensitive), interpreted as physical paragraph alignment in either reading direction. Paragraph/heading/code presentation uses existing native styles; nested/sibling block wrappers and other attributes are unsupported. |
| details, summary | A complete HTML block with one outer `details`, optional bare `open`, and one nonempty first-child `summary` is a bounded disclosure. The summary accepts native inline text styles but not links or images; the body accepts the ordinary inline native HTML subset and no nested block wrappers or disclosures. A summary click, Ctrl+Tab then Space, or UIA ExpandCollapse changes editor-owned view state without changing source, selection, revision, or history. Closed bodies remain in exact source and Source view. Override state is bounded to 4,096 block identities, follows surviving incremental identities, and is retired on full source replacement. Malformed, empty-summary, unknown-attribute and other unsupported forms retain the complete literal leaf. |
| `<!-- ... -->` | Complete comments are hidden; their bodies are never scanned as tags, Markdown or entities. Their exact source remains available in Source view and raw ACPs. |

Semantic script admission determines `ID2D1DeviceContext7` availability once for each new preparation that
contains scripts and has a supplied raster target. It captures that capability before cooperative image work
retires the staging raster. All subsequent paragraph decisions use the captured value. Compatible prepared
reuse and paragraphs without scripts perform no admission query. Color-font scripts retain their native
Markdown/HTML presentation on capable targets; legacy or absent targets preserve the existing exact-leaf
source fallback. Noncolor scripts remain supported on legacy targets. An unexpected query HRESULT fails the
staged preparation with that result and preserves the previous complete publication. Cancellation, target
replacement and reflow retain source ownership, selection, history and the ordinary retry contract.

RichMarkdown additionally recognizes a block quote beginning with a standalone
`[!KIND]` line as a callout. Supported case-insensitive kinds are note, tip,
important, warning, caution, info, todo, success, question, failure, danger, bug,
example and quote. A plain authored title may follow the marker; `+` or `-`
immediately after `]` makes the callout initially expanded or collapsed.
Titles are at most 256 UTF-16 units and the heading line at most 512; unsupported
kinds, formatted titles and malformed headers remain ordinary quotes. The native
view shows an icon, bold title and theme-accent bar, using text ink in high
contrast. Foldable titles use the same mouse, keyboard and UIA disclosure action
and bounded per-view state as HTML details. The original marker, quote prefixes,
body, selection and history remain authoritative. CommonMark/GFM profiles do not
apply this extension. The header line is projected once, as the title: when the
rest of the first paragraph is shown as a literal leaf (unsupported inline HTML),
that literal starts after the header line, exactly where its ordinary text would.

One leaf permits at most 4,096 tags and 32 simultaneous opening tags. Unknown
tags, declarations, attributes (including class/style/events), malformed,
crossed or unclosed tags, depth/tag overflow, overlapping Markdown/native anchors
and ineligible HTML destinations reject the complete leaf before any tag is
hidden. The resulting leaf contents use literal monospaced presentation after
ordinary outer Markdown container normalization. This is a local literal policy;
the retained backend can still report Semantic. SourceFallback is reserved for
the existing whole-document/native-admission path.

HTML destination eligibility allows http, https and mailto schemes plus empty,
relative and fragment values. Decode references first, then reject ASCII spaces,
C0/C1 controls, quotes, angle brackets, backslashes and other schemes. These values
remain inert metadata: the control resolves no URL, opens no resource and makes
no network request. Image src additionally permits file URLs and excludes mailto;
decoded alternatives remain literal text. Only explicit caller-owned image requests
can load pixels, with the existing local-path admission and default-disabled remote
policy. Other HTML structures, including HTML lists/tables,
remain literal; their Markdown counterparts retain their native behavior.

Valid inline HTML preserves surrounding Markdown inline semantics. HTML-block
contents preserve normalized whitespace/EOLs and treat Markdown spelling as text.
Character references use the pinned syntax decoder and atomic raw token ownership;
decoded markup characters remain text and are never scanned again as tags. This
policy implements native text presentation, without browser DOM/CSS layout or
recovery semantics. Fenced/inline code and image alternatives retain their existing
literal ownership. Empty balanced HTML records a real interior insertion site;
typing changes exact source between the retained tag pairs in one undo transaction.
Semantic roles/styles do not replace raw TSF/UIA ACPs. Link invocation and full
structural commands follow M4e below; semantic style accessibility uses source
Format units and the acknowledged publication under the input contract.

Selection, composition, text-service rectangles and source-range scrolling use
the map's actual fragments, including atomic transformed/object spans. Hidden
syntax receives no glyph rectangle. Source line units partition raw ACPs in
document order, including original EOLs/trivia; cells have their own wrapped line
units. A wrapping atomic object remains one source unit rather than overlapping
intervals. Source caret sites are separate from glyph ownership. The block
recognizer records physically empty and container-only lines with their exact
raw source/EOL range, insertion ACP and current container owner. The native
backend cooperatively merges empty caret boxes with semantic paragraphs/cells;
code-body empty lines reuse their existing SDK geometry. A definitions-only or
empty document still has a native caret, and source EOF has its trailing line.
An empty list marker reuses its marker paragraph instead of adding a second row.
Source line units retain the preceding line's closing syntax/EOL, the empty
physical line's complete original EOL, and one final empty EOF unit. A trailing
caret site must not create an additional unit containing only leftover EOL text.

Empty and padded cells retain native visual site affinity when several sites
share one raw row-end ACP. Pointer placement, logical Left/Right, Home/End,
vertical navigation, caret scrolling and text-service caret bounds use that
affinity. It survives same-source reflow/retirement and unchanged text-service
synchronization; source replacement, explicit selection or mode/profile changes
clear it. It never becomes document text, a virtual ACP or an undo entry.
Noncollapsed source range bounds still contain only owned glyph fragments.
All native marker/body/paragraph/cell/caret layouts share the 4,096-layout ceiling;
overflow selects exact source fallback once for that immutable syntax.

Collapsed visual deletion expands a source caret inside a transformed/object
token to the complete owned token and commits mapped fragments in one source
transaction. Programmatic replacement and TSF retain exact raw ACPs. Generated
separators require the explicit compatible M4e join policy. M4e owns
empty-format cleanup and padded-cell materialization. An empty cell
scaffold has no owned token to delete; an empty physical source line uses raw
Unicode graphemes and whole CRLF for ordinary deletion. Typing and text-service
imports retain exact source replacement semantics. Semantic typing at a padded
site instead materializes the selected cell at its real row-end ACP. Pending geometry uses
exact source graphemes rather than applying v0 grammar to another dialect.

A semantic length/admission rejection records the exact immutable syntax owner,
retires staging and prepares exact source geometry once. It preserves requested
mode, source, selection and history; idle turns do not retry that revision. A
source/profile/opt-in change permits a new request. Allocation/SDK/internal
invariant failures remain failed preparation and must not self-reschedule. Checked HRESULT failures in a native
host are cached per control until an explicit request or resource/typography epoch change; they must not withhold
healthy siblings' frames or keep the host globally pending. A failed control consumes no stale document geometry.
Its first attempt in an episode reports the HRESULT once, while later unrelated paints leave it idle. A request
issued reentrantly during preparation remains pending rather than being lost to the failed predecessor.
Embedded preparation still returns the failure and withholds composition. This rule concerns checked refusals;
unexpected C++ exceptions, including `std::bad_alloc`, retain the fatal failure-policy contract.
An expected native object refusal MUST retain its typed capacity or unsupported
cause through semantic rebuilding. `MathCapacity` and `DiagramCapacity` describe
geometry/storage limits; an unavailable native operation or target retains the
corresponding unsupported diagnostic. Accessibility HelpText MUST explain the
same cause as the source-owned semantic diagnostic; it MUST NOT replace a capacity
reason with generic native refusal wording. Fallback records bind the exact source
owner and cause, participate in publication identity, and retain both when an
unrelated tracked edit shifts an unchanged owner. Invalid causes/ranges MUST
leave pending work and the previous publication unchanged. Per-element refusal
preserves neighboring semantics, source, selection and history; unexpected
native HRESULTs and C++ exceptions retain their separate failure contracts.
Native/embedded resource, accessibility, gallery and platform qualification stay
explicit in the WIP plan; this opt-in does not close M4 as a whole.

RichTextEditor analysis is opt-in through `SetMarkdownAnalysisProfile`; null
disables it. The default and formatted pixels retain their v0 behavior. Analysis
uses ControlHost turns before geometry, with a shared 4,096-operation parser and semantic-builder budget per turn. The semantic builder may start in the parser completion turn only with its remaining budget.
`GetMarkdownSyntax` never advances preparation and returns only a completed current
source/revision/profile, or null. Source edits invalidate current-result access
immediately, cancel pending analysis and preserve held immutable revisions.
Profile changes preserve source, selection and undo/redo. Hiding, zero extent,
rebinding and resource retirement cancel pending work. No extra worker/HWND/timer
is permitted in either host. Completed pure analysis is independent of geometry.

Document, codecs, semantic source ownership and text services preserve counted NUL.
CF_UNICODETEXT refuses copies containing it without changing source or clipboard;
this clipboard transport limit does not narrow source admission. Physical-input,
capacity/performance and complete extension qualification remain separate.

The bounded base block-tree/identity slice is qualified in the
[M2 evidence packet](../../Measurements/RichText/README.md):
568 independent block-section expectations, all source inputs, native/embedded
behaviors, Unicode edge identities, prefix-work/resource/failure predicates,
57 ordinary x64 scope obligations, six builds and 324 exact raster pairs pass.
Inline/extension/semantic acceptance stays open. ARM64 is compile-only; source
limits and indivisible-work caveats above remain normative.

### Source-exact structural editing (M4e)

`RichTextCommands.h` MUST build owned immutable command plans from current syntax,
snapshot/revision and directional source selection without parsing, advancing
preparation or calling a host. Applying a plan MUST validate those exact source
and selection identities and commit all replacements through the M4b transaction.
Unchanged source bytes and EOLs remain exact. One undo/redo restores source and
selection. Rejection/allocation/capacity failure preserves source, revision,
selection, undo and redo. Identical edits and cell navigation add no history.

The retained Execute/ApplyMarkdownCommand API requires editable semantic Rich
view and current analysis; composition/pending analysis/incompatible targets
return Unavailable. Stale plans return an explicit refusal before mutation. No command synchronously
reparses or prepares native geometry. Changes publish through existing host text
services and may reenter/retire their owner; no continuation may touch a retired
owner. Pure command plans carry no host binding.

List commands continue/exit markers, change selected sibling list kinds,
indent/outdent one level, and join compatible single-paragraph siblings/plain
paragraphs. They MUST preserve unaffected sibling numbering, task spelling,
labels and line endings. Marker digit-width changes move owned continuation/
child indentation. Nested ambiguous tabs, missing lazy prefixes and incompatible
subtrees reject the whole command. Heading levels 0..6 edit ATX/setext markers;
ATX conversion prefixes each affected physical content line, with empty source
sites admitted and task/heading conflicts rejected.

Style commands own Markdown strong/emphasis/strike/code delimiters, preserve
existing nested syntax and safe spelling, protecting literal punctuation from
altered delimiter/block contexts, and split enclosing styles around
partial selections. Code conversion MUST use resolved source-unit values and
escape punctuation when removing code so literal text stays literal. New
cross-line code spans, partial multiline-code removal and image/HTML conversion
are unavailable. Link commands own only label wrappers/metadata; reference
definitions remain untouched. URI/autolink labels MUST retain their
literal Unicode values when retargeted. Unlink MUST escape literal punctuation
as needed so GFM does not recreate the same automatic link or expose a new block.
Validated native anchors preserve quote/case/
attribute trivia when changing href/title. Removing an opening HTML-block anchor
MUST be rejected because it would reinterpret the literal block body. Marker
deltas use tab columns; relocating an owned marker tab across stops is
unavailable. Destinations obey the native inert
URI policy. Task commands edit only state units for existing tasks, invert each
selected task, or insert task markers where permitted by the explicit dialect.
Removing task syntax MUST reject a literal label that would be reinterpreted as
another block marker; it must not silently reformat that label.
Task state and insertion offsets come from the first paragraph's actual source line, including an empty
list-marker line followed by an indented paragraph. They MUST NOT be inferred from the marker line's end:
LF, CRLF and CR terminators and container indentation remain intact. A multi-item toggle validates every
actual checkbox before publishing the one transaction. Converting a following-line task to a non-task list
kind is unavailable when opening-marker removal and continuation indentation do not have one proven owned
range; decline the complete selection without partial edits or history.

Rich Markdown Enter defaults to the existing raw-newline continuation policy.
Opt-in `MarkdownEnterPolicy::NewParagraph` inserts an EOL, the proven container
prefix, a second EOL and the prefix again in an ordinary paragraph. List and
opaque-code continuation retain their existing policies; Shift+Enter remains a
hard break. The request's Enter policy is part of prepared command-state identity.
Source view and pending-analysis fallback retain their existing raw insertion.

Enter at the end of a prepared ATX or Setext heading starts the following
editing line after the complete heading. It preserves closing hashes, underlines
and the owning quote or list continuation. Enter and Backspace at a prepared,
empty ATX heading both remove its owned markers in one undoable edit and keep
the caret on that line.

GFM table commands create/remove tables, insert/delete rows/columns and edit or
navigate cells. Unaffected cell/escape/alignment/pipe/EOL spelling MUST survive.
`InsertTableRow` inserts below the active row. `InsertTableRowAbove` inserts
before a body row, immediately after the separator for the first body row.
It is unavailable on the header. Row insertion places the caret in the first
new cell. `InsertTableColumn` inserts to the left of the current cell and
`InsertTableColumnRight` to the right, with the caret in the added header cell.
The added column uses an unaligned delimiter. Appending a blank column or
moving into a padded slot may require a closing pipe on the edited row to
distinguish an empty final cell from the preceding cell's closing delimiter.
Header deletion promotes the first body row while retaining the delimiter row;
last row/column deletion removes the table. Padded cells materialize only the
missing raw delimiters/cells at their real row end; targetCell indexes the exact
syntax to disambiguate equal ACPs. Navigation keeps native visual affinity;
forward navigation from the last cell appends a row. Limits are 64 columns,
256 body rows, 4,096 declared cells and the existing 64 Ki UTF-16 source cap.
New structure uses local EOL, then first document EOL, then CRLF. Cell source
must be single-line Unicode with escaped pipes and no dangling escape.
`SetTableAlignment` changes only the selected column's delimiter colons, retaining
its hyphen and surrounding whitespace spelling. `MoveTableRowUp/Down` exchange
adjacent row contents, including the header, while retaining each physical line's
container prefix and EOL. A sparse promoted header gains the missing empty cells;
a wider one extends the delimiter within the declared table limits.
`MoveTableColumnLeft/Right` exchange adjacent raw cells
and their delimiter alignment in every row; implicit empty cells are materialized
only when needed. Boundary moves and selections outside the owned row or cell
are unavailable. Directional selection follows the moved content. These commands
use the same syntax-local `targetCell`, atomic source transaction and undo path.
An application clipboard hook can pass counted Unicode text to `InsertTable`
with `tableInputFormat` set to TSV or CSV. The first record becomes the header,
short records are padded and a final record terminator does not add a row.
Double-quoted fields allow separators, CR/LF and doubled quotes; malformed quoting
is rejected atomically. Literal cell text is encoded as Markdown, including
numeric character references for spaces and line breaks. Quoted CRLF and CR
normalize to LF in the resulting cell text. The same table limits
apply to input and generated source; preparation keys the format and exact text.
Delimited SetTableCell reuses this codec and replaces cells in a rectangle
starting at the addressed cell. Every record must have the same width, and the
rectangle must fit in the table's existing declared rows and columns. A paste
materializes implied cells only inside the affected rows, preserves the header
delimiter, unrelated cells, prefixes and line endings, and commits one undo
transaction. The caret remains in the first pasted cell. Ragged, malformed or
out-of-bounds blocks leave source, history and selection intact.

Native Ctrl+V uses this rectangle edit for tab-separated Unicode text at a
collapsed caret in a current Rich table. File and bitmap paste retain their
precedence. Other positions and the literal-paste command retain their own paste
behavior.

A drag across cells or Shift+click in the same table selects an inclusive
rectangle. Shift+Up/Down extends by row. Shift+Left/Right extends an active
rectangle by column or starts one on crossing a cell boundary. Cell identity
comes from the acknowledged layout and includes empty and padded cells sharing
source offsets. The editor paints the full cell frames, including wrapped rows.
`GetTableCellRange` reports zero-based inclusive coordinates separately from the
ordinary text selection. Escape clears the range and leaves the active cell caret.
`TrySelectTableRange` accepts Row, Column or Table for the current cell or active
range endpoint. Include the header and generated cells, even for one-cell ranges.
Use the first and last logical cells in the scope. Reject a foreign host, stale
geometry, a nonempty ordinary text selection, source editing or read-only text.
A temporary read-only toggle preserves the pending reveal state so an offscreen
selection cannot pull the viewport away from a floating tool.
Ctrl+V or Ctrl+Shift+V over a range accepts plain TSV of the exact selected size.
Delete or Backspace clears the contents through the same one-transaction planner.
A rejected paste leaves the table, caret, range and history intact. Source edits,
programmatic selection and changes to Source view retire the rectangle.
Alt+Up/Down moves the selected physical line within its paragraph, or a whole
adjacent sibling list item including nested contents, as one source transaction.
Source mode moves physical lines directly. Selection follows its original text;
mixed ownership, list boundaries, active source sessions and composition refuse
the action. Original list markers are not renumbered automatically.
A sibling move MUST reject either item when its opening physical line also contains an ancestor list-item
or footnote-definition marker. Check both swapped items; ordinary repeated quote prefixes and nested items
whose parent opens on an earlier physical line remain movable.
Paragraph moves require identical proven container prefixes on both physical lines. Reject swaps that expose
a list/code/HTML/quote/math opener, link-reference definition or setext/table delimiter as block structure;
ordinary paragraph lines and safe internal continuations remain movable. Original source and history remain
unchanged on refusal.
`RenumberList` explicitly numbers the current ordered sibling list from its
first marker or the requested `listStart`, preserving punctuation and adjusting
owned continuation indentation when marker width changes. It rejects overflow
or ambiguous indentation atomically and is one undoable transaction.
Tasks default to `EditableOnly`. An application may opt into
`AlwaysInteractive` to permit pointer, focused Space and UIA Toggle actions on
an enabled read-only editor. Each action changes only the exact task marker and
records one undo transaction; other source edits remain read-only. Undo becomes
available under the normal editable policy. Composition, stale publication and
disabled controls still reject actions. Policy changes retire old task peers.
`VisitSemanticWords` enumerates complete prose words intersecting a requested
display interval with borrowed text and source fragments, using the existing
Unicode word/grapheme policy. It excludes generated text, code, literal HTML
blocks, metadata, URLs and native objects; supported inline HTML styling keeps
its visible prose. `CountWords` applies the same policy to the full immutable
semantic document. Word admission and native/UIA word navigation classify complete
supplementary letters/digits with the pinned Unicode 17 alphanumeric data, preserving
the legacy BMP Windows classification. Adjacent BMP/supplementary letters share one
word; emoji are not admitted as letter/digit starts. Source/display ranges never
begin inside a surrogate pair. `GetVisibleSemanticDisplayRange` returns a conservative
current-layout envelope or no value while publication is pending. Consumers
must validate document identity before publishing decorations or suggestions;
existing context-menu and decoration callbacks own the UI. The interval bounds
word traversal; exclusion preparation currently scans document elements, runs
and spans and must not be called from Paint. No dictionary or reading-rate policy
is supplied by the library.
Rendered export MUST operate on one immutable semantic publication. Full or
half-open display-range export produces owned Unicode text and inert escaped
HTML, with readable native-object alternatives and no document-authored active
HTML or external resource loads. UTF-16 scalar and CRLF boundaries are required;
each output is bounded to 4 Mi UTF-16 units. Prepared-page drawing MUST clip a
vertical slice of the current retained layout at the exact prepared viewport
width, use caller-supplied target-compatible brushes, avoid C++ heap allocation,
and preserve source, selection, scroll and history. The caller owns the D2D
target, page iteration and print/PDF/image transport; stale geometry fails.
The syntax convenience entry builds a default semantic publication synchronously
outside Paint, and retains the same bounded export and failure contract.
HTML heading IDs MUST use the published collision-resolved heading slugs. Local
fragment links without a target in the selected export, and unresolved wiki
targets, MUST remain inert text. Display line breaks outside preformatted blocks
MUST be emitted as HTML line-break elements.
When a display selection intersects only part of a generated list marker,
HTML uses a flat preformatted block containing the selected rendered text, so
the browser preserves whitespace and cannot add a second marker; this fallback drops rich structure for
that selection and still replaces native objects with their text alternatives.

`autoParagraphDirection` is an opt-in semantic layout policy. Each paragraph
uses the first authored Unicode 17 strong L, R or AL scalar outside nested bidi isolates.
Generated chrome and object alternatives are excluded; isolate state remains continuous
across source spans. The pinned DerivedBidiClass defaults and explicit overrides apply to unassigned
scalars and noncharacters as well as assigned characters.
When no strong scalar exists it inherits the host direction. List marker and
indent placement follow the paragraph. Table cell text resolves independently,
while physical table column order remains governed by the host direction.
Changing this policy retires geometry and accessibility publication without
changing source, history or in-flight image ownership. The direction policy is
part of the layout and native-resource reuse identity.

Semantic visual deletion MUST remove empty owned Markdown/validated inline
HTML wrappers only when their complete body is deleted, recursively. Block HTML
wrappers remain outside this cleanup. Code-span body coverage uses normalized
display units mapped to their exact source, including the single CommonMark
padding unit removed at each edge and CR, LF, CRLF or container prefixes; an
all-space code span retains its spaces. Raw programmatic/TSF replacement MUST NOT
apply this semantic cleanup policy. An explicit clipboard Cut MUST first publish
the exact selected source, then apply the same semantic deletion when the owner
and selection are still current; generic text-service clients retain their raw
replacement behavior. Unsupported mixed opaque targets reject
atomically. These operations do not provide general Markdown reformatting,
structured UIA publication, extension rendering or consumer qualification.
Semantic visible-range queries include only intersecting text or caret lines;
table frame padding alone MUST NOT make offscreen cell source or display text
visible. Intersecting native objects retain their complete source ownership.
Semantic paint culling MUST include prepared glyph overhang in addition to the
logical frame; this paint-only bound does not enlarge hit or visible-text ranges.

### RichMarkdown metadata envelopes (M5a)

Status: source-envelope and bounded single-document YAML/TOML source-validity
validation are implemented. Applications own property schemas and structured
editing. Physical input, native ARM64 and broader M5 qualification remain separate.

Only RichMarkdown MUST recognize an exact `---` (YAML 1.2.2) or `+++` (TOML
1.0.0) first physical line, optionally preceded by one document BOM. No leading
blank, indentation, trailing whitespace, container prefix or later thematic
break qualifies. CommonMark0312/Gfm029 MUST retain their existing block grammar.
Incremental reuse MUST preserve that absolute-start rule in both directions: inserting text before an
envelope retires its front-matter interpretation, and removing a preceding prefix permits recognition at
offset zero. Unchanged suffix bytes alone do not prove that the old block kind remains valid.
YAML closes with an exact `---` or `...` line; TOML with an exact `+++` line.
Fence recognition precedes parsing the metadata language, including invalid
or incomplete quoted values. No JSON front matter is inferred.

The `FrontMatter` leaf MUST retain the exact whole source envelope, a separate
fence-excluding content range, language and closed state. Missing close consumes
the source through EOF and reports `block.closed == false`; it MUST NOT discard
text or fabricate a close. Metadata content MUST NOT define Markdown references,
headings, lists or inlines in the following document. Unknown fields, comments,
spelling, order, BOM and original EOLs MUST survive every untouched source range.
YAML validation MUST accept LF, CR and CRLF while preserving the exact source and diagnostics; TOML retains its
own line-ending grammar. The private libfyaml 0.9.4 borrowed-memory event adapter uses the bounded C-only
refusal fence described in [Failure handling and allocation](../Core/Core_FailureHandling.md). A budget
refusal returns a capacity diagnostic in completed syntax without exposing partial backend data. The previous
syntax remains published while its replacement stages. Physical native allocation failure and unexpected C++
exceptions enter host fatal diagnostics. Malformed input returns a source-owned diagnosis.

A closed metadata envelope with no validation diagnostic presents a collapsed,
localized Properties disclosure by default. Expansion shows the source-owned
fence-excluding content as dimmed literal text; high contrast uses ordinary text.
Mouse, keyboard and UIA use the same bounded view-state contract as HTML details;
F2 enters the exact raw envelope and Escape exits source presentation. No property
schema, value conversion or writeback is inferred. Invalid, over-capacity and
unclosed metadata remains fully literal, including fences, with its diagnostic.
Source ACPs/history remain authoritative. Markdown structural style,
heading, list, quote and table commands MUST reject metadata targets atomically; ordinary
source replacement/undo/redo and source-view selection remain available.
Envelope recognition alone MUST NOT be presented as YAML/TOML validity or full
extension conformance. Closed TOML content is checked against TOML 1.0.0 without changing source; invalid content and nesting beyond 128 values or dotted-key segments, or more than 1,024 total key segments, have distinct source-owned diagnostics. Missing fences take precedence. Closed YAML content is checked using the YAML 1.2.2 core schema; syntax, duplicate mapping keys, unresolved aliases and resource-capacity refusals are distinct diagnostics. Within resource limits, invalid syntax and the single-document envelope take precedence over unresolved-alias and duplicate-key graph diagnostics. The pinned [TOML](../../ThirdParty/Markdown/corpora/toml-test-96fd088/README.md) and [YAML](../../ThirdParty/Markdown/corpora/yaml-test-suite-6ad3d2c/README.md) validity corpora and [native test](../../Tests/Controls/Controls.Tests.RichMarkdown.cpp) exercise 717 TOML and 382 single-document YAML cases, with 20 multi-document YAML streams explicitly excluded and two duplicate-key outcomes checked as diagnostics. Historical allocation-failure sweep receipts remain evidence of the earlier recovery behavior, not qualification of the current fatal policy. Current tests cover bounded backend capacity refusal and retry alongside isolated fatal allocation probes; capacity remains distinct from invalid syntax. These cases validate source admission and diagnostics, not decoded values or complete YAML/TOML value conformance. See the [source-bound evidence report](../../Measurements/WipDelivery_2026-11-02/README.md) and [shared qualification ledger](../Plans/Done/ConsumerUiQualification_2026-10-11.md) for execution and remaining platform status.
An unclosed envelope MUST publish an `UnclosedFrontMatter` diagnostic with the
exact opening marker range and revision-local owner node. Semantic UIA HelpText
MUST explain the missing closing fence. Source edits retire that provider; a
closed successor MUST have no stale missing-fence issue. This envelope diagnostic
does not validate the YAML/TOML payload.

### Native Mermaid flowchart profile

Decoded label trimming MUST clamp style spans to the final UTF-16 label and discard empty spans, including the
implicit-close edge-label path. Parser publication, CPU layout and native painting share model-only admission.
An inadmissible parsed model retains that fence as source; factory/typography/measurement errors retain their
own service-level admission behavior. Do not turn unrelated view-option errors into per-diagram fallback.

ER/class endpoints with cardinalities use distinct attachment slots on each node side, in stable relationship
declaration order. Node cross extents reserve sufficient space for the slots and measured endpoint labels before
rank placement. Paths, arrow/diamond endpoints, cardinalities and any original-order route comparison use the
same attachment coordinates. Collision/extent checks remain fail-closed; supported ordinary fan-in/fan-out must
not fall back merely because every relationship previously used one centre anchor.

The owner's extension engine choice is C++ only. `DxUiNativeFlowchart1` is the
named limited grammar below. Its bounded CPU parser, geometric layout, native
painting, F2 source-object editing and semantic UIA diagram publication are
implemented. An individual object is rendered only after its geometry and native
resources publish successfully; unsupported, malformed or over-capacity objects
retain exact source and their diagnostic. This implementation status does not
establish full Mermaid compatibility, physical accessibility or consumer
qualification. Other bounded diagram families have their own documented profiles.

Rich editor placement fits an admitted diagram to the available text width, preserving its aspect ratio,
source and intrinsic geometry. Selection, hit testing, accessibility and drawing use the same fitted
bounds. The fitted object uses the placeholder's position and drawing extent for alignment, independent
of paragraph whitespace metrics. Changing only the viewport width can reuse the intrinsic diagram
preparation. True model, typography and preparation capacity failures keep the exact local source.

Compact unlabeled pipelines align available flat-side attachments for an unobstructed straight
connection. They retain separate ports at shared nodes. Longer paths can use a shorter port corridor
when it clears node bounds and preserves route separation. Prepared plain flowchart connectors round
orthogonal turns within the adjoining segments and preserve their marker endpoints.
Plain cyclic flowcharts give forward and return edges separate ports on shared attachment faces.
The opposed outcomes of an adjacent decision use the same bend level when they share a rank.
Self-loops use a compact side route with two ports and an independent label. Off-center markers
attach to the visible node outline. A labeled horizontal skip may shorten through a measured
clear corridor. Draw a bridge at sufficiently clear perpendicular crossings of solid cyclic routes.
For a single return across at most one intervening rank, try the port columns and a clear flank
on each side. Use spare ports on the existing attachment faces, with the path and its measured
label clear of nodes and other connectors. Prefer a shorter path that improves length with a
fixed cost per bend. Aligned spare ports can share one straight column. The reserved exterior
lane supplies the route when none of the local candidates clears the diagram.
In plain cyclic LR and RL flowcharts, longer returns have first access to lanes derived from
measured node and label bounds. Forward skip links can reuse a vacated lane. Keep attachment
positions, reject shared tracks and tangencies, and prefer fewer proper crossings before measuring
path length and bends. A straight branch can move its caption along its own stroke to clear a
sibling connector. Dense adjacent joins can align nearly coincident attachment columns within
the clearance of their neighboring ports. Keep the rounded turns and separate crossing paths for
the remaining nonaligned links.

Long links in plain cyclic LR and RL flowcharts can take several clear corridors at fixed node
geometry. After the local routes, search monotone orthogonal tracks between the original attachment
stubs. The tracks come from the attachment positions, the existing route and measured obstacle corners. Charge
each bend, keep a deterministic order for ties and prefer fewer crossings before a shorter route.
Keep routes inside their shared subgraph and outside unrelated subgraphs. Reject paths through
nodes or captions, overlapping segments and touches at unrelated connector ends. Keep the
existing route when a candidate fails geometry or caption validation, exceeds the bounded search
region or reaches the work limits. A retained connector has at most eight vertices and shares the
prepared drawing path across paint, print and export. The search processes one grid row per
layout event and uses reusable scratch reserved at admission.

On the owner thread, `RecordNativeDiagram` accepts the current acknowledged publication and a native
diagram element. It records the prepared diagram at intrinsic size for same-device replay or export.
SVG export writes self-contained vector ink, including glyph outlines. PNG export produces bounded RGBA
output. Both preserve transparent space outside painted diagram content, unless the caller passes a
background color, which is painted behind the whole diagram. A color with a non-finite component or
an alpha outside 0 to 1 returns `E_INVALIDARG` and keeps the previous bytes. Call recording and encoding
outside paint. The caller owns focus, viewing controls and delivery of the completed bytes.
Semantic element bounds can be requested before viewport clipping so a consumer can reuse the placed
origin of a partially visible diagram. Both forms use client DIPs and the same acknowledged publication.

The body starts with `flowchart` or `graph`, horizontal whitespace and one exact
direction: `TB`/`TD`, `BT`, `LR` or `RL`. Statements end at a physical CR/LF/CRLF
or a semicolon outside quoted labels and shapes. Horizontal whitespace is space
or tab. Ordinary `%%` comments outside labels run to the line end. Diagram-local
YAML, `%%{...}%%` configuration, directives and other families are unsupported.

An identifier is `[A-Za-z_][A-Za-z0-9_]*` with exact case-sensitive identity.
`end`, `subgraph`, `direction`, `style`, `class`, `classDef`, `click`,
`linkStyle` and `note` are reserved except for the bounded subgraph statements below. A node is an identifier alone or followed by `[label]`
(rectangle), `(label)` (rounded), `((label))` (circle), `(((label)))` (double circle), `[(label)]` (cylinder), `([label])` (stadium
capsule), `{label}` (diamond), `{{label}}` (hexagon), `[[label]]` (subroutine),
`>label]` (asymmetric), `[/label/]` and `[\label\]` (parallelograms),
`[/label\]` and `[\label/]` (trapezoids), or `(-label-)` (ellipse). Other expanded shape syntax is unsupported. An explicit declaration replaces the
node's previous label/shape; a bare endpoint preserves it. Node order is first
appearance order and edge order is source order, including cycles/self-loops.

An edge chain is `endpoint-group (edge endpoint-group)*`, where an
`endpoint-group` is one node or nodes joined by `&`. Edges include solid `-->` / `---`,
dotted `-.->` / `-.-`, thick `==>` / `===`, and invisible `~~~`; visible edges may
carry `|label|` or bounded plain inline text (`-- text -->`, `-- text ---`,
`-. text .->`, `-. text .-`, `== text ==>`, `== text ===`). Each edge expands the Cartesian product of its
left and right endpoint groups in stable source order; a chain continues from
the preceding right-hand group. Quotes and pipe characters inside inline edge text
remain unsupported rather than being displayed literally. Other expanded, reversed and named edge syntax
is unsupported. In particular `A---oB`/`A---xB` MUST NOT be silently
treated as edges to IDs `oB`/`xB`; use whitespace before such IDs for a plain line.
Quoted labels allow Unicode scalar text and `\"`, `\\`, `\n` escapes. Unquoted
labels keep backslashes literally, trim surrounding horizontal whitespace and must quote delimiter/semicolon
text. In flowchart node and pipe-edge labels, Mermaid `#name;` and decimal
`#number;` references use the pinned Markdown character-reference decoder;
`<br>`, `<br/>` and `<br />` insert line breaks. Node, pipe-edge and inline-edge
labels also accept properly nested, attribute-free `<b>`, `<strong>`, `<i>`,
`<em>`, `<u>`, `<s>` and `<span>` pairs, with at most eight nested tags and 32
styled ranges; DirectWrite applies styles before measurement. Unsupported tags,
attributes, unbalanced markup, references and decoded controls other than
tab/newline retain exact source. Literal
ampersands are label text; Markdown labels, icon syntax and inline math labels
remain unsupported; they MUST NOT silently acquire a different label meaning.
Hash characters without a well-formed `#name;`/`#number;` reference, plain
comparison characters and ordinary text containing `fa:` are literal; actual
`fa:fa-` / variant-prefix icons and HTML-like tags remain unsupported.
Visible solid, dotted and thick links admit up to 16 minimum ranks using Mermaid's
extra dash, dot or equals syntax, including the right side of an inline label.
The DAG ranking honors each forward constraint; a link above the bound or an
accumulated rank outside the 256-rank layout limit fails without partial geometry.
Back edges and self-loops do not constrain the DAG ranks.

Admission limits are 16,384 source UTF-16 units, 256 nodes, 512 expanded edges, 1,024
nonempty statements including the header, 1,024 decoded label units and 128 ID
units. Check each bound before adding generated data. Capacity, unsupported and
malformed outcomes retain the complete body with a source-ranged diagnostic and
expose no partially prepared graph. Unexpected C++ allocation failure during
CPU parsing or staging enters host fatal diagnostics.

The private CPU parser MUST coalesce identical source/revision requests, reject
invalid source admission without replacing pending work, yield during scanning,
support cancellation and reject stale publication at its future host adapter.
One statement parse is an indivisible bounded operation; event budgets are not
wall-clock guarantees. It owns no worker, HWND, graphics device or timer.

The internal layout service takes one already measured label size per node and
edge. It MUST NOT create SDK layouts, retain source/device resources in its
published geometry, or allocate while advancing. Stable first-seen DFS removes
gray back edges and self-loops from ranking; stable Kahn traversal assigns
longest-path ranks to the remaining DAG. Nodes retain first-seen order in each
rank. Rectangles/rounded rectangles pad labels, circles contain the padded label
diagonal, diamonds contain twice the padded width/height, hexagons double padded width to contain the label in their straight middle band, subroutines reserve room for inset rules, and stadium capsules
keep the complete measured label inside their straight middle band. Their centerline
ports lie on the capsule boundary in all four flow directions. Direction changes
flow without rotating text. An unlabeled forward edge between adjacent ranks
without parallel edges, groups, notes or cardinality uses an orthogonal elbow within the empty
inter-rank corridor, with a straight centerline when its endpoints align. A
complete matching of equal-width nodes in two adjacent ranks also orders targets
by their source when the source nodes precede the targets in model order. Model
identities and source order remain intact. Longer and parallel edges start in exterior lanes sized for their own labels and minimum
separation; unlabeled lanes may be shared only when their inclusive rank intervals
do not intersect. Labeled lanes remain exclusive. When two ranks contain exactly one
member of each non-nested group, columns align in group order and reserve the
largest node or title width, preserving model identity while avoiding unrelated
group overlap. A two-rank single group with one member per rank and one
ungrouped sibling uses separate member and sibling columns. Other group
configurations retain collision detection.
For ungrouped flowcharts without notes, two stable adjacent-rank barycenter
sweeps may reorder nodes within their ranks without changing model identities.
A candidate is used only when both adjacent-rank endpoint inversions and proper
interior crossings between orthogonal route segments strictly decrease compared
with source order; otherwise source-order positions and routes are restored.
Ties are stable. Groups and notes retain their collision-checked placement, and
long edges participate in routing but not barycenter scoring. Each scoring,
sorting and route-comparison event handles one bounded node or edge.
Endpoint corridors remain outside full rank rows, including for skipped-rank edges,
cycles, self-loops and parallel edges. Crossings are permitted; optimal routing
and upstream Mermaid coordinate compatibility are not claimed.

A flowchart with at least two links and at most 128 total nodes plus links gets a second,
layered layout when the first one has a crossing, a layout defect or a width over 960 DIP, or is
refused. State and class diagrams with groups follow the same rule. A defect is a stroke through a
node, a caption, a frame title or an unrelated frame, two captions that overlap, or two parallel
strokes closer than 8 DIP over more than 16 DIP. The published plan is the one with fewer defects,
then fewer proper crossings. At equal counts a first layout within 960 DIP is kept, and a wider one
is replaced only when the second costs at least 10% less, where the cost is connector length plus a
fixed charge per bend, scaled by the width over 960 DIP. Both layouts use bounded
events, and the result does not depend on the work budget.

Native node and edge labels wrap with DirectWrite at 12.5 times the selected font
size (225 DIP at 18 DIP), preserving explicit line breaks and complete Unicode
text. Ink and multiline height participate in geometry and capacity checks. This
is the default. `diagramLabelWidthDip` optionally sets a 1–4096 DIP width for
all native diagram labels in the editor; zero retains the font-relative default.
Changing it invalidates label geometry and preserves source, selection and history.

Within one immutable graph/resource/typography generation, identical nonnumbered
edge captions with identical style spans MUST share their prepared DirectWrite
layout and measured size, including captions produced by Cartesian expansion.
Different text or styles remain distinct. Each edge retains independent source,
placement and surface treatment. The cache is bounded by the admitted edge count;
node compartments, endpoint cardinalities and derived sequence numbers keep their
separate preparation. Cooperative layout reports count actual native creations;
cache hits consume ordinary bounded preparation steps without a native layout call.

All shapes, labels, routes and arrowheads MUST fit the complete diagram bounds,
with a 65,536-DIP extent limit per axis. Node/aggregate extent rejection publishes
an explicit capacity issue with no partial geometry. Invalid/nonfinite/negative
measurements and failed admission preserve pending work and prior publication.
Successful replacement and cancellation retire only staging. Cooperative events
handle a node, edge, DFS transition or rank; stable Kahn selection may inspect up
to 256 nodes. Published geometry is independent of source and label SDK objects;
the future owner adapter must budget every actual label-shaping SDK call and
reject stale results before painting or UIA publication. CPU geometry alone does
not change the editor's exact source fallback or establish diagram rendering.

Native diagram paint preparation MUST consume the owner's common SDK-layout
allowance for every actual DirectWrite label creation, including empty node
labels; empty edge labels need no layout. Formats, label ink/logical extents,
CPU geometry and bounded diamond/arrow paths are staged before drawing. Label
metrics retain Unicode/bidi/multiline ink and whitespace, without rotating text
or clamping excessive extents into a renderable diagram. Plain labels inherit
the requested host font, size, locale and reading direction. Paragraph width,
code font and paragraph alignment do not control intrinsic diagram geometry.

Prepared label/path state MUST retain factories with explicit COM ownership,
with no owned target/device/host/worker. Coalescing checks the graph identity,
factories, relevant typography and separate typography/resource epochs; epoch
pairs MUST NOT be reduced to a sum/xor that can alias. Invalid admission leaves
pending work intact. Failed preparation discards staging and keeps the previous
publication; callers may explicitly retry. Drawing is raster preparation on a
compatible caller-owned target, with supplied brushes and BeginDraw/EndDraw. It
MUST restore the caller transform and create no C++/SDK resources. A native
diagram draws on the surrounding canvas or export surface without a graph-wide
fill or an inline-code chip. Edge labels
paint last with a two-DIP padded opaque backing supplied by the caller, so crossing
routes cannot obscure their ink. Padding fits within the geometry's eight-DIP
outer margins. The fill brush MUST be opaque. CPU geometry
remains source-independent; labels and device-independent factory paths may
survive replacement borrowed devices with the same factory. Final process/GPU
resource, device-loss and host object qualification remain separate requirements.

The bounded math parser exposes a stable typed issue for the named malformed and unsupported target examples while retaining its source-preserving human-readable fallback. Its target corpus checks the complete ordered AST for M01–M20, including matrix dimensions and explicit style/command payloads; equivalent adjacent ordinary glyphs may be stored as one text node.

Native math preparation uses `LayoutOptions::mathFontFamily` (Cambria Math by
default) and the layout's locale. A retained editor's empty
`RichTextEditorAppearance::mathFontFamily` retains that default; a nonempty value
selects the mathematical family independently of body/code fonts. Names use the
same valid-UTF-16, no-NUL, 255-unit admission as other font families. Fonts without
usable MATH data retain deterministic em/stroke fallbacks. The selected family's
MATH constants are read once per semantic geometry generation and shared across
formulas. Text formats are cached within that owner-thread staging generation by
exact size, weight and italic style, at most 4,096 entries; no format is recreated
for another leaf with that key. Paint never queries or mutates the cache.
A width-only reflow may reuse finalized DirectWrite math layouts while rebuilding
placement geometry, provided the semantic document, factory, render target,
resource epochs and all other layout options match. Replacing an immutable image
snapshot does not invalidate unchanged math in that same document. Changed
mathematical family or locale also retires incompatible math. Clearing the owner
releases its resources; no global factory/font cache extends their lifetime.

The shared private layout-options comparison retains v0's intentional omission
of math family, semantic presentation and code-copy affordance. Semantic compatibility
includes every option. Math leaves and diagram labels consume both their existing
layout budget and a block step; bitmap tiles consume a block step and their pixel
byte budget. These counts bound work units, not elapsed time. `DebugGetState`
reports the next pending stage across Markdown, semantics, image resources,
geometry, code ink, source ink and source guides. `preparationPending` includes
content prerequisites only: rich-mode syntax, semantics, images and geometry.
Code ink, source ink and guides use optional visual preparation and MUST NOT
withhold a geometrically current frame, cancel a gesture or refuse input.
Source-mode syntax used for colouring is optional visual work too; source
geometry, hit testing, input and composition MUST become usable independently.
Individual diagnostic pending fields may remain true after content is ready.
Hosts MUST schedule unfinished optional visuals independently of content
readiness. Embedded `NeedsPreparation()` includes that continuation while the
current coherent surface remains compositable; native hosts request another
paint after presenting the usable frame. Visual completion must eventually
clear the request rather than leave idle polling work.
Overlay fallback dirtiness remains separately reported and does not withhold a frame.

Source guides stage only visible source rows and a bounded overscan window. Each
advance consumes at most 256 source/number steps and four native number layouts;
source slices contain at most 260 UTF-16 units and preserve scalar/CRLF boundaries.
The gutter reserves five digits, covering all 65,537 physical rows at the current
document bound without reflow when another digit becomes necessary. Numbering at
deep source offsets uses immutable piece-tree line summaries and buffer indexes,
never a whole-prefix scan. CRLF counts once, including across immutable pieces.
The previous complete viewport publication remains available while its positions
are known; a changed geometry omits old guides until their replacement publishes.
Code-token callbacks use the existing semantic paint index to visit visible code
blocks plus one viewport of vertical overscan, at most one callback per owner turn.
Scrolling refreshes these windows. Ordinary or previously complete ink remains
paintable while preparation continues; stale source/geometry coordinates are omitted.
New document bindings and host cancellation retire the old publications. No
partial decoration set publishes. A checked native/resource refusal preserves
usable ordinary text without automatically retrying that failed visual request.
Unexpected C++ exceptions, including `std::bad_alloc`, follow the host fatal
contract in [Failure handling and allocation](../Core/Core_FailureHandling.md).
Checked source-ink mapping failure discards only pending staging and retains
the previous publication and its source/window identity; invalid admission also
preserves the caller's completion output. Publication identity is non-owning so
it does not retain an additional whole syntax/source tree.
Source analysis uses `Document::MaximumUnits` and the cooperative parser bounds.
Work-step limits count operations regardless of the time a step or tokenizer
callback takes.
Source-colour events, ordering and published spans are likewise restricted to
the visible source window plus overscan. Offscreen inline bodies and delimiters
are skipped; classification of admitted syntax records still shares the existing
256-step owner-turn budget. Scrolling refreshes the window even when numbers and
whitespace marks are disabled. The complete-source private preparation route
remains available for semantic/capacity regression oracles.
`lastAdvanceUploadBytes` reports the last geometry advance's upload work.

The pinned Mermaid 11.4.1 inventory and all 105 original flowchart examples MUST
remain accounted for. Independent subset expectations distinguish 41 admitted
graphs from 64 unsupported definitions and record each issue and exact UTF-16 diagnostic range, including the documented stadium and
the original endpoint-group fan-out examples.
The family matrix separately identifies the limited flowchart, state, class,
sequence, pie, ER, Gantt, mind map and Timeline profiles, the example collection,
and 12 unsupported diagram families. Generated
first-example fixtures specify the exact expected outcome and diagnostic for all
20 diagram-family documents: the state example prepares five nodes and six
transitions; the class example prepares six nodes and four relationships, and
the sequence example prepares two participants and three messages, and the pie
example prepares three slices, and the ER example prepares four entities and three
relationships. The Timeline example prepares a title, four periods and five
events. The Gantt reference example retains source because it uses task identifiers
and dependencies. The mind map example retains source because it uses an icon.
The remaining 12 examples are unsupported-family fallbacks. These cases measure
local subset coverage. Original reference
bytes and MIT notice remain under `ThirdParty/Markdown/mermaid-11.4.1`.

### Source-backed native diagram objects

RichMarkdown recognizes case-sensitive `mermaid` fenced code as a native diagram
candidate. Trailing horizontal whitespace is accepted; fence options receive an
unsupported diagnostic. Other language words and the pinned CommonMark/GFM
profiles retain ordinary code interpretation. Unclosed, malformed, unsupported,
empty and over-capacity candidates retain code presentation with an accessible
explanation and an exact selectable source diagnostic. Diagnostics MUST contain
whole UTF-16 scalars and original CRLF pairs.

Semantic preparation MUST advance graph parsing and alternative construction
cooperatively. A document processes at most 128 diagram candidates and 32,768 combined native
records across math AST nodes, graph nodes/edges/groups and image placements;
the candidate bound is separate
from the shared admitted-object limit. Prepared graphs use one atomic
object display character owning the complete original fence. Optional document
state retains the CPU model and code-body provenance, including removed container
prefixes, virtual indentation and normalized EOLs. Source spelling and source
text-store offsets remain unchanged. Alternative names include direction, node
identities/labels and connections. `SemanticDocument::Diagnostics()` references
original source and the owning semantic element; `Syntax()` remains immutable.

Native geometry MUST consume the same owner SDK allowance for graph labels and
the positioning paragraph. A no-op DirectWrite inline object reserves intrinsic
metrics and supports hit testing/selection; native drawing uses the known owner
target. Carets around a graphic remain text-sized. Prepared geometry and UIA
publication must match the same source, binding, typography and resource request.
The diagram child exposes Image semantics, a meaningful alternative and an exact
raw fence range. Source changes and presentation withdrawal retire old children.
F2 and guarded UIA Invoke enter an acknowledged code/HTML/metadata or math object's
exact source in place. Esc, F2 or Ctrl+Enter leaves that presentation. Enabled
read-only owners permit source inspection; edits still require an editable owner.
The editor accepts Ctrl+Insert for copy, Shift+Insert for paste and Shift+Delete
for cut. Ctrl+Shift+V inserts the clipboard's Unicode text without optional
HTML, file-reference or URL conversion, subject to ordinary edit and composition guards.
F2 also opens a Markdown link or image's exact inline envelope. Its UIA
ExpandCollapse action enters and exits that presentation; a link's Invoke retains
its navigation action. Native HTML links and images do not use this inline action.
Hidden Markdown reference definitions may be opened by F2 at their source caret
or by `BeginReferenceDefinitionSourceEdit` with the acknowledged syntax and its
revision-local definition node. The latter rejects stale syntax, non-definition
nodes and active composition; read-only inspection remains available. Their raw
definition becomes a source-editing block until exit, with ordinary undo and
source-session rebasing while incomplete.
Neither presentation transition edits source/history or acquires OS focus.
Transitions MUST cancel the editor's old pointer gesture and release its capture
before publishing the new presentation, with lifetime/binding guards after
native capture release.
F2 MUST accept both source caret edges of an object. At a shared boundary,
another object's leading envelope takes priority over the preceding trailing
fallback. The previous object's trailing entry remains usable before ordinary
text and at raw EOF. Entry/exit may coalesce before a preparation turn.
An active native/embedded composition MUST refuse entry and exit. Old semantic
providers retire immediately on either transition, including at equal source
revision. Pending or stale fragments MUST NOT act on another presentation.
The pure `SemanticBuilder::Begin(syntax, sourceBlock)` overload prepares one
revision-local fenced/indented-code, HTML-block or front-matter leaf as exact
source. `SemanticDocument::SourceBlock()` identifies that requested syntax index;
`MarkdownNoNode` restores ordinary semantics. The caller MUST take the index
from the supplied immutable syntax. Other/container targets are invalid.
Code descendants inside an unreferenced/duplicate footnote declaration are
invalid targets: their declaration is already presented as one literal leaf.
The scoped leaf MUST retain its complete raw envelope, prefixes and original
EOLs in linear source/display spans, including a closing fence without final
EOL. It MUST bypass value decoding/native diagram parsing and avoid duplicating
generated list/footnote markers. Surrounding leaves keep their ordinary semantic
rendering. A source-block request is part of coalescing/publication identity;
invalid admission MUST preserve existing publication and pending work. No SDK
resource belongs to this pure request.

The retained editor uses `MarkdownParser::BeginSourceRegion(snapshot, revision,
region)` while a source scope is active. A nonzero session and scalar/CRLF-safe
ordered range are admitted before replacing pending work. The synthetic
`SourceEditor` leaf owns complete physical lines, including their first-line
prefixes, and remains opaque even when fences, references or metadata are
temporarily invalid. Empty documents/trailing insertion lines retain a zero-span
leaf and real native caret geometry. `SourceRegion()` reports the effective
physical-line envelope; `SourceRegionNode()` is a final dense node index. A
hinted syntax is an explicitly noncanonical editing presentation. Ordinary
`Begin` overloads MUST remove that hint even at unchanged source/revision, and
MUST preserve the pinned CommonMark/GFM grammar. The semantic builder's default
request automatically selects the hinted leaf; conflicting explicit targets
are invalid. Session identity participates in coalescing and synthetic node
identity; ordinary interior edits preserve that node within its session.

All source edits, Unicode character input, previews, cancellation, undo and redo
continue through the one authoritative Document and full source text store.
Tracked interior changes rebase the editing envelope before callbacks. For block scopes, EOL joins
expand to complete physical lines on preparation. Outside changes or selection,
SetText and explicit mode/profile/rendering replacement retire the local scope.
The interval never contains input: ordinary and word Backspace/Delete can cross its former edges as source
transactions. Crossing retires the stale presentation, and caret movement outside it resumes ordinary rich
navigation/commands at the current selection. Tab/Shift+Tab in a rendered nested code block uses each parser
content-line start, preserving quote/list prefixes and partially consumed container tabs. Explicit F2 raw
source still exposes its complete envelope for ordinary source edits. Each multiline indent/outdent is one
transaction with original terminators and selection direction retained.
Raw source input MUST bypass rich list/table/atomic-object deletion commands;
ordinary source grapheme/range deletion and literal CRLF insertion apply.
Leaving presentation MUST preserve committed edits and redo; Esc is not a
second unrecorded rollback. Other paragraphs retain semantic rendering. An inline math, Markdown link or Markdown image scope owns its exact raw interval within the existing paragraph. The inline region preserves neighboring Markdown formatting while its text is invalid or contains physical newlines; it does not widen to a physical paragraph.
Selected native objects MUST retain the resolved selection text/surface pair,
including high contrast. Their opaque node and edge-label backing uses the
selection surface composited over the ordinary opaque object surface; it MUST
NOT repaint selected interiors with the ordinary input fill.
When native geometry capacity selects source fallback, Delete, Backspace and
selected-range deletion MUST operate on visible raw source graphemes/ranges.
Retained CPU object semantics MUST NOT expand those edits to the hidden fence.

An intrinsic diagram that cannot fit the available paragraph width or font/extent
limits causes usable exact source presentation. This rejection is keyed by the
semantic document, width, reading direction, typography/resource epochs and host
binding. Repeated unchanged requests MUST add no parsing/layout work. Width/font/
resource/binding changes permit retry without altering text, selection or history.
A returned transient native allocation-failure HRESULT remains retryable and MUST NOT create a capacity latch;
an unexpected C++ allocation exception is fatal through the host.

### Bounded Markdown staging and source fallback

`MarkdownSyntax::MaximumNodeRecords` is 32,768 combined block/inline staging
records. Source admission uses `Document::MaximumUnits`. Temporary shells
count until their compaction pass completes. A table row MUST admit its row plus
all header-width real/padded cells against the remaining global node budget
before allocating that row; separate tables cannot reset the budget. Inline
append and opaque HTML roots share the remaining combined budget. Overflow
returns an explicit capacity refusal, retires staging and preserves the previous publication.
No excessive/partial tree may be published for later semantic admission to reject.

Each generated table cell MUST consume a separate resumable parser event. No
following physical line or final block compaction may run while a row has pending
cells. Cancellation/source replacement can discard a partially prepared row;
published source/identities remain immutable. Bounds apply before amplification,
not after allocating a product of body rows and header width.

Retained parser-capacity fallback MUST bind the exact source snapshot, document
revision and analysis profile. It prepares usable source geometry while preserving
the requested view, text, directional selection and undo/redo. Current rejection
permits source-layout acknowledgement without an unavailable syntax tree; idle,
flow/typography or resource preparation MUST NOT repeatedly parse that same request.
Edits/reset/undo/redo/profile changes re-evaluate their own request. An explicit nonthrowing allocation refusal
may return `E_OUTOFMEMORY` under its bounded retry contract and MUST NOT latch capacity fallback. A thrown
`bad_alloc` is unexpected and MUST enter host fatal diagnostics, not this retry path.
These limits do not establish larger-document or worst-case latency qualification;
final capacity/performance profiles remain separate M6 work; counted raw NUL
admission follows the exact source contract above.

### RichMarkdown footnote definition grammar

`DxUiFootnotes1` is a separate RichMarkdown extension; CommonMark0312 and Gfm029
MUST retain their pinned grammar. Definition containers, global label binding
and reachable numbering have focused native/embedded coverage. Footer projection
and navigation are in development; final M5 qualification remains open.

A definition starts with `[^label]:` after at most three space columns beyond
the current quote/list prefixes. The nonblank label has at most 999 Unicode
scalars, retains its exact raw spelling and allows escaped brackets/backslashes.
Consume one optional space column after the colon; preserve additional initial
indentation, including partial tabs, for ordinary block recognition. Subsequent
non-lazy body lines consume four columns relative to the outer container. Ordinary
paragraph lazy continuation remains valid; blank lines allow multiple paragraphs.
Empty definitions stay open across blank lines for an indented body, but do not
capture following unindented non-lazy blocks. A new definition interrupts an
existing paragraph/definition at its actual outer level. Nested definitions are
literal body text, and MUST NOT become accidental ordinary link definitions.
Code, opaque HTML and metadata envelopes do not acquire footnote definitions.

The `FootnoteDefinition` container owns the whole raw source, exact marker/label
ranges and parsed block children. Definition order, comments/trivia, indentation,
Unicode, EOL spelling and compatible identity MUST survive untouched edits. During
the initial fallback stage, render the complete definition literally once with
source ACPs; do not independently render its parsed child subtree or add extra
caret rows for its child blank trivia. Structural commands touching this fallback
MUST be unavailable atomically; raw source replacement and undo/redo remain valid.
Resolved definitions use the separate note-aware command rules below.

Global resolution uses the existing Unicode 17 default case-fold and ASCII
whitespace collapse without changing label source. No NFC/NFKC or entity decoding
is applied to identities. Binding/numbering is immutable syntax data; rendering
and backlink navigation are separate semantic/native obligations.

`MarkdownSyntax::Footnotes()` MUST expose unique rows sorted by normalized label.
A row names the first source definition, its reachable ordinal (zero if unused)
and final dense inline indexes in reachable reading order. A
`FootnoteReference` inline owns its complete raw marker. Optional
`FootnoteReferences()` records, sorted by final inline index, hold row indexes and
one-based reachable occurrences; `FootnoteReferenceFor(index)` borrows that
immutable record or returns null for an ordinary inline. Undefined references
use `MarkdownNoNode`, and unvisited/undefined occurrences use zero. Extension
metadata MUST NOT enlarge every ordinary inline node.
Raw table escape spelling MUST participate in the same identity as a definition.
Explicit inline/reference links, images, code and escaped bracket openers take
precedence; nested bracket labels MUST NOT create nested interactive references.

Later duplicate definitions MUST retain their source and publish
`DuplicateFootnoteDefinition` at the exact later label range. Missing references
MUST retain literal source and publish `UndefinedFootnote` at the whole marker.
Diagnostics MUST be ordered by raw source position and name a revision-local
owning block. The first definition wins without renaming or reordering source.

Number all main-content references first in reading order, skipping definitions
at their original positions. Then traverse newly reachable primary definition
bodies in discovery order, each once; references there may queue further bodies.
Cycles MUST terminate, repeated references share a number and get distinct
one-based occurrences, and unused/duplicate bodies MUST NOT affect numbering.
Bindings and diagnostics stay immutable across later edits/cancellation and
cannot be reused solely because a numeric revision matches. No host, SDK, worker
or source editing occurs in this CPU pass.

Reordered footer definitions require display-order caret-site ownership,
complete visual-line indexing and source-exact selection/edit/UIA navigation
before rendered footnote support can close.

The semantic projection MUST present each reachable primary definition once as
a document-root `Footnote` element with its original raw definition envelope and
parsed body descendants. The continuous flow appends these elements in ordinal
order. A manuscript with a paper heading places each at the end of the top-level
section of its first reference, preserving ordinal order within that section.
Unused/duplicate definitions
remain literal Code leaves in their source positions. Resolved references use
superscript decimal numbers, atomically owning the complete raw marker; missing
references remain literal. The first body descendant carries a generated note
number. An empty definition retains a real source insertion site.
The moved body MUST NOT inherit list markers/gutters or quote indentation from
its original declaration ancestors. Its own nested lists/quotes remain intact.
Original container source envelopes can overlap a moved definition; generic UIA
enclosure MUST consider the selected primary display fragments, so a range
spanning retained container content and a footer encloses the document. Hidden
definition labels/blank source positions belong to the footer's semantic tree.
Explicit `RangeFromChild` retains its requested child identity and raw envelope.

Each occurrence MUST have a named generated backlink with zero source ownership
inside the original definition. `SemanticDocument::NavigationTarget` carries its
separate complete raw reference target; forward links target the definition
content insertion. Generated navigation MUST NOT acquire raw text ownership or
enclose unrelated raw ranges at a shared ACP. Native preparation MUST merge empty
sites by display order and index visual line units as an ordered raw-source
partition; generated backlink-only rows add no raw line units. Reordered note
data MUST remain optional, without enlarging ordinary inline records.

Resolved footnote body selections use the ordinary structural planners with note-aware opening-marker and continuation prefixes. Every staged edit must preserve the definition label and existing continuation ownership; inserted physical lines retain the enclosing note and outer containers. Unresolved literal definitions remain guarded. F8 and Shift+F8 select the next or previous exact source diagnostic, wrapping in source order. Selection requires a current syntax/layout, no composition, and a live unchanged host; it changes neither source/history nor focus. The same source selection is exposed through UIA TextPattern.
`InsertFootnote` accepts an exact raw valid label through `request.text` in
RichMarkdown and requires a collapsed, proven inline insertion site. It rejects
an unpaired trailing backslash as invalid source because that escape would consume
the generated closing bracket. Paired backslashes and escaped brackets remain valid.
It rejects
an existing definition or reference with the same normalized identity, including
unresolved references, so insertion cannot retarget existing source. It inserts
the reference at the caret and a top-level empty definition at document end in
one source transaction, using the existing EOL policy and placing the caret at
the new definition. Unclosed terminal fences or metadata, terminal HTML blocks,
unmatched inline brackets and a preceding odd escape run are unavailable.

Retained selection remains one source-contiguous anchor/caret pair. A selection
crossing main text and a footer may highlight disjoint visual fragments. Copy,
deletion, composition replacement and UIA ranges MUST retain that exact raw
interval; display order MUST NOT silently create a multi-fragment source edit.
`NavigateSemanticElement` MUST require current acknowledged geometry/publication,
an enabled binding and no active composition. It selects and scrolls without
editing history or acquiring keyboard focus; read-only navigation is allowed.
UIA exposes internal references/backlinks as Hyperlink + Invoke, dispatching
native mutations to the owner and rejecting embedded foreign-thread mutation.
External destinations remain inert until the application registers a link activation handler; registration and removal retire the prior semantic accessibility publication. Source/presentation/binding retirement MUST
make held navigation providers unavailable before a replacement publication.
Ctrl+click activates internal links; Ctrl+Enter at a source-bearing reference
activates its definition. Ctrl+Tab and Ctrl+Shift+Tab cycle generated backlinks in display order without changing the raw selection; the focused backlink has a visible outline and Ctrl+Enter activates it. Navigation is refused during composition and never transfers keyboard focus.
Resolved footnote references are link actions for native HTML admission. They
MUST NOT overlap a native `<a>` envelope: preserve the entire conflicting leaf
literally, as with nested Markdown/native anchors. The footer's independent
backlinks still target exact raw references. Unresolved literal markers add no
action and do not invalidate an otherwise supported HTML anchor.

## Caption button presentation and nonclient hover

`ButtonAppearance::Caption` and `CaptionClose` retain button invocation and
accessibility semantics with square transparent idle surfaces and immediate hover
feedback. Caption controls use neutral hover; close uses the paired theme roles
`captionCloseFill`, `captionClosePressedFill` and `captionCloseText`. High contrast
retains the system style's fill/text/focus pair.

Native hosts may report `HTMINBUTTON`, `HTMAXBUTTON` and `HTCLOSE` over their
client-rendered controls. `ControlHost::HandleMessage` observes the corresponding
`WM_NCMOUSEMOVE` with screen-to-client/DPI conversion and nonclient leave tracking;
it clears hover for other nonclient regions and on `WM_NCMOUSELEAVE`. These
messages remain unhandled so callers preserve native default processing, including
maximize hover/Snap. Consumers own frame hit geometry and activation policy. They
must prevent duplicate native/client dispatch, retain resizing/dragging, and cancel
a pressed gesture on capture loss.

## Optional subtle Markdown presentation

Unordered task rows use the checkbox as their sole visible marker; ordinary bullet rows keep their bullet, and
ordered tasks retain their source numbering. Checkbox source ranges, editing, native hit testing and accessibility
remain source-owned. Code language badges and physical line numbers use the caller's foreground text brush,
including high contrast, rather than the low-contrast decorative border brush. This changes ink only and adds no
brush creation or layout work during drawing.

`RichText::MarkdownPresentationStyle::Subtle` on `LayoutOptions` and
`RichTextEditorAppearance` selects document decoration independently of parsing.
The default remains `Default`. Changing the style retires prepared geometry and
is part of its cache identity; invalid enum values fail before publication.
Source text, selection, undo history, source view and semantic roles do not change.

Subtle H1/H2 headings have a one-DIP separator below the text, included in element
bounds and backed by at least fourteen DIP of following space. Tables use bounded
natural and minimum nonbreaking column measurements plus twenty DIP of horizontal cell padding.
When natural widths exceed the viewport, columns first retain their widest word or
native object's minimum and share remaining width according to their wrappable
content. Only when the summed minima exceed the viewport are those minima reduced
proportionally, allowing DirectWrite's emergency character breaks. Tables draw
horizontal row rules without vertical cell borders.
The natural and minimum measurements do not depend on the viewport width. A Subtle table keeps them from the previous
publication, and only the column allocation and the cells' own layouts follow the new width, when the same DirectWrite
factory and layout options equal apart from the width are used, the semantic builder reused the table's top-level block
(so its display text, spans, runs and enclosing task state are unchanged), the table's source is the same, and no image,
formula or diagram lies inside the table. A table is measured again otherwise: after any change of what a cell displays
or of the typography, DPI, reading direction, alignment or presentation; when it holds an image, a formula or a diagram;
when its top-level block was rebuilt (another item of the list that holds it, or the table becoming the first block of
the document); and at any step after a publication that was never laid out
([performance and resources](../Core/Core_PerformanceAndResources.md)).
Opt-in `tableOverflow` on the editor appearance or pure layout options preserves
those minima even when they exceed the viewport. The retained width includes the
complete table; both reading directions use nonnegative physical coordinates so
the editor's horizontal scroll API can reach every cell. With the option off,
tables retain viewport-bounded emergency wrapping. This view option never rewrites
source alignment markers or column definitions.
RTL placement and explicit cell alignment remain supported. Standalone diagrams
and display-only mathematical paragraphs center through prepared DWrite geometry,
so source hit testing and caret placement agree with drawing. Inline math retains
the surrounding paragraph's alignment. Math edge carets use the neighboring text's height and baseline on the same visual line while preserving the exact object-edge x and wrapped-line affinity. When no ordinary glyph shares that line, preparation caches the enclosing body/code/heading font metrics and aligns the caret to the line baseline; caret queries do no new font work. Quotes accept a shaded background.

The editor resolves neutral decoration from `borderDefault` and shades quotes with
an eight-percent blend of ordinary text ink over the document fill during preparation.
This remains visible when input/card roles coincide. High contrast uses resolved text/surface
colors. Caller-provided drawing brushes remain supported by prepared layouts.
Quote and ordinary callout frames reserve six DIP of inner space on both horizontal sides in either presentation style. Themed panels reserve ten DIP per side.
All descendants, including list markers, nested containers and tables, use that reduced content width before
native layout. Each container's prepared frame encloses its children with the same inset; narrow viewports
clamp the reservation to retain at least one DIP of text width. Drawing, source carets, selection and hit testing
use these prepared coordinates. Literal Source presentation receives no synthetic quote padding.
Subtle table headers and inline code use the same theme-resolved neutral surface
as quotes and code blocks. Inline chips retain source-derived rectangles during
preparation; painting adds no layout or range mapping. At more than 16,384 chip
rectangles, the generation omits all cosmetic chips while retaining code font,
source, selection and accessible content. Header fill is independent of body rows.
Subtle table columns include ten-DIP horizontal cell insets (clamped to preserve a positive text width in
exceptionally narrow cells). Preferred and minimum widths round outwards with a sub-DIP guard so final native layout
can fit a measured whole word when the allocated column permits it. Inline-code spans reserve three DIP at both scalar endpoints using native character
spacing, so wrapping, carets, hit testing and chip backgrounds share the same width. These endpoint insets do not
apply to fenced/indented code contents or literal source mode.

Task markers reserve the same typographic slot in either state. The prepared editor paints a rounded
outline for open tasks and a filled rounded checkbox with a contrasting check for completed tasks.
High contrast and selected passes preserve foreground ink. Ordered task numbers keep ordinary ink. `strikeCompletedTasks` on the
editor appearance and semantic layout options defaults to false. When enabled, the nearest checked list item's
body runs receive presentation-only strikethrough. Nested ordinary or unchecked items keep their own state.
Explicit source strikethrough remains independent. This option invalidates semantic geometry without changing
source, selection, revision, command history or accessibility text. Marker metrics and task interaction remain exact.

Adjacent labeled flowchart/ER/class ranks without groups, notes or parallel links reserve measured label and
cardinality space along the graph's major axis, plus measured cross-axis clearance between sibling boxes so
branch labels have separate room. Dense labeled ranks in ungrouped flowcharts with flat-sided endpoints keep distinct
ports and separate departure, arrival, and label space in the inter-rank corridor. A proper solid-line
crossing with clearance can use a bridge and a gap in the underlying line, in the same prepared geometry
used for display and export. Wider labels expand LR/RL separation and taller labels expand TB/BT
separation. Unlabeled forward flowchart links between nodes with the same group membership can reuse a
clear interior lane. The bounded search prefers fewer bends, then less travel, while preserving the original
ports and clearance from nodes, unrelated groups and labels. It keeps exterior lanes for obstacles,
parallel links and routes whose interior alternatives introduce a shared segment or extra crossings.
Geometry and label placement stay bounded.
Painting reuses the prepared paths and text layouts.
HTML `mark` shares the bounded retained inline-surface geometry in either Markdown
presentation. Its theme-resolved neutral fill keeps ordinary text ink; high
contrast outlines the marked range instead. The selected-text pass uses the
resolved selection surface. No source markup is rewritten.
The style's remaining runtime and consumer qualification is tracked in the
[active plan](../Plans/WIP/RemainingWork_2026-11-04.md); this contract
does not establish completed platform or performance qualification.

## Native in-document mathematics and broader diagrams (RedTilde continuation)

RichMarkdown recognizes `$...$` and `\(...\)` inside ordinary
inline leaves. Single-dollar math is single-line and requires nonspace content edges;
a closing dollar followed by a digit is currency text. Explicit `\(...\)` delimiters
permit edge whitespace and a following digit, while retaining the physical-line bound.
Escaped delimiters, code spans, other fenced/indented code and CommonMark/GFM
profiles retain their existing grammar. A closed `math` or `latex` fenced block
is one display-style native formula over the complete source fence; an unclosed
fence or unsupported expression preserves its exact source with a diagnostic.
Paired `$$` or `\[` / `\]` delimiters on their own logical lines own display
math across intervening blank lines. An unclosed opener preserves the complete
owned source with a diagnostic. A complete logical line such as `$$x$$` also owns
one display equation. It requires a nonblank body and exactly two dollars at each
edge. The first unescaped closing pair must be followed only by spaces or tabs.
Double-dollar text embedded in a sentence and same-line `\[x\]` stay literal.
The same RichMarkdown-only display predicate MUST interrupt lazy quote/list
continuation and a GFM table body. Both forms allow at most three indentation
columns after the container prefix. Missing container prefixes end the preceding
container before the display owner starts. A table cannot consume the delimiter
or body as a row.
The syntax snapshot represents these display owners as fenced-code leaves with
the `$` or `[` marker respectively; semantic publication recognizes them as
Math, and source editing addresses the complete leaf. Container termination
still bounds a nested source leaf.
Original source, delimiters, CRLF,
selection and history remain authoritative; one successful formula owns one atomic
native display position and a `SemanticRole::Math` child named with its TeX notation.

Math decorations use the shaped child's visible ink, leaving a small gap instead of positioning against the
font's full line box. This applies to over/under bars, hats, tildes, vectors and dots. Dots are filled and keep
a visible diameter across font sizes and DPI; wide-tilde fallback is one smooth wave. Compatible horizontal
MATH variants fit the reserved accent band and retain the gap. Matrix measurement and placement share the
same row-ink metrics and minimum strut, including nested matrices in gathered rows. A following row must
clear the actual matrix/delimiter ink; paired delimiters size to visible content rather than unused font
ascent/descent. Retain authored row spacing, original TeX, source editing, selection and history.
For `left`/`right`, use the child's visible ink plus a small gap and a 0.9-em ordinary strut.
OpenType's `delimitedSubFormulaMinHeight` is a subformula classification threshold, not a minimum height
for every delimiter glyph. Small inner-product angle brackets must remain proportional to their letters.

Aligned, gathered and alignat cells use display style independently of the enclosing inline/display mode.
Their admitted environment aliases follow the same rule. Explicit cell style declarations still take
precedence. Ordinary matrix/array/cases cells retain text style; smallmatrix and subarray retain script
style. `\substack` uses a centered script-style subarray and is distinct from gathered.
Center matrix and array rows on the effective OpenType math axis with a 0.25 em fallback.
Outer solid and dashed array rules reserve half the 0.65 em column gap on their own side.
Unruled edges retain their intrinsic width. Measurement, placement and rule painting use
the same padding.

`RichMath.h` exposes the data-only `ParseMath` model. Supported notation includes
fractions (`frac`, `dfrac`, `tfrac`), indexed roots, simultaneous scripts, Greek and
operator symbols, named functions, text/operator names (including bold and italic
text commands), roman/bold/italic and
blackboard, script, Fraktur, sans-serif and monospace mathematical alphabets, accents,
scalable paired delimiters (including single and double vertical arrows), matrices,
cases, aligned and gathered rows. Alphabet
mapping covers ASCII letters; blackboard, sans-serif and monospace also map ASCII
digits. Other characters are preserved. Matrix rows use `\\` and cells use `&`; shorter rows
are padded with empty cells to the widest row, within the total-cell limit. User macros, packages, file input, evaluation and full LaTeX
compatibility are unsupported. Rejection retains the complete literal equation with
a source-ranged diagnostic, rather than drawing a misleading partial expression.

The bounded native profile records atom classes, font styles, script style and
operator limit policy in its typed model. Variables are italic by default; numbers,
text groups and named operators are upright. Binary atoms at unary positions use
ordinary spacing. Explicit math atom wrappers, display/text/script declarations,
`limits`/`nolimits`, starred `operatorname`, sized `big`/`Big`/`bigg`/`Bigg` delimiters,
and `tilde`/`widetilde` are admitted. Escaped `\|` produces a double vertical bar
as an ordinary atom and as a scalable or sized delimiter. Paired and sized
delimiters also accept `\lparen`, `\rparen`, `\lt`, `\gt`, `/` and `\backslash`.
Text groups collapse source whitespace and remove grouping braces while retaining escaped literal braces. Matrix rows may
have a trailing separator; gathered rows have one column and cases at most two.
`\boldsymbol` and `\bm` request bold while retaining the current math slant;
`\mathnormal` restores default math weight and per-atom slant inside its argument.
Inside an admitted math envelope, `align`, `align*` and `split` use aligned-row
geometry; `gather`, `gather*`, `equation` and `equation*` use centered one-column
geometry. Equation forms admit one row. These bounded aliases do not add numbering.
`\substack{...}` provides up to 16 centered one-column rows, including inside
operator scripts; a trailing row separator is accepted.
`\not` admits ungrouped single relation glyphs `= < > ≤ ≥ ∈ ∋ ⊂ ⊃ ⊆ ⊇ ∼ ≡ ≈ ∣ ∥`
and substitutes their Unicode negations; other operands retain exact source.
Unsupported commands remain local exact source. This is a named native profile,
not a claim of all KaTeX functions or identical TeX font metrics. The selected mathematical face supplies bounded OpenType MATH italic corrections and precomposed vertical delimiter variants when available; larger delimiters use up to 32 distinct part records and 64 total compatible vertical glyph parts per delimiter, with 512 per formula. Connector overlap follows the [OpenType MATH format](https://learn.microsoft.com/en-us/typography/opentype/spec/math); part origins whose ink metrics do not match their advance within two design units use vector fallback. Missing, malformed or oversized font data also falls back. For `\widehat`, `\widetilde` and `\vec`, bounded horizontal variants or assemblies are used when their metrics fit the reserved accent envelope; missing, malformed or incompatible data retains vector fallback. Validated OpenType Device-table deltas for the supported math constants and italic corrections are applied at the formula ppem and converted from pixels to DIP using the effective DPI. Missing or malformed records fall back to the unadjusted design value; variable-font VariationIndex corrections remain unsupported. A single root-level `\tag{label}` or `\tag*{label}` on a display equation stages the body and plain text label separately, centers the body in its containing box and places the label at its trailing edge; the unstarred form adds parentheses. Inline, repeated within one equation or row, nested, or embedded-math labels are rejected to exact source. Supported display align, alignat, gather and equation environments may instead have one independent tag per row as specified above. The full box is the atomic source hit/selection extent; width changes retain shaped body and label. The bounded size declarations `\tiny` through `\Huge` scope to the enclosing group and use the pinned KaTeX size and script-size mapping while preserving source. The bounded annotation commands `\boxed`, `\cancel`, `\bcancel`, `\xcancel`, `\sout`, `\phase` and `\angl` retain their authored source and stage their frame, strike, phasor or actuarial strokes with the formula geometry; nested operands use the same bounds and no brushes or geometry are created during draw. For direct single-glyph script operands whose actual shaped faces match the retained MATH font file, bounded MathKern corner tables adjust horizontal subscript and superscript placement using the two correction heights and OpenType minimum; device deltas are scaled at each glyph ppem. Missing, malformed, oversized, fallback-font or compound-box data uses zero kern. The source and object ownership remain exact. The at-most-4-MiB font snapshot and bounded glyph-indexed tables are shared per geometry generation.
Font lookup and glyph-query HRESULT failures remain retryable; only a known
unsupported font operation or absent/invalid font data uses the vector fallback.
Native `binom`, `dbinom` and `tbinom` form a two-row parenthesized matrix with
explicit display or text style where requested.
A hash-verified KaTeX 0.16.11 source generates 411 bounded alphabetic one-codepoint
symbols and their atom classes; vertical delimiter commands retain the paired native glyph contract.
In math mode ASCII minus and asterisk shape as U+2212 and U+2217; tilde supplies
spacing, and a run of primes becomes a superscript of the preceding atom. A
second explicit superscript on that atom is rejected with the original source.
Math uses the enclosing run's effective body, code or heading size before the
shared 1.15 native-math scale; explicit heading size overrides take precedence.
A caret beside a formula uses the surrounding text line's DirectWrite geometry.
Native `overset`, `underset` and `stackrel` center bounded annotations above or below their base while retaining its atom class; `stackrel` is relational.
Native `\color` and `\textcolor` preserve math atom spacing while applying scoped author ink. `\colorbox` and `\fcolorbox` admit bounded text-mode contents, including nested color and supported text-style commands. Colors are opaque named CSS colors or three- and six-digit hexadecimal values; unsupported colors, alpha forms and embedded math in text-mode boxes remain exact source with a diagnostic. Colored glyphs, rules, variants, borders and backgrounds are staged in authored order. Their deduplicated brushes belong to the exact raster target and are prepared incrementally; paint does not allocate or create resources. Author colors yield to theme ink for selection, high contrast, translucent or unknown backdrops, and fail contrast checks conservatively. Width-only reflow retains completed mathematical shaping and same-target palettes.

Limits are 16,384 source units, 4,096 staging/syntax nodes, 64 parsed nesting
levels, 64 rows/columns and 1,024 cells per formula including generated padding.
Group rows and script wrappers may add AST levels; direct data-only trees have a
separate maximum depth of 130. Math AST nodes, graph nodes/edges/groups and image
placements share a source-ordered ceiling of 32,768 records and 128 admitted
native objects. Capacity refusals publish no partial formula and retain exact
source. Matrix padding is admitted before allocation; matrix measurement walks
each cell once instead of repeatedly finding it from the start of the row tree.
Preparation shapes at most one mathematical leaf per SDK-layout event. Cached
DirectWrite glyphs and line geometry draw in the owner's target with caller brushes;
no filesystem, worker, font downloads or allocation occurs in drawing. Reflow and
device replacement regenerate prepared geometry without changing source.

Every rejected formula has its own Math element, accessible explanation and exact
source diagnostic; rejection cannot overwrite its enclosing link's title or destination.
A persistent native geometry-capacity failure falls back only the affected formula
or complete Mermaid fence, including its original container prefixes and EOLs. Native preparation collects all independently rejected objects in the bounded geometry pass, then rebuilds the semantic publication once; staged partial geometry is never published.
For an individual math formula, DirectWrite `DWRITE_E_UNSUPPORTEDOPERATION` during
leaf preparation is also a persistent object-local rejection: the operation is not
supported by the selected font type. The formula's accessible explanation retains
that unsupported-operation cause; a geometry-capacity rejection instead reports
capacity. Both preserve the exact source, and other semantic content stays rich. The
presentation rejection key includes immutable syntax, width, direction, host
typography/resource generation, effective DPI, binding and local appearance geometry revision.
Repeated idle preparation does not retry the same rejection. A tracked edit outside an unchanged object retains its refusal when its exact syntax owner and diagram container geometry context remain equivalent; changing the view key or object retries it. DirectWrite `GetLineMetrics` reports a one-line-capacity rejection only when it
returns `E_NOT_SUFFICIENT_BUFFER` and reports more than one required line. Other
failed HRESULTs from leaf layout/metrics and image upload, except the explicit
unsupported-image result above, preserve their original
error channel and leave the request retryable. In particular, `E_OUTOFMEMORY`,
`DWRITE_E_UNEXPECTED`, `D2DERR_RECREATE_TARGET` and DXGI device-loss results must not
be converted into permanent source rejection; they remain eligible for explicit
preparation retry or resource-generation recovery.

Unexpected C++ exceptions in semantic staging or native rich geometry, including
`std::logic_error`, follow the API-5 [fatal diagnostic contract](../Core/Core_FailureHandling.md).
They MUST NOT become a successful source fallback or a memoized recoverable error.
Expected capacity, unsupported-input and native-resource refusals instead use their
explicit checked results and source-preserving object-local policy above. Native
host isolation of a checked control failure does not change that distinction or
authorize composition of unavailable geometry.

The native Mermaid engine additionally accepts a bounded `stateDiagram` /
`stateDiagram-v2` profile: direction, simple declarations/quoted aliases,
`[*]` initial/final states, explicit `state Name <<choice>>` diamonds and `<<fork>>` / `<<join>>` bars perpendicular to graph direction, transitions with colon labels and state descriptions. Pseudostate labels are not admitted.
The first nonempty quoted or colon state description replaces the fallback ID;
later descriptions append in declaration order, within the shared label limit.
An explicit description equal to the ID still counts as the first description.
The bounded `classDiagram` profile accepts direction, simple class declarations,
colon members and bounded multiline `class Name { ... }` member blocks, directed/undirected associations and inheritance (`<|--`, `--|>`). Blocks require a standalone closing brace; nested blocks and markup retain exact source with a diagnostic. Member types accept nonempty, non-nested `List~int~`-style generic arguments and display them with angle brackets; malformed or nested forms retain exact source.
One alphabetic `<<annotation>>` per existing class is accepted on a separate line
or inside its block and displayed as `«annotation»` above the class name; repeated,
nonalphabetic or undefined-class annotations retain source.
Class diagrams also accept `note "text"` and `note for Name "text"` with
bounded quoted plain text. Standalone notes occupy their own node; attached notes
use a dotted connection and expose their target and text in the graph alternative.
Simple `namespace Name { ... }` groups, nested at most four levels, use the
shared bounded group layout; identifiers remain globally unique, and group
overlap or unsupported namespace syntax retains source with a diagnostic.
State/class layouts use the deterministic native graph router. Class direction applies to authored
relationship order independently of the marker endpoint: `direction LR` and `Document <|-- Markdown`
place Document on the left, Markdown on the right and the hollow triangle at Document. Apply the same
separation in TB/BT/RL, realization, aggregation and composition. Cardinalities stay at their authored
endpoints. Connector paint shortens only the marked end to the hollow triangle/diamond base; a leading marker
MUST leave the opposite node's stem connected. Actual native rasters cover both marker spellings and all four
directions, independently of CPU path/arrow geometry. The accessible alternative continues to describe the
directed relationship, such as Markdown
inheriting Document. The bounded compartment, multiplicity, style and composite contracts below define
admitted extensions. Unsupported nested class generics, directives and diagram families retain exact source.

Ungrouped acyclic flowcharts may move a node into its latest feasible rank while retaining every minimum
link length and authored node identity. This aligns independent pipeline inputs beside their common
successor. Plain joins/forks use distinct ordered slots on flat-sided boxes and shared empty rank
corridors. Long dependencies choose the outer side nearest their endpoints. Dense many-to-many joins,
labels, groups, curved/sloping shared boundaries and cycles retain their bounded separate-lane routes;
compaction must not merge unrelated lines or shrink measured label clearance. Cooperative work budgets
and deterministic results across chunk sizes remain mandatory.
Flat state and class diagrams with at least two links and at most 128 total nodes plus links
use a common layered order. Keep the authored direction and marker end, including for feedback
links. Order long links alongside the nodes they pass. Reserve the measured caption span, assign
separate ports in track order and align a clear approach when the shape and adjacent ports permit.
An ordinary state self-transition occupies its own side pocket, and repeated flowchart loops
nest in it. Notes, multiplicities, repeated state loops, class loops and larger diagrams retain
general routing. A face whose tracks fit within it receives them in straight lines.

A layered TB or BT diagram wider than 960 DIP is narrowed: a caption reserves its width only at its
own rank, moves to another rank its link passes, or changes places with a neighbor when that adds
no crossing. Members of a subgraph stay contiguous in every rank, and room for frame borders and titles
is reserved outside the turns. A connector may pass straight across an unrelated frame when its
ends lie on both sides, but never turns inside it. A title takes the first clear place in its band.

When the separately spaced ports of two shared faces miss each other by at most one port pitch, slide one
end across so that the connector runs straight. Keep it bent when the straight line would come closer to
another connector than the port pitch, or touch a label or another box.
Wrapped labels of flowchart, state and class connectors, and of flowchart and state nodes, are
centered line by line. Notes, class nodes and compartments keep their leading edge. Filled
arrowheads and hollow class triangles are 10 DIP long and 10 DIP wide, shorter when the last segment is.
Where two solid paths cross with room for a bridge, the horizontal stroke rises over a short
transparent break in the vertical stroke. Keep the bridge clear of the caption background.
Invisible edge labels remain unsupported. Other flowchart grammar and source-provenance rules remain unchanged.

Aligned rows alternate right-aligned left operands and left-aligned right operands at each ampersand pair. Cases use left-aligned expression/condition columns (at most two); ordinary matrices center their columns. Gathered rows have one column. Geometry tests compare the actual cached glyph positions consumed by drawing.

Over-capacity notation conservatively retains the remaining physical inline line (display notation: logical leaf) as literal source with a diagnostic. This prevents nested Markdown interpretation and bounds repeated failed delimiter scans. The consumer inspector uses MathMaximumSourceUnits and clears rather than accepting an oversized value.

The bounded `sequenceDiagram` profile retains participants in first-appearance
order, with plain `participant ID [as label]` and `actor ID [as label]` declarations.
Actors draw a foreground stick figure above their measured alias; participant boxes
and actor labels align above dashed lifelines. Ordered solid `->>` and dotted `-->>`
messages use filled heads; `-)` / `--)` use open heads; `->` / `-->` have no head.
Self messages use a loop. Plain `Note left of ID: text`, `Note right of ID: text`,
and `Note over ID[,ID]: text` frames appear in source order among messages and
cover their referenced lifeline(s). Lowercase `note` is also accepted. Bare
`autonumber` numbers messages from one, excluding notes, without changing authored
labels or source. Custom numbering arguments, activations, loops, grouping,
creation/destruction, directives and other excluded forms retain the entire fence
with a diagnostic. The alternative exposes aliases, note text, derived numbers
and chronological order; its text range owns the exact source fence. Notes share
the existing edge/event budget and staged label resources; drawing allocates no
labels or paths. The shared source, node, edge, label and extent budgets apply.

Directionless `flowchart` and `graph` headers use top-to-bottom placement, matching
the pinned Mermaid 11.4.1 grammar. Explicit TB/TD, BT, LR and RL remain supported.

The bounded `pie` profile accepts an optional plain title and `showData`, followed
by up to 16 unique quoted plain labels and nonnegative decimal values with at most 15
integer digits and two fractional digits. The total must be positive; invalid or
unsupported notation retains the exact fence with a diagnostic. Native sectors
follow source order clockwise and use repeated theme-derived shades with a matching
ordered legend; `showData` includes the original value spelling in the legend.
The accessible alternative exposes the title and all labels and values in order.

The bounded `erDiagram` profile accepts named entities, plain attribute blocks,
solid identifying or dotted non-identifying relationships with plain labels, and
the `||`, `o|`, `|o`, `}|`, `|{`, `}o` and `o{` endpoint multiplicities. Entity
IDs may contain ASCII letters, digits, underscores and hyphens after the first
character. Typed multiplicities use bars, circles and crow's feet in native
geometry and are named in the accessible alternative. Unsupported forms retain
the complete source with a diagnostic; diagram source, node, edge, label and
extent budgets apply.

The bounded `gantt` profile accepts `dateFormat YYYY-MM-DD`, an optional plain
title and sections, and up to 32 tasks of the form `label : YYYY-MM-DD, Nd` or
`label : YYYY-MM-DD, YYYY-MM-DD`. Dates are checked Gregorian dates; durations
are positive whole days and intervals are half-open. A task and the complete
chart may span at most 366 days. Native bars and up to five measured ISO date ticks
use the same calendar scale. The displayed rows identify the task and its section.
The accessible alternative includes authored start and end or duration in source order. Task identifiers, dependencies, status
tags, exclusions and other directives retain the complete fence with a diagnostic.

The bounded `timeline` profile accepts one optional leading `title`, up to
16 nonempty `section` groups, 32 periods and 128 events in total. A period
uses `period : event` with additional `: event` fields on that line or on
following lines in the same section. Title, section, period and event labels
each consume one measured record and retain their original UTF-16 ranges.
Plain labels wrap at the configured width. The literal `<br>` forces a break.
Other markup, direction overrides, missing events and orphan continuations
retain the entire source with a diagnostic. The same source, per-label and
geometry limits as other native diagrams apply.

Columns follow source order from left to right, including repeated dates.
Section captions span their own columns and may expand only those columns.
Events stack top to bottom under their period's mark on the shared axis.
The accessible summary follows authored order. Ink, outlines and fills
use the caller's theme brushes, with no resources created during paint.

The bounded `mindmap` profile accepts one root and up to 127 descendants, with
space-indented levels through depth eight and consistent indentation for each
level. Plain labels and rectangular, rounded and circular label forms are
supported. Native layout measures subtrees from the leaves up, assigns each root
branch to the shorter occupied side (right first on a tie), and preserves sibling
order on that side. A single child shares the parent's centerline. The two sides
use independent row stacks and a fixed gap between facing edges. The accessible
alternative preserves source order. Icons, unsupported shapes, tabs and malformed indentation
retain the complete fence with a diagnostic.

Vertical cyclic flowcharts with at most 64 edges may shorten a multi-rank return
via a clear port or an obstacle boundary. Check at most 24 candidate columns per
side. Retain the incumbent when no shorter candidate clears the connector and
label envelopes. Reserve 16 DIP port spacing and room for a three-way fan-out.
A flat face may align a port to the tip of an adjacent decision when the other
port keeps its clearance.

Focus leaving or returning to a rich editor alone preserves the reading position.
Pending requests to reveal an edited or explicitly selected caret still apply.
Recorded diagrams use the inline edge-label contrast policy. High contrast also
suppresses authored colors in the recorded drawing used for zoom and export.

Flowchart node styles accept comma-separated `stroke-width:Npx` (1–3),
`stroke-dasharray:5 5` or `0`, `font-weight:bold` or `normal`,
`font-style:italic` or `normal`, and opaque `fill`, `stroke` and `color` values
in `#RGB` or `#RRGGBB` form. `style ID`, named `classDef` and `class ID name`
or `ID:::name` accept bounded comma-separated identifier/class lists; definitions
may follow their use, and direct style overrides classes, which override
`classDef default`. Up to 64 named definitions and 512 assignments are retained.
`linkStyle N` or `linkStyle default` accepts width, dash and stroke for existing
zero-based edges, with explicit edge properties overriding defaults. Unsupported
properties, colors, unknown targets/classes and widths retain exact source with
a diagnostic.

A flowchart edge's connector is one path through every point of its route, prepared
with the diagram and stroked with one draw call, so a dashed edge's pattern runs on
across its bends and a thick edge has a bevel join at each (flat caps; a dotted edge
keeps its round dots), which stays inside the ink the segments drew apart; a hollow marker shortens its own
end of that path. Arrowheads, cardinality marks and sequence lifelines are separate
primitives.

Author colors use target-bound solid brushes prepared incrementally before
publication and recreated for a replacement render target. Which authored color
reads on the page colors is decided once per pair of page colors, not at every paint. The chosen text and
outline must contrast against the chosen fill by at least 4.5:1 and 3:1;
edge strokes must contrast against the theme background by 3:1. Otherwise the
corresponding theme colors are used. High contrast and selected/overlay text
use the caller's theme brushes. A translucent document fill or a differently
shaded quote, table header or marked paragraph also uses theme brushes when the
actual backdrop cannot be established by the prepared color context.
Painting creates no palette resources and does
not change borrowed brush attributes.

The retained editor uses each diagram's effective foreground ink for default
connections, arrowheads, lifelines and shape/note outlines in every presentation
style, including Subtle and high contrast. These are document content rather than
decorative rules; the surrounding heading, table and code chrome keeps its separate
decoration brush. Authored colors still use the bounded palette and contrast rules
above. Explicit snapshot/export drawing keeps its caller-supplied stroke contract.
This brush choice performs no new layout, allocation or resource creation during paint.

In the retained editor, arrow-label and relationship-cardinality backing matches the actual diagram canvas
when the effective foreground reaches 4.5:1 contrast there. Subtle presentation uses its shaded code/diagram
surface rather than the node fill. If contrast is insufficient, preparation chooses the smallest neutral
light/dark adjustment that reaches 4.5:1; custom translucent ink that cannot reach that ratio retains its ink
and uses the strongest available neutral backing. The backing remains opaque so crossing routes never show
through label ink. Notes and labels inside filled groups keep their own container fill. Selection, dimmed,
high-contrast and explicit export/overlay passes retain their caller-resolved surfaces. Contrast decisions,
group membership and brush staging occur during bounded preparation; paint does not reshape, allocate,
create resources or change borrowed brush attributes.

Flowchart, state, class, sequence, pie, ER, Gantt, mind map and Timeline diagrams accept one `accTitle: text` and one
`accDescr: text` or multiline `accDescr {` / `accDescr{` block closed by a
standalone `}`. Values are plain text, each bounded to 1024 UTF-16 units;
multiline descriptions join trimmed physical lines with LF, retaining empty
lines. Duplicate declarations, unsupported control characters and unterminated
blocks retain the original source with a diagnostic. The diagram UI Automation
name uses the authored title when present; its help text uses the authored
description, or the generated graph summary when only a title is supplied.
Without an authored title the generated graph summary remains the name.

Class diagrams also accept realization relationships `A <|.. B` and `B ..|> A`, rendered as a dotted line with the hollow triangle at the interface.

Class diagrams also accept dotted association `A .. B` without an arrowhead.

Class member blocks and colon members retain source order; a horizontal separator
precedes the first member and each subsequent attribute/method group change.
A member containing `(` starts a method group; other members are attributes.
At most 16 groups per class are admitted. Additional groups preserve the exact
source with a capacity diagnostic. Separators use measured text line positions,
including wrapped labels and bidi layout, and remain within the class box.

Class relationship endpoints may carry quoted cardinalities of at most 32 ASCII
units drawn from digits, space, `*`, `.`, `+`, `-` and `?`, for example
`A "1" --> "0..*" B`. The labels follow their original endpoints when a
relation reverses, are independently measured, painted beside those endpoints
and included in the accessible graph alternative. If a cardinality label would
overlap a node or another label, native geometry fails closed and the editor
retains the original source with its geometry diagnostic.

Flowcharts admit up to 16 `subgraph ID` or `subgraph ID[title]` containers,
nested at most four levels and closed by `end`. Each requires at least one node;
IDs and titles obey the existing bounded identifier and label grammar. Nodes
referenced inside a group belong to that group and its ancestors; sibling group
membership conflicts, group endpoints, local `direction`, empty or unclosed
containers retain exact source with a diagnostic. Group titles and containment
are exposed in the accessible graph alternative. Native geometry measures titles,
paints nested containers and fails closed when unrelated groups, nodes or labels
cannot fit without overlap. This is a limited flowchart subset, not unrestricted
Mermaid subgraph compatibility.

When every node belongs to the same nested frames, use the ungrouped route
and enclose paths and captions inside the innermost frame. A chain through
different frames reserves clearance for the exact entry titles, border crossings
and captions along the forward axis. Keep the entry perpendicular to each frame.
In ER diagrams, sort shared face slots by the opposite entity's position with
authored edge order as the tie-break. Move each measured multiplicity with its slot.
For layered state and class diagrams, solve the bend offsets together within the
existing band. Keep the original offsets if the bridge and elbow gaps cannot fit
without changing the attachment points, track order or reserved label space.

For cyclic flowcharts, use direction-aware track search in either orientation. A bounded
join pass may exchange target slots in incoming lane order and compact parallel captions
between adjacent faces. Preserve arrowheads on the measured face. A flat state branch can
use a free side port to bypass several exits at once. Check coordinated changes against
nodes, labels, existing strokes and one another before publishing. Retain the previous
geometry if the new paths would share a track or hide an intersection.

State diagrams admit nested `state ID { ... }` composites and
`state "title" as ID { ... }` composites under the same 16-container and
four-level limits as flowchart groups. Initial and final `[*]` pseudostates are
scoped to the enclosing composite. Entry uses a small filled dot. Exit uses a
slightly larger dot with an outer ring. Both use their measured marker boundary
for attachments. Composite boxes, titles and membership are rendered and included in the
accessible graph alternative. Empty/unclosed composites, transitions to a
composite endpoint, overlapping unrelated boxes and unsupported region syntax
retain source with a diagnostic. This profile does not claim unrestricted
Mermaid state-machine support.

State diagrams admit single-line `note left of ID: text` and `note right of
ID: text`. Notes retain their state and composite membership, use the bounded
plain-label grammar, and render a folded-corner box on the requested physical
side with a dotted attachment. Their target and text are included in the
accessible graph alternative. Multiline notes use `note left of ID` or `note right of ID` followed by
plain lines and a standalone `end note`; trimmed lines are joined with LF,
including empty lines and literal semicolons or percent characters. Text is
limited to 1024 UTF-16 units. Colliding notes, unsupported note forms and
unterminated blocks fail closed to exact source.
Before publication, final transformed note bounds MUST exclude every orthogonal
edge segment interior and edge-caption rectangle. A collision publishes the bounded
diagram-extent issue with empty geometry, preserving the complete editable source.
Boundary attachment is permitted; ordinary noncolliding notes remain supported.

Class relationships admit composition (`*--`, `--*`, `*..`, `..*`) and
aggregation (`o--`, `--o`, `o..`, `..o`). The diamond remains attached to the
whole in either spelling; composition paints a filled diamond and aggregation a
hollow one. Dot variants use dotted lines. The accessible graph alternative
describes the part-to-whole relationship and preserves any endpoint cardinalities.

`LayoutOptions::dpi` is the effective device DPI for native math positioning,
defaulting to 96 for standalone callers. It must be finite, greater than zero and
at most 4096. Native and embedded editor hosts supply their current host DPI;
DPI changes invalidate reusable math geometry. Shared immutable MATH bytes
remain reusable, but device adjustments are evaluated again for each math style's
font size and DPI.

Opt-in Rich editor URL paste can turn a selected source label into a link using the current Markdown command planner. It requires a current analysis and an eligible http, https, or mailto destination; unsupported selections and invalid destinations keep ordinary paste. The replacement is one undoable source transaction, and Source mode keeps literal paste.

Structured rich-text clipboard reads may independently request file lists and a CF_HTML fragment alongside Unicode text in one ownership attempt; the legacy file-only transport contract is unchanged. The medium is limited to 266,240 bytes, requires ordered, in-bounds HTML and fragment byte offsets and strict UTF-8, and limits the decoded fragment to 65,536 UTF-16 units. An application may opt into HTML-to-Markdown conversion by supplying a synchronous converter; source, selection, focus binding, mode, and converter identity must remain current before its counted result can be committed as one edit. Failed, invalid, or unsupported conversions fall back to the normal Unicode paste policy; stale conversions are declined, and file lists retain precedence. HTML-only data without a successful converter is not an edit.

During pending Source or semantic layout, logical caret and erase operations use a local source window anchored only at proven Unicode-independent boundaries. Context expands across uninterrupted grapheme and word runs and may reach the document edge; CRLF, regional-indicator parity, Indic conjuncts and emoji ZWJ sequences retain the same boundaries as the full source. The v0 Rich fallback projects complete local physical lines, including preceding line context, through the canonical projection builder; hidden-marker and source-affinity behavior matches a complete projection, and long lines or word runs can extend the window to the document edge.

At the end of a nonempty table cell, file-reference paste can infer the table context when the cell uniquely owns that source position. Row-end positions shared with synthetic padded cells require the retained geometry-site identity; a source-only ambiguous request is declined.

Rich clipboard paste preparation declines malformed or over-budget file lists with false and leaves the caller's replacement, source, selection, and undo history unchanged. Unexpected C++ allocation exceptions enter host fatal diagnostics.

SemanticDocument exposes its source-ordered heading index with level, display name,
collision-resolved fragment slug and exact source/navigation ranges. Fragment resolution
uses the same index as editor navigation. BuildHeadingTableOfContents generates bounded
Markdown links with escaped labels and percent-encoded UTF-8 fragments without editing
the document; a result exceeding the display-unit limit must return an explicit capacity refusal without publication.
`SetOnHeadingLinkNavigated` reports the preceding selection and vertical scroll after
a successful local heading-link navigation, including pointer and keyboard activation.
It requires the selection and publication to remain current through callbacks. Consumers
own storage and restoration of the origin when a document or its view changes.

RichMarkdown admits a bounded presentation suffix immediately after a standalone
image: `{width=48 height=40 align=center caption="Map overview"}`. Fields are
optional, unique and space-separated; dimensions are integer DIPs from 1 through
4096, alignment is left, center or right, and the explicit plain caption is
1–256 UTF-16 units without control characters, quotes, backslashes or closing braces. The
caption retains Markdown punctuation literally even when inline parsing splits it into formatting or link nodes. A single
dimension preserves intrinsic aspect ratio; two set the authored size before
normal viewport-fit admission. Unknown, duplicate, malformed or non-standalone
suffixes remain ordinary literal source. CommonMark and GFM do not consume the
suffix. The image including its suffix remains one atomic source owner; caption
presentation is generated at its authored source anchor, and F2 edits the whole
owner. Caption display is available to text/UIA and rendered export but is not
independently source-editable. Caption is never inferred from a title.

Native HTML images accept bounded quoted integer `width`/`height` and, on a
standalone image leaf, `align` and explicit `data-caption`. The whole supported
leaf validates before projection; unsupported or non-standalone alignment or
caption stays literal. Caption display is generated at the tag's ending source
anchor. Width/height preserve ratio when only one is authored. Geometry and
caption text are prepared with the existing layout and resource budgets; Draw
performs no new shaping or resource allocation.
