# Intrinsic layout and forms

`FlexPanel`, `FormPanel` and `FormField` opt into measurement and arrangement during host preparation.
Existing `Panel`, `StackPanel`, `Toolbar` and manually positioned children retain their explicit bounds.
The embedded view still uses the application's device and scheduling. Composition shapes no text, arranges
no children and allocates no layout storage.

`Control::Measure(context, constraints, desired)` returns a numeric `DesiredSize` and optional baseline.
`LayoutConstraints` has finite, nonnegative minima and optional maximum axes; an absent maximum is unbounded.
Use `LayoutConstraints::AtMost(width)` for a bounded width and unbounded height. Invalid constraints, failed
shaping or a destructive/reentrant callback leave the caller's desired-size output unchanged. An unsupported
custom control returns `E_NOTIMPL`; override the non-pure `MeasureOverride` hook or supply a Flex explicit extent.
An old arranged rectangle is never a fallback intrinsic size.

Labels, buttons, toggles, checkboxes, text fields, combo boxes and numeric steppers use actual DirectWrite
metrics. Toggle state captions reserve their maximum extent, and single-line editors keep stable preferred
width while their values change. `Control::Measure` caches each control's results (two or four, keyed by constraints)
for its measure revision, host, typography, DPI, flow and density, and every parent shares them; color and hover changes
do not invalidate shaping. Text, wrapping, font, DPI, density, flow direction and ownership changes invalidate their
dependencies. A custom control must call `InvalidateMeasure` whenever anything its `MeasureOverride` reads changes;
otherwise every parent reuses its earlier size. A control whose size never depends on the maximum constraints (text that
does not wrap) may override `MeasureDependsOnMaximum` to return `false`, and is then measured once for every maximum.
The first measurement initializes the host's typography resources before recording its cache identity.
A host's preparation visits only the branches that asked for layout or preparation, and a library setter on a child of a
`FlexPanel` whose control measures to the same size as before, under every constraint the current layout asked it (a
label's text inside its minimum width), lays out that control alone: its ancestors keep their arrangement. Below any other
container (a `FormPanel`, your own panel) the change reaches the ancestors as before. A measurement you make right after a setter, in the same call, already sees the new size. A setter you call from a
callback during a preparation (your control's content preparation, a size callback, your own layout) is laid out in that
preparation when its branch has not been reached yet, and otherwise by another preparation, which the view asks for (an
embedded view's `NeedsPreparation`, a window host's next frame); a hidden branch waits until it is shown. Your callbacks may
remove, move or add controls, or clear the root, at any of these points. A child
given an explicit size in `SetChildOptions` never changes its parent's layout. A container whose layout failed (text over
the budget, a child whose measure failed) keeps its previous geometry and is laid out again on any change below it, and a
measurement that failed never leaves an older size answering in its place. A position-only move keeps a label's text
layout ([layout invalidation scopes](../Specs/UI/UI_ControlsAndLayout.md#layout-invalidation-scopes)).
`DXUI_HAS_INTRINSIC_LAYOUT` identifies headers with these APIs; rebuild the library and consumer together when
adopting a new pin because adding a virtual hook changes the C++ ABI.

Flex supports row/column flow, explicit wrapping, gap, padding, grow weights and cross-axis alignment. Call
`SetChildOptions` to declare a child's minimum, maximum, explicit size, grow weight and alignment. Geometry
mirrors in RTL while ownership and tab order retain their logical sequence. Each Flex has at most 1,024 live
children (a removed child frees its place). Library text shaping consumes at most 65,536 UTF-16 units in one container measurement pass, including
nested containers and repeated uncached labels. Each standalone measured text value has the same bound.
Cached results consume no shaping budget. Custom hooks remain responsible for their own bounded work.
Flex stages represented endpoints before moving children, preserving minima, gaps and padding at fractional
origins. Positive dimensions or insets that collapse at extreme coordinates fail before geometry changes.
End alignment anchors to the represented line endpoint. Prepared content and overflow include actual occupied
geometry with padding; pure measurement still reports the preferred extent.

```cpp
auto root = std::make_unique<DxUi::Panel>();
auto* form = root->AddChild<DxUi::FormPanel>();
form->SetBounds(D2D1::RectF(16.0f, 16.0f, 440.0f, 300.0f));
form->SetColumns(1);
form->SetLabelPlacement(DxUi::LabelPlacement::Above);
auto* width = form->AddField(L"canvas.width", L"Width in pixels");
auto* editor = width->AddEditor<DxUi::NumericStepper>();
editor->SetValue(1280.0); // application-owned draft
width->SetDescription(L"Choose a width between 1 and 4096 pixels.");
width->SetRequired(true);
// Present the application's validation result; this does not mutate the value.
width->SetValidation(DxUi::ValidationState::Error, L"Enter a width between 1 and 4096.");
host.SetRoot(std::move(root));
// host preparation arranges the opted-in form; explicit preparation is also available:
const HRESULT result = form->ApplyLayout(host);
```

Check the returned HRESULTs and nullable construction results in production code. A FormPanel accepts at most
256 live fields (a removed field frees its place), with nonempty unique IDs of at most 65,536 UTF-16 units. `AddEditor` accepts one editor; a failed
binding removes the inserted editor while the field remains live. A field's standalone measurement uses an
above-editor label; the form supplies the shared beside-label context without mutating measurement inputs.
Default editor preference is 180 by 32 DIP. `SetEditorPreferredSize` accepts an application-selected extent
with at least 48 DIP width and a positive height. Beside-label forms retain at least 108 DIP per column rather
than collapsing labels and editors. A narrow or short body reports `GetLayoutOverflow`; the application
provides scrolling or a wider responsive tier. `GetContentSize` supplies the prepared scroll extent.
Successful editor measurement retains its intrinsic minimum, including NumericStepper unit and button chrome.
Uniform columns expand when necessary. Unsupported custom editors use their declared preference, shrinking
only as far as the 48-DIP minimum. Forms settle column widths in at most four passes with one shared text budget;
a custom minimum that keeps growing returns `HRESULT_FROM_WIN32(ERROR_RETRY)` before geometry changes.
The settled width is cached until its control, typography, host, available width or horizontal origin changes.

Column/label-placement changes retain the same editor, draft, selection and logical tab order. Reflow that moves
a pressed control cancels its old press before coherent input geometry is published. Put fixed actions in a
separate sibling and continue using `ArrangeMeasuredActions` for action wrapping.

The semantic editor exposes its field ID, label name and `LabeledBy`, description as `HelpText`, required state,
`IsDataValidForForm` and the textual error as `ItemStatus`. For a NumericStepper those properties belong to its
TextField. Empty error explanations are rejected. Hidden, detached or destroyed labels have no effective
relationship; a retained provider cannot alias a replacement at the same path. Property events use immutable
snapshots and stop after reentrant teardown. Generic controls may use `SetAccessibleFormProperties` for the
same weak label relationship without transferring ownership.

Measurement and numeric validation fail before applying child bounds. A callback that changes layout inputs,
ownership, host, focus or another branch stops an active arrangement with `E_ABORT`; the host retries preparation
before publishing usable input geometry. When a host prepares pending layout and an owner's layout fails (text
beyond the shaping budget, an unsupported child without an explicit size), it keeps that owner's previous geometry,
paints the frame and reports the failure once through `DxUi::Diagnostics::sink`; fix the content and the owner lays
out again. Unchanged label, description, validation and required values are no-ops, so validating on every edit
relays out only when the answer changes. Returned native or checked measurement/layout and validation HRESULTs
remain explicit failures; retry only when the operation's checked-result contract permits it. Unexpected C++
allocation exceptions, including during accessibility publication, take the host fatal diagnostic path and do
not permit a presentation-update retry. Forms do not implement a validation engine or a save transaction.
Each field's complete translated geometry is staged before the first bounds callback, using the exact represented
label/editor edges for measurement. Arrangement does not remeasure after geometry has begun changing. Detached
forms also verify earlier siblings and editor bounds after callbacks. `ClearChildren` retires the old semantic
bindings before detach notifications, so an editor bound by a detach callback remains the live replacement.
Flex also preserves options assigned to children added by detach callbacks. A nested pure measure retires an older
arrangement's scratch records before it can move later children. Flex stages absolute endpoints in logical order,
correcting fractional inward rounding while preserving minima, gaps and applicable maxima. Collapsed positive
extents or incompatible numeric limits fail before any bounds callback. `Measure` reports preferred size;
`GetContentSize` after a successful arrangement also includes the occupied represented extent and padding.

## A control smaller than what it draws

Give a control the size it needs, or hide it with `SetVisible(false)`. Some parts keep a fixed size whatever the
bounds: a `Toggle`'s track, a `Checkbox`'s box, a `RadioButton`'s ring. Laid out at 0 by 0 or a few DIP, such a control
paints outside its bounds, over its neighbours. When only shapes are outside, that part can stay on screen when the
control changes, moves or goes. When its text is outside too, every change of the control repaints the whole view,
which is slow ([the rule](../Specs/UI/UI_ControlsAndLayout.md#controls-smaller-than-what-they-draw)).

With a Debug build of DxUi you see it in the window: a magenta outline around the control's bounds and what it drew,
with one line of text such as `DxUi::Toggle: bounds 0 x 0, draws 34 x 20 (paints outside its bounds; see the debugger
output)`. A narrow view cuts the end of the line. The whole message is in the debugger's output window and in
`DxUi::Diagnostics::sink` (level `warning`) when you set one. It names the control, its parents and its automation id,
says how far it paints past each side, and gives a size to give it:

```text
DxUi: a control paints outside its bounds.
Control: DxUi::Toggle "Motion" (automation id motion-toggle), child 0 of DxUi::Panel.
Its bounds: left 240, top 100, 0 x 0 DIP. The library allows it 3 DIP around them.
It drew: left 201, top 90, 34 x 20 DIP, which goes past its bounds by 39 DIP on the left, 10 DIP above, 10 DIP below. Its text goes outside too.
Why it matters: it paints over its neighbours, and every change of it repaints the whole view, which is slow.
```

The size it gives is where the control's own shapes fit; its text may need more, so prefer the size the control
measures. The message comes once; it comes again only when you gave the control other bounds, it painted inside them
and it is outside again. A control outside only while the pointer is over it is reported at the first hover, and marked
at each. The mark goes when the control paints inside its bounds, is hidden or is removed. It takes no focus or input
and is not in the UI Automation tree; at most 16 controls of a window are marked at a time. Your sink runs inside the
paint: record the text and return, and change no control there.

A program that compares pictures of a Debug build turns the marks off at its start; the messages still come:

```cpp
#include <DxUi/Diagnostics.h>
DxUi::Diagnostics::paintBoundsMark = false; // this module; read at each host's next frame
```

The switch belongs to the executable or DLL that links DxUi: when both an application and its plug-in DLL link the
library, each sets its own.

What a mark does not show: no control is marked while the `PageHost` above it moves from a page to another (the marks
are back once the page has landed); a control that glides to a new place in a panel has its mark at the final place;
content on a compositor layer is drawn above a mark; the numbers of the line are those of the last message; and a mark
stays when your own panel, of a class that declares no extent, stops painting a child without hiding it.

No message is not a proof: it does not see a `Tree`, a `ComboBox` or a `TabControl`, text alone, or your own subclass of a
library control unless its constructor calls `DeclarePaintOverhang()`. A Release build draws and says nothing.

`performance-forms.ps1` runs the library's synthetic manual/form comparison with layout and pixel parity checked
before timing. It retains a candidate-only diagnostic report and raw native bytes; it cannot qualify the paired
regression policy or consumer performance. See the [performance guide](performance.md).

The [10 October native/form/Grid evidence](../Measurements/Layout/2026-10-10/README.md) retains its exact-source
local x64 noninteractive and foreground results, six builds and two eight-field form profiles. Unchanged work and
composition allocate no tracked C++ memory; Form retains 7 KiB more warm plain C++ memory than Manual, released on
fixture destruction. These diagnostic costs establish no speedup or paired regression acceptance. Later executable
changes require fresh evidence; native ARM64, physical-input and consumer qualification remain separately tracked.

The [11 October integration packet](../Measurements/UiComposition/2026-10-11-integration/README.md) binds final
native source `bf11ba44` to three passing focused x64/four-suite foreground profiles, zero skips, restoration and
actual input comparisons across archival. The `284a9ec6` and `061748aa` runs remain historical. Performance-policy,
native ARM64 runtime/foreground, physical-input/device and consumer adoption remain separate; PR CI requires
review at its own exact source/build identities.

The [final PR/remote-merge evidence](../Measurements/CiBudget/2026-10-11-cold-build/final-ci.md) records normal #73
integration and 38 added functions completing in all six native profiles, plus 18 reviewed current-source harness
images. The original failed policy/aggregate and six unlaunched ARM foreground outcomes remain explicit. Native ARM
ordinary runtime evidence does not close its foreground/resource, physical-input or consumer adoption gates.

Native/embedded library tests, [gallery captures](gallery/README.md) and the
[design system](../Specs/DesignSystem/README.md) describe library support. Actual consumer pin updates,
Apply/Cancel parity, physical IME/touch and native ARM64 foreground/resource qualification remain separately tracked in the
[qualification plan](../Specs/Plans/Done/ConsumerUiQualification_2026-10-11.md). The completed S0-S2 library work is
recorded in [Done](../Specs/Plans/Done/ConsumerUiImprovements_S0_S2_2026-10-04.md); deferred S3-S7 proposals have their
own [WIP plan](../Specs/Plans/Done/ConsumerUiImprovements_S3_S7_2026-10-11.md).
