# Upgrade a DxUi consumer

## API 6

API revision 6 is unreleased. The migration includes source changes, changed object layouts and runtime contracts.
Select a qualified exact commit before changing a product's pin. The revision-6 compile fixture is
[`ConsumerApi.Tests.Revision6.cpp`](../Tools/ConsumerApi/ConsumerApi.Tests.Revision6.cpp).

> Scope distinction: SDK test status in this repository (compile fixtures, unit/embedded/control suites, and SDK packaging checks) and released consumer support describe different scopes. A passing DxUi SDK revision-6 build or test run does not itself adopt revision 6 or qualify any downstream application repository; each consumer adopts and qualifies its pin in its own repository plan.

Changes in API 6:

1. [Embedded animation request](#embedded-animation-request)
2. [One user-settings call](#one-user-settings-call)
3. [Markdown syntax records read on demand](#markdown-syntax-records-read-on-demand)
4. [Semantic document records and display map read on demand](#semantic-document-records-and-display-map-read-on-demand)
5. [Pointer identity in embedded dispatch](#pointer-identity-in-embedded-dispatch)

Behaviour an existing application meets without changing its code, and the additive surface, follow the source breaks:
[scrolling motion](#scrolling-motion), [paint scale inside translated
controls](#paint-scale-inside-translated-controls), [hairlines and popup shadows](#hairlines-and-popup-shadows), [touch
and pen as pointer input](#touch-and-pen-as-pointer-input), [control motion](#control-motion), [tab
reorder](#tab-reorder), [page transitions](#page-transitions), [overlay materials](#overlay-materials), [marks of a Debug
build](#marks-of-a-debug-build), [public
structures that grew](#public-structures-that-grew) and [additive surface](#additive-surface).

Not a compile break, but a consumer must know it: native frame pacing gives `ControlHost` new data members, so its object
layout differs from revision 5's; rebuild every module that includes DxUi headers against the same headers and library.
A native host now presents a frame only when the previous one has left the swap chain's queue, so `UpdateWindow` on its
window no longer guarantees a presented frame when it returns (see [hosting](hosting.md#native-hwnd-host)),
and its paced frames arrive as a registered message on its window: forward every message to `HandleMessage`, as hosting
already requires, and keep dispatching messages. It also presents only the rectangles that changed (partial present, see
[hosting](hosting.md#native-hwnd-host)): an application that drew into the host's swap chain itself no longer has that drawing
painted over at every frame, only at the host's next whole frame (`Invalidate`).

UI Automation reads the kind each library control class records when it is constructed. `RadioButtons`, `ProgressBar`,
`ThroughputGraph`, `ScrollPanel` and `RichTextEditor` record it through a member whose initializer runs where the code that
constructs them is compiled, so a module compiled against revision-5 headers makes these controls with no kind: the radio
group, the progress bar and the graph publish no UI Automation element, a `ScrollPanel` is no scroll scope (its scrolls then
build the whole window), and a `RichTextEditor` is not published as a rich text editor. Rebuilding against the revision-6 headers, which every
module needs anyway, gives every control its kind.

A `PageIndicator` enters the default tab order once it has at least two pages. Set its page count before restoring focus to it.

Not compile breaks either (W2.4, then W5.12): a blurred popup (`ComboBox` list or menu popup with
`OverlayMaterial::Mica`, `MicaAlt` or `Acrylic`) looks different, see [Overlay materials](#overlay-materials). While an
`EmbeddedHost` is attached on a thread, the native device stack of that thread's popups is kept between menus, and
released 30 seconds after the thread's last native popup or window host closed (on a thread that dispatches messages);
`DxUi::ReleaseRetainedNativeDeviceStack()` gives the memory back earlier (see
[hosting](hosting.md#device-recovery-and-ownership)). `TransientSurfaceBackdrop` gains retained members and
`ReleaseRetainedBlur`, so its layout differs too.

Not a compile break either (additive, W9.4): `EmbeddedStatistics` gains `retainedGlyphRunCells`
(`DXUI_HAS_RETAINED_GLYPH_RUN_STATISTICS`), the `Grid` cells drawn from the glyph runs captured from their layouts. Such a
cell keeps no layout, so `retainedTextLayouts` falls by the same number. The struct's layout and `Grid`'s private members
change, so rebuild every module against the same headers. A single-line `Grid` cell draws the same pixels as before
(see [Grid cell glyph runs](../Specs/Core/Core_PerformanceAndResources.md#grid-cell-glyph-runs)).

Additive too (W9.2): a native window host releases its swap chain when its window is minimized
or hidden, and trims DxUi's own native device once no window or popup on the thread presents; the restore paints one
whole frame. A composition-mode chain is shown only after its first frame is presented. New:
`GraphicsDevice::ClearCachedResources()`, a hint an embedded application calls before it trims its own device;
`DxUi::QueryNativeVideoMemory` and `DxUi::NativeVideoMemory` (see [hosting](hosting.md#video-memory)). `ControlHost`
gains one data member, so rebuild against the same headers and library.

### Embedded animation request

An embedded application asks the view when it next needs the application's clock. Revision-5 code that asks
`NeedsAnimation()` or tests `AdvanceAnimation`'s result as a `bool` fails with errors such as `'NeedsAnimation': is not a
member of 'DxUi::EmbeddedHost'` and `cannot convert from 'DxUi::EmbeddedAnimationRequest' to 'bool'`.
`DXUI_HAS_EMBEDDED_ANIMATION_REQUEST` marks headers that have the new surface. Native `ControlHost` hosting needs no
change.

| Revision 5 | Revision 6 |
| --- | --- |
| `view.NeedsAnimation()` | `view.GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None` |
| `bool more = view.AdvanceAnimation(now);` | `DxUi::EmbeddedAnimationRequest next = view.AdvanceAnimation(now);` and `more` is `next.kind != Kind::None` |
| a timer or frame loop running while `NeedsAnimation()` | sleep until the request: `None` sleeps, `Continuous` advances every frame, `Deadline` advances once at `dueTickMs` on your own clock |
| "call only while `NeedsAnimation()`" | an `AdvanceAnimation` with nothing requested does nothing and returns `None` |
| `view.Attach(pool, {context, requestPreparation})` | `view.Attach(pool, {context, requestPreparation, nowTickMs})`: your clock is required; `Attach` returns `E_INVALIDARG` without it |
| `view.Attach(graphics)` | `view.Attach(graphics, {context, requestPreparation, nowTickMs})`. The one-argument call still matches the signature and returns `E_INVALIDARG` at runtime. |

`AdvanceAnimation` still takes your application's milliseconds and the clock rules are unchanged: the first advance after
a pause only sets the baseline, a tick that goes back adds nothing, and the clock saturates. `EmbeddedCallbacks::nowTickMs`
returns the same clock, read by the view wherever it takes a time stamp between advances (input, setters, a caret
restart, a tooltip delay), so stamps are current however long your application sleeps; it is required, so no view can be
attached with a clock that stops between advances. A request's `dueTickMs` is on that same clock; it is 0 when the view
needs its baseline advance, may already have passed, and is never beyond the end of your clock's range (such a deadline
is `None`). The polling loop, the loop that sleeps until the request and the timer-driven message loop are shown in
[hosting](hosting.md#input-dpi-and-animation); polling every frame stays correct, but only the other two let an idle or
blinking view stop waking the application. The view remembers the request it last reported and calls
`requestPreparation` when it needs you sooner, so sleeping until the last request you read is safe; read the request
after that callback. `DXUI_HAS_EMBEDDED_APPLICATION_CLOCK` marks headers that require the clock.

Behavior changes with unseen motion (no code change needed): library motion scrolled out of view or hidden is held, so
a view whose only motion is unseen reports `None`; the preparation that shows it again catches it up and calls
`requestPreparation` when it needs frames again. A `Button` disclosure chevron now follows your clock from the state
change like every other transition: after a hidden period or a pause in advances it shows where the clock puts it (it no
longer resumes where it stopped), and a long delta you pass while it is seen moves it by the whole delta. If you want
hitch protection, clamp the deltas you pass to `AdvanceAnimation`. See [hosting](hosting.md#input-dpi-and-animation).

### Borrowed work scheduler

Additive; no code change is needed. `DXUI_HAS_WORK_SCHEDULER` marks headers with `DxUi::IWorkScheduler`,
`DxUi::WorkItem` and `ControlHost::SetWorkScheduler`/`GetWorkScheduler`. An application that owns a thread pool may lend
it to a host so a `RichTextEditor` hands the rest of its Markdown parse and semantic build, after each request's first
slice on the owner thread, to work items; text layout stays on the owner thread and DxUi itself still creates no worker
for it. Without a scheduler preparation stays cooperative on the owner thread as before, with one change that applies to
every embedded view: `PrepareInteraction` no longer closes text input for pending content (it keeps the state and
withdraws only an interaction layout it cannot acknowledge), which restores the behaviour from before pull request 388.
See [hosting](hosting.md#borrowed-work-scheduler) for the contract. `ControlHost` gains two data members, so rebuild against
the same headers and library.
### One user-settings call

When your window receives `WM_SETTINGCHANGE`, call `view.Controls().RefreshUserSettings()` for each embedded view, and
for each native host attached to a child window (Windows sends the message to top-level windows only; forwarding it to
the child host's `HandleMessage` works too). It re-reads every user setting a host keeps: caret blink time, caret
timeout, tooltip hover time. Earlier development builds had a separate call per setting; no released revision did.

### Markdown syntax records read on demand

A `MarkdownSyntax` publication shares the storage of every unchanged top-level block with the parse before it, so its
source and its records are no longer contiguous arrays: they are read through sequences that compute each record, with
the same absolute offsets and indices as revision 5, when it is read. Revision-5 code that binds the accessors to vectors or
spans, takes the source as a `std::wstring_view`, or slices with one argument fails with errors such as `cannot convert
from 'DxUi::RichText::RecordSequence<DxUi::RichText::MarkdownNode>' to 'const std::vector<...> &'`, `'substr': is not a
member of 'DxUi::RichText::TextSequence'` and `'DxUi::RichText::MarkdownSyntax::Slice': function does not take 1 arguments`. `DXUI_HAS_BLOCK_SHARED_SEMANTICS`
(from `<DxUi/RichRecords.h>`, which `<DxUi/MarkdownSyntax.h>` includes) marks headers that have the new surface. In the
order code usually meets them:

| Revision 5 | Revision 6 |
| --- | --- |
| `std::wstring_view source = syntax.Source();` | `DxUi::RichText::TextSequence source = syntax.Source();`: `source[i]`, `size()`, `empty()`, `front()`, `back()`, `find`, `find_first_of`, `find_last_of` keep their meaning; `source.Slice(first, last, buffer)` for a range, `source.Equals(text)` to compare, `source.CopyTo(text)` for the whole text (a copy the size of the document); there is no `data()`, `substr` or conversion to a view |
| `snapshot.MatchesText(syntax.Source())` | unchanged: `SourceSnapshot::MatchesText` has an overload taking the `TextSequence` |
| `const std::vector<MarkdownNode>& nodes = syntax.Nodes();` (also `Blocks`, `Lexemes`, `Inlines`) and `std::span<const ...>` from `EmptyLines`, `Diagnostics`, `Footnotes`, `FootnoteReferences` | `auto nodes = syntax.Nodes();`: a `DxUi::RichText::RecordSequence<MarkdownNode>` with `size()`, `empty()`, `[i]`, `front()`, `back()` and random-access iterators; hold it by value, never as a reference member |
| `const MarkdownNode& node = nodes[i];`, `&nodes[i]`, a pointer into the vector | records are returned by value, as a plain `MarkdownNode`: `const auto& node = nodes[i];` and `const auto& block = nodes[i].block;` still work (the temporary lives as long as the reference); `&nodes[i]` does not compile; `&node` for a range-for element compiles but is valid only inside that iteration. Keep the index, or a copy: `MarkdownNode copy = nodes[i];` |
| `node.lines` as a `std::vector<MarkdownContentLine>` | a `RecordSequence<MarkdownContentLine>`: loop over it or index it; `std::span(node.lines)` does not compile |
| `inline.value`, `inline.destination`, `inline.title`, `footnote.label` as `std::wstring` | `std::wstring_view` borrowed from the parse; `std::wstring copy(inline.value)` where an owned string is needed |
| `inline.filteredHtmlOpeners`, `footnote.references` as `std::vector<std::size_t>` | `RecordSequence<std::size_t>` |
| `const MarkdownFootnoteReference* reference = syntax.FootnoteReferenceFor(i);` | `std::optional<MarkdownFootnoteReference> reference = syntax.FootnoteReferenceFor(i);` |
| `syntax.Slice(range)` | `syntax.SliceInBlock(range)` for the own range of a node other than the document, an inline, a content line or a lexeme; `syntax.Slice(range, buffer)` for anything else (a selection, the document node, a range you compute from two records) |
| `syntax.TrySlice(range, view)` | `syntax.TrySlice(range, buffer, view)` |

`SliceInBlock` reads a range inside one top-level block without copying; a range that crosses top-level blocks is a contract
failure (fatal, `E_BOUNDS`) in every configuration, so a revision-5 one-argument `Slice` of a selection must become the
buffered `Slice`, which returns a view of the parse when the range lies in one stored block and assembles it into `buffer`
otherwise. An empty range is accepted by `SliceInBlock` at every offset. A record index at or past `size()`, and a source
unit at or past `size()`, are the same contract failure.

A default-constructed `TextSequence` is empty. Its `Slice(0, 0, buffer)` returns an empty view and leaves the buffer
untouched. `CopyTo(output)` clears the output.

Records returned by value: in revision 5, `&syntax.Nodes()[i]` and `for (const auto& node : syntax.Nodes())
keep.push_back(&node);` kept a pointer into the parse. In revision 6 each element is a temporary: `&syntax.Nodes()[i]` no
longer compiles, but the address of a range-for element (`&node`) still compiles and is valid only inside that iteration,
and the compiler does not catch it. Nor does it catch the address of a member of an element (`&node.block`), or a lambda
that captures a loop element by reference and runs after the iteration. To keep a record, copy it (`MarkdownNode copy =
node;`, `std::optional<MarkdownNode>`, a `std::vector<MarkdownNode>`) or keep its index.

What silently goes wrong otherwise: while the library itself moved to revision 6, a command kept `enclosing = &node` from
a range-for over `Inlines()` and later skipped that inline with `&node != enclosing`. Every loop element is a temporary at
the same address, so the test was false for every inline and a check meant for the others never ran, with no warning.

```cpp
// Revision 5
const MarkdownNode* fence = nullptr;
for (const auto& node : syntax.Nodes())
    if (node.block.kind == MarkdownBlockKind::FencedCode)
        fence = &node;                       // revision 6: compiles, and dangles after the iteration
// Revision 6
std::optional<MarkdownNode> fence;           // or: std::size_t fenceIndex
for (const auto& node : syntax.Nodes())
    if (node.block.kind == MarkdownBlockKind::FencedCode)
        fence = node;
```

Binding references to members of an element keeps working, because the element is exactly the record type:
`const auto& block = nodes[i].block;` and `for (const auto& line : nodes[i].lines)` keep the element alive as long as
the reference or the loop.

Lifetime: every view and sequence a record carries borrows from the parse. Keep the `std::shared_ptr<const MarkdownSyntax>`
alive while you use them; a view kept after the last reference to its parse is released dangles, as a view into a
destroyed string would, and no compile error warns of it. A sequence object, and a `TextSequence`, remember the block they
last read to make reading in order cheap: use each one from one thread (make one per thread; the publication itself may be
read from any thread).

### Semantic document records and display map read on demand

A `SemanticDocument` publication, like the parse it presents, is no longer stored as contiguous arrays: its records, its
display text and its spans are read through the same sequences, computed when read with the absolute offsets and indices
revision 5 stored. Revision-5 code that binds the accessors to spans, takes `Map()` as a `SourceDisplayMap` or its display
text as a `std::wstring_view`, or reads the accessors as contiguous arrays fails with errors such as `cannot convert
argument 1 from 'const DxUi::RichText::SemanticDisplayMap' to 'const DxUi::RichText::SourceDisplayMap &'`, `'Source': is not a
member of 'DxUi::RichText::SemanticDisplayMap'`, `'substr': is not a member of 'DxUi::RichText::TextSequence'`,
`'<function-style-cast>': cannot convert from 'DxUi::RichText::TextSequence' to 'std::wstring'` and `'data': is not a member
of 'DxUi::RichText::RecordSequence<DxUi::RichText::SemanticElement>'`. The
same `DXUI_HAS_BLOCK_SHARED_SEMANTICS` marks headers that have this surface. The standalone `SourceDisplayMap`
(`TryBuild`/`Build`) is unchanged, and so are the element-index calls of `RichTextEditor`. In the order code usually meets
them:

| Revision 5 | Revision 6 |
| --- | --- |
| `const SourceDisplayMap& map = document.Map();` | `const DxUi::RichText::SemanticDisplayMap& map = document.Map();` (or `const auto&`). `ToDisplay`, `ToSource`, `TryToDisplay`, `TryToSource`, `DisplayRanges`, `SourceRanges`, their `Try` forms, `SnapDisplayBoundary` and `TrySnapDisplayBoundary` keep their signatures and meaning; a function taking `const SourceDisplayMap&` must take the semantic map instead |
| `map.Source()` | `document.Syntax()->Source()` (a `TextSequence`, see above); `map.SourceLength()` for its length |
| `std::wstring_view display = map.Display();` | `DxUi::RichText::TextSequence display = map.Display();` with the members listed above for the source; `map.DisplayLength()` for its length, `map.DisplayUnitAt(i)` for one unit, `map.DisplayText(range, buffer)` for a range (a view of the publication when the range lies in one stored block, assembled into `buffer` otherwise), `map.TryDisplayText(range, buffer, view)` to have a bad range reported instead |
| `map.Display().substr(first, count)`, `.starts_with`, `.ends_with` | `map.DisplayText({first, first + count}, buffer)`, then the view's own members |
| `std::span<const DisplaySpan> spans = map.Spans();` | `auto spans = map.Spans();`: a `RecordSequence<DisplaySpan>` |
| `std::span<const SemanticElement> elements = document.Elements();` (also `Paragraphs`, `Headings`, `Navigation`, `Diagnostics`, `Runs`, `SourceRuns`) | `auto elements = document.Elements();`: a `RecordSequence` of the same record; hold it by value |
| `const SemanticElement& element = elements[i];`, `&elements[i]`, a pointer into the span | records are returned by value, exactly as for the parse: `const auto& element = elements[i];` works, `&elements[i]` does not compile, `&element` for a range-for element compiles and is valid only inside that iteration; keep the index or a copy |
| `element.name`, `element.destination`, `element.title`, `heading.name`, `heading.slug` as `std::wstring` | `std::wstring_view` borrowed from the publication; `std::wstring copy(element.name)` where an owned string is needed. `SemanticElement` and `SemanticHeading` are now aggregates (no user-declared constructor) |

The same contract failure (fatal, `E_BOUNDS`, every configuration) applies to a record index at or past `size()`, a
display unit at or past `DisplayLength()`, and a reversed or out-of-range range given to `DisplayText`.

Records returned by value, as for the parse: an element is a temporary, so a pointer kept from a loop dangles without
any compile error. In the library's own export, five lists kept `&heading` or `&element` from loops over `Headings()` and
`Elements()` (links, objects, abbreviations, blocked fragments, headings by slug); they now keep indices. Nor do
addresses identify elements: in a test, `&other != &element` inside a count over `Elements()` compared two live
temporaries, which never share an address, so every element counted itself; compare indices instead.

```cpp
// Revision 5
const SemanticElement* link = nullptr;
for (const auto& element : document.Elements())
    if (element.role == SemanticRole::Link)
        link = &element;                      // revision 6: compiles, and dangles after the iteration
// Revision 6
std::optional<SemanticElement> link;          // or: std::size_t linkIndex
for (const auto& element : document.Elements())
    if (element.role == SemanticRole::Link)
        link = element;                        // its name, destination and title still borrow from document
```

Lifetime: an element's or heading's views, and the display text and spans, borrow from the `SemanticDocument`. Keep the
`std::shared_ptr<const SemanticDocument>` alive while you use them: a copied `SemanticElement` is a set of views, not an
owned copy, so it dangles as soon as its publication is released, with no compile error. A sequence and a `TextSequence`
belong to one thread, as above.

### Pointer identity in embedded dispatch

An embedded application says which pointer an event comes from, and controls read the same shape in both hosts.
`PointerEvent::device` is replaced by `PointerEvent::pointer`, a `DxUi::PointerDetails` (device, the contact's pointer
id, pen pressure and tilt, confidence, barrel and eraser). Revision-5 code that names the member fails with `'device': is
not a member of 'DxUi::PointerEvent'`. Code that passed the device as the sixth value of a braced `PointerEvent` still
compiles, because the device is the first member of `PointerDetails`; wrap it in braces (`{device}`) to keep `/Wall`
quiet (warning C5246). `DXUI_HAS_POINTER_DETAILS` marks headers that have the new member. A control reads the pointer
from `ControlHost::GetPointerDetails()`; `GetPointerDevice()` stays and returns its `device`.

| Revision 5 | Revision 6 |
| --- | --- |
| `event.device = DxUi::PointerDeviceFromMessageExtraInfo(GetMessageExtraInfo());` | `event.pointer.device = DxUi::PointerDeviceFromMessageExtraInfo(GetMessageExtraInfo());` (a mouse message: nothing else) |
| `DxUi::PointerEvent{action, x, y, keys, 0.0f, device}` | `DxUi::PointerEvent{action, x, y, keys, 0.0f, {device}}` |
| one touch or pen contact at a time, as the mouse | from `WM_POINTER*`: `event.pointer.id = GET_POINTERID_WPARAM(wParam)` (never 0: id 0 names no contact and is never tracked) and, for a pen, `pressure` (`POINTER_PEN_INFO::pressure / 1024.0f`), `tiltXDegrees`/`tiltYDegrees` and `barrel`; two contacts down at once then keep separate capture |
| `Cancel` ends the gesture | `Cancel` (or `Leave`) with a contact's id ends that contact only; `Cancel` naming no contact ends the mouse's and the first contact's gesture, and a second contact's goes on |
| a control tests `host.GetPointerDevice()` | unchanged, or `host.GetPointerDetails()` for the rest |

While the application's pen is in range, a touch contact is a resting hand: `DispatchPointer` returns false for it.
A pen's barrel button at the press makes that press the secondary button, kept to its release. The embedded host has no
long press: a touch held still and lifted is an ordinary click.

Behavior change in native hosting (no code change needed): a window host now handles `WM_POINTER*` for touch and pen
in its client area, so Windows no longer promotes those contacts to mouse messages for that window. An application whose
window procedure watched the promoted `WM_LBUTTONDOWN` of a touch after `HandleMessage` left it unhandled no longer
sees it; read `WM_POINTER*` in your window procedure before you forward it. Windows' press-and-hold right click is replaced by the host's own
long press: a touch that stays within 8 DIP and lifts at least 800 ms after its press clicks the secondary button when it
lifts (nothing happens while it is held), except on a control whose press is a held gesture (a `Slider`, a `Splitter`,
a scrollbar thumb), where the lift is an ordinary release; a pen's long press is no right click; the mouse, the touchpad, menu popups and non-client pointer messages are unchanged.
`ControlHost` gains data members, so rebuild every module against the same headers and library.

### Scrolling motion

Behaviour change (no code change needed; see [scrolling](controls.md#scrolling)). A whole wheel notch in a
`ScrollPanel`, `Grid`, `Tree` or `RichTextEditor` now animates on a spring (`spring.spatial`): the offset moves over
the next frames, the scroller's `Tick` returns true while it moves, and notches turned in a row add up exactly. A
fraction of a notch (a precision touchpad) still moves at once. Code and tests that read an offset right after a wheel
event (`ScrollPanel::GetScrollOffset`, its callback, `GridVisibleWorkMetrics`) see the old value: advance the host's
animation clock until the scroller rests, or turn on reduced motion, where every scroll stays immediate. `Grid` now
scrolls by pixel (keys still bring the focused row fully into view and land on a row), and `ComboBox` lists scroll the
user's wheel lines of items per notch. A touch contact, or a pen without its barrel button, now pans `ScrollPanel`,
`Grid` and `Tree` once it moves 8 DIP and flings at the release, taking the gesture from the child it pressed (that
child gets no click) unless the child keeps its drag; `Grid` and `Tree` press a touch row at its release. `Grid` and
`Tree` paint 16 DIP edge fades over scrolled content (`ThemePalette::scrollEdgeFadeDip`; 0 turns them off).

A class that derives from `ScrollPanel` and overrides `Tick` must call its base class's `Tick` (`ScrollPanel::Tick` or
`Panel::Tick`): the wheel spring, the fling and the bounce advance there, and without that call they never move the
content.

### Paint scale inside translated controls

Behaviour change for an application's own paint code. A render transform that is a pure translation now moves its
subtree by whole device pixels vertically, and at 125, 150 and 175% such a subtree, also at rest under a static
translation, is painted with the device context at 96 DPI and the display scale in its world transform, so text keeps
its pixel row. A control whose paint code reads the scale from the device context (`GetDpi` of the context) gets 96
there: a bitmap it sizes from it is too small and blurs, and a line it snaps to "device pixels" from it lands between
pixels. Code that reads the scale out of the world transform, or replaces the world transform instead of drawing into
the one it finds, is wrong there too. What to do: draw in DIPs into the world you find and take the scale from
`ControlHost::GetPaintScale()`, the surface's device pixels per DIP (exact also at an embedded view's fractional DPI,
which `GetDpi()` rounds to a whole number); `GetDpi`, `DipsToPixels` and `PixelsToDip` are unchanged. A `Grid` icon
delegate (`GetGridIconBitmap`) still gets a context at the surface's DPI. Where nothing translates a control, and at
100% and 200%, nothing changes. See [render effects](../Specs/UI/UI_ControlsAndLayout.md#render-effects).

Inside such a subtree a scaled control is antialiased differently than before, its text above all (measured at a scale
of 1.5: up to 1,490 pixels by up to 169 levels a channel, no shape moved by a pixel); a rotated one is drawn as before.
Under a translation of whole DIPs the pixels are the same as before (colour emoji can differ by a few levels);
elsewhere text is drawn on its row and so differs. A pixel comparison of such a screen needs a new baseline.

The same now applies inside a `ScrollPanel`: its content is drawn under its offset rounded to whole device pixels, and at
125, 150 and 175% every control in a `ScrollPanel` scrolled away from 0 is painted at device scale, also at rest after a
wheel notch. The three cases above go wrong there: for example a control that sizes a checker bitmap from the context's
DPI draws it at 96 DPI and blurs it over its whole box (measured: about 7,000 to 13,700 pixels of an 80 x 56 DIP control).
A control that takes its scale from `GetPaintScale()` and draws into the world it finds draws the same pixels as before.
`GetScrollOffset()` and the scroll callback still report the offset you set; the content may be drawn up to half a device
pixel from it (at 100% too), and clicks, popups and UI Automation follow the drawn content. At offset 0 nothing changes.

### Hairlines and popup shadows

Behaviour change (no code change needed). Control outlines, separators and the other 1 DIP borders are now drawn on
whole device pixels, inside the pixel-snapped outline: one pixel at 100% and 125%, two at 150% and 175%. Every outline
sits half a pixel further in than before, a shape whose border has its fill's colour is 1 DIP smaller (the
`ProgressBar` track is 2 DIP, the `ComboBox` focus accent 3 DIP, the `Tree` reorder marker 2 DIP), and the `Grid`'s
scroll bar thumbs are one border width narrower or shorter (one device pixel up to 125%, two at 150% and 175%) so they
stay inside its outline. The shadow of a menu, a `ComboBox` list or a flyout drawn with an offset (inside a shifted
panel, a translated parent) now lies under its surface; before, it was shifted a second time and showed beside it, so
its pixels changed. Pixel baselines of controls change at every scale.

### Touch and pen as pointer input

Behaviour change for controls written for the mouse only (the native host part is in [pointer
identity](#pointer-identity-in-embedded-dispatch)). A touch or pen contact that presses while nothing else is pressed
reaches a control through the same mouse handlers as the mouse (a press, moves and a release with the primary button; a
pen's barrel button makes it the secondary button), with `ControlHost::GetPointerDetails()` naming it. A second contact
is delivered too, to the control under it, which it holds as its own capture: while it is handled,
`GetCapturedControl`, `CaptureMouse` and `ReleaseMouseCapture` act on that contact's capture, so a control may see a
press while another control holds the window's capture. A control serves one pointer at a time; another pointer's press
on it is consumed. A contact that Windows cancels (a palm) ends with `OnCaptureLost`, never a release or a click. On a
native window host a touch held still for 800 ms cancels its press (`OnCaptureLost`) and then clicks the secondary
button at its lift; an application's own control cannot opt out. A touch drag on a `Tree` pans and never reorders rows
any more (a pen reorders with its barrel button or its eraser). A touch press and release on a `Slider` never show its
hover look: the thumb goes between its rest and pressed sizes directly.

### Control motion

Behaviour change (no code change needed). The state changes of `Button`, `Toggle`, `Checkbox`, `RadioButton`, `Slider`,
`ProgressBar`, `ThroughputGraph`, `PageIndicator`, `TabControl`, `Splitter`, `NumericStepper`, `ColorSwatch` and
`ColorPicker` move on the design system's springs: hover, focus and press follow `spring.micro` (150 ms response)
instead of a fixed 140 ms, the disclosure chevron `spring.control` instead of 240 ms, and a press, which snapped, now
eases. A `TextField`'s hover and focus looks (its frame and focus accent bar), which snapped, move on `spring.micro`
too, and so do a `ComboBox` field's hover, open and focus looks. A control whose `Paint` your application calls itself (not through a `Panel` or the host's root) never animates:
every change of it lands at once. `Slider::SetValue` with the value the slider already has does nothing (it used to
stop a pending thumb animation), and no public call stops a running thumb motion.
`ThroughputGraph::SetTransitionDuration` has no effect. `Button::DebugGetHoverAnimationProgress`,
`DebugGetFocusAnimationProgress` and `DebugGetDisclosureAnimationProgress`, and
`Slider::DebugGetHoverAnimationProgress` and `DebugGetPressAnimationProgress`, return the progress the control's last
tick showed (the target at rest) and drive nothing. `EvaluateEasing` results change by at most 2e-4. A `Tree`'s expand
and collapse slide its rows as one block on `spring.spatial` (about 300 ms at 60 Hz instead of 320 ms),
`Tree::DebugGetExpansionRecords` always returns an empty span, and before each `GetVisibleItem` call every field of the
row record is back at its declared default: a model may set only the fields it uses, and must not rely on values from
an earlier row. A `MenuBar` item highlight fades in and out and its pressed tint eases under `spring.micro` (about 220 ms)
instead of changing at once; the highlighted item, its resting colours and the bar's callbacks are unchanged. The
host's tooltip fades in when it shows and out when it hides under `curve.fade` (140 ms) instead of appearing and
vanishing at once: `HasTooltip`, `GetTooltipText`, its delays and its inspection change at once as before, and the host
asks for a frame each while the picture moves (none under reduced motion, unless the theme selects the `Reduce` form,
which keeps the fade). A `TooltipLayer` you place in a control tree
does not fade.

### Tab reorder

Behaviour change for an application that sets `TabControl::SetOnTabReordered`. A dragged tab now changes the order
once, when it is dropped: while it is dragged the strip previews the new order, and the tabs, the pages and the
selection keep theirs. The callback runs once per drag, at the drop, with the index the tab had before the drag and
its index after it; before, it ran at every slot the tab passed, each time with the slot before and the slot after.
It does not run when the tab is dropped where it started, nor when the drag is cancelled: Escape, a lost capture, a
tab added, removed, hidden, shown, retitled or made closable, or the control disabled, hidden, resized or removed
from its host. A handler that added up the steps of one drag still ends with the right order; one that saved or sent
the order at every step now does it once. Near the edge of an overflowing strip a drag scrolls the strip.

### Page transitions

Behaviour change (no code change needed). A `PageHost` page change now shows the pages themselves: the outgoing page
fades out from a snapshot, the incoming page fades and slides in, and the control named by `SetPage`'s connected key
flies to its new place. A connected transition lasts until the flight lands (about 620 ms instead of 250 ms), and until
then a pointer inside the `PageHost` reaches nothing. At `SetPage` the outgoing page's input ends: its captures and
contacts are cancelled, a focus inside it is cleared, its scrollers stop. The library sets no new focus: set it into
the incoming page yourself. Snapshots take at most 16 MiB per `PageHost` (`EmbeddedStatistics::pageSnapshotBytes`); a
larger page is painted live instead. A hidden page of a `PageHost` is no longer drawn. A `SetPage` made while the
`PageHost` is not shown (itself or an ancestor hidden, its embedded view hidden or of no size, its window hidden, never
shown, minimised at the top level, below an ancestor window that is hidden, minimised or in a redraw block, or with its
own presentation or redraw off) lands inside the call: the page that leaves is destroyed before `SetPage` returns.
Before, that page lived until the next show, which then played the transition. A host with no window yet, and an
embedded view before its first `Prepare`, count as shown: a page replaced there leaves in a transition, which is held
until the frames come. See [page transitions](../Specs/UI/UI_ControlsAndLayout.md#page-transitions).

A page change is refused when code of yours takes the `PageHost` out of its window or view after `SetPage` has attached
the new page and before it has installed it, also when that code puts it back: the new page is detached and destroyed,
and the `PageHost` keeps the page it has, if one is left. That code is a page's or a child's detach, the destructor of a
page that was already leaving or was never painted, or a focus, capture, tooltip or invalidation callback. Before, some
of these changes ended with the new page installed, and `SetPage(nullptr)` removed the page. If your code moves the
`PageHost` there, call `SetPage` again afterwards; `GetPage()` tells which page is shown. A `PageHost` moved while the
new page is attached, with no page transition running, or in the destructor of the page shown at a change that lands at
once, still takes the new page with it, unless your code moves it again each time the page has followed: after four times
the page is left on no window or view, and a `PageHost` that is on one refuses it. Moved while the new page is attached
during a running transition, it refuses that page, as above.

A `PropagateHost` override of yours may be called with the host its control is on already, or with `nullptr` for a
control that is on none. Pass the call to the base each time. An override that keeps the control from its panel's host in
`AddChild` is called up to four times more there. If it has put the control on another host, the control no longer stays
on that one: it ends on no host.

### Overlay materials

Behaviour change (no code change needed; see [popup backdrops](controls.md#popup-backdrops)). DxUi reads no screen
pixels any more. A context menu or `MenuBar` popup window takes DWM's transient backdrop for every overlay material,
with small rounded corners and DWM's border and shadow; a menu for which DWM refuses part of this draws the `Solid`
material. A blurred `ComboBox` list blurs the view behind it in every paint, so content that changes behind it shows
through. `CaptureTransientSurfaceBackdrop` still compiles but captures nothing (it returns a backdrop without a
capture), so a transient surface no longer shows anything from outside the view, such as the desktop; a
`TransientSurfaceBackdrop` without a capture, which drew no backdrop, now blurs the view behind the surface. An
application that fills the capture fields itself keeps its picture. Pixel baselines of blurred popups change.

### High-contrast marks

Behaviour change (nothing is needed in code). With a high-contrast theme whose selection colour does not reach 4.5 to 1
against the window background, these marks take the accent (the text colour when the accent does not read either)
instead: the Hyperlink button text, the ProgressBar fill, the Slider touch halo, the `Grid` busy glyphs, the icon of an
unselected `List`, `Grid` or `Tree` row and `ThemePalette::focusStroke` (focused field border, caret, current row
rectangle). Other themes, and high-contrast themes whose selection colour reads, do not change.

### Marks of a Debug build

A Debug build of DxUi now draws a magenta outline and a line of text over a control that paints outside its bounds
because its layout gave it too little room, and writes one message for the control's bounds to the debugger's output
and to `DxUi::Diagnostics::sink`. Nothing changes in a Release build. If a mark appears, correct the layout: the
message says which control and gives a size, and [the guide](layout.md#a-control-smaller-than-what-it-draws) says how
to read it. A test harness that compares pictures of a Debug build either corrects the layout or sets
`DxUi::Diagnostics::paintBoundsMark = false` (`<DxUi/Diagnostics.h>`) at its start, in each executable or DLL that
links DxUi (each has its own switch); a sink that fails a test on any warning meets the new message too. `ControlHost`
has two more data members in a Debug build only: build the library and the application in the same configuration, as
before.

### Public structures that grew

Not a compile break: these public structures gained fields at their end, so positional initialisation of the fields
before them keeps its meaning and the new fields take their defaults. `ThemePalette` gains `scrollEdgeFadeDip` (16): a
palette you build yourself now paints edge fades in `Grid` and `Tree`; set it to 0 to keep the old look. It also gains
`reducedMotionForm` (`MotionMode::Remove`, every change lands at once under reduced motion, as before), and
`MotionPolicy` gains `reducedForm`, the same choice.
`GridVisibleWorkMetrics` gains `verticalScrollOffsetDip` and `visiblePendingCellCount`; `GridDebugRowVisualState` and
`GridDebugCellVisualState` gain `pending`, `failed`, `placeholderFillArgb` and `placeholderOutlineArgb`;
`EmbeddedStatistics` gains `pageSnapshotBytes`; `PageHostDebugState` gains the connected cross-fade, the pages'
velocities, `outgoingFromSnapshot` and `snapshotBytes`. Check code that compares or copies these structures as bytes,
or passes them between modules built against different headers: their sizes changed, so rebuild every module.

An override of `Control::PrepareContent` that calls a library control's `PrepareContent` must return that call's
success code unchanged: with a borrowed scheduler the library may return a private success code there, which the host
treats as `S_FALSE` when no scheduler is lent.

### Additive surface

No code change is needed for any of these:

- Render effects (`DXUI_HAS_RENDER_EFFECTS`): `Control::SetRenderTransform`, `SetOpacity`, `SetClip` (a rectangle or a
  rounded rectangle), `ClearClip` and their getters, each at once or animated under a `PropertyMotion` token. See
  [transform, opacity and clip](controls.md#transform-opacity-and-clip).
- Reduced motion that keeps fades (`DXUI_HAS_MOTION_MODES`): `ThemePalette::reducedMotionForm`, `MotionMode`,
  `MotionClass`, `MotionPolicy::Mode` and `MotionPolicy::Allows`. Set the field to `MotionMode::Reduce` to keep color
  and opacity fades while `reducedMotion` is on. See [the rule](../Specs/UI/UI_ThemeAndTypography.md#reduced-motion).
- `ControlHost::GetPaintScale()`, see [above](#paint-scale-inside-translated-controls).
- `SetLayoutTransitionEnabled` and `IsLayoutTransitionEnabled` on `StackPanel`, `FlexPanel`, `FormPanel` and `Grid` (off by
  default): glide the children a layout moved, and a `Grid`'s rows in view after `NotifyDataChanged`.
- Asynchronous `Grid` rows (`DXUI_HAS_ASYNC_MODELS`): `ModelRowState`, `ModelRowRun`, `IGridRowAvailability`,
  `Grid::NotifyRowStatesChanged`, `GetRowRequestGeneration`, `SetPendingStateText` and `SetFailedStateText`. A model
  that does not derive from `IGridRowAvailability` is read as before. See [Grid rows that load
  later](controls.md#grid-rows-that-load-later).
- Asynchronous `Tree` rows (`DXUI_HAS_ASYNC_TREE_ROWS`): `ITreeRowAvailability`, `Tree::NotifyRowStatesChanged`,
  `GetRowRequestGeneration`, `SetPendingStateText` and `SetFailedStateText`. A model that does not derive from
  `ITreeRowAvailability` is read as before. See [Tree rows that load later](controls.md#tree-rows-that-load-later).
- `PointerDetails::timeUs`, each pointer sample's time for a fling's speed; left at 0, the host stamps the event.
- `EmbeddedStatistics::pageSnapshotBytes` (`DXUI_HAS_PAGE_SNAPSHOT_STATISTICS`).
- `EncodeDiagramSvg` and `EncodeDiagramPng` take an optional last argument `background`
  (`DXUI_HAS_DIAGRAM_EXPORT_BACKGROUND`). Without it exports stay transparent. An export of a dark-theme diagram that
  readers open on a light page should pass its page color.
- Native Mermaid flowcharts, and wide state diagrams, can be arranged differently: fewer crossings, a narrower
  drawing, centered wrapped labels and slightly larger arrowheads. If your application compares pictures of
  such diagrams, record them again.
- `ThemePalette::scrollEdgeFadeDip` and `GridVisibleWorkMetrics::verticalScrollOffsetDip` and
  `visiblePendingCellCount`, see [above](#public-structures-that-grew).
- `ScrollPanel` overrides `ResolveCursorKind` (a `TextField`, `Splitter` or `Grid` column edge inside it shows its own
  cursor) and `Tick`; `Grid` and `Tree` override `OnMouseMiddleDown` (a middle press stops a moving list, then is not
  handled), and `Tree` and `TabControl` override `OnHidden`.
- `Tree::NotifyDataChanged` after rows were inserted or removed above the viewport keeps the rows in view where they
  were. At a reorder drop whose move is published inside `OnTreeReorder`, the view does not follow a dragged row that
  was its first row: the scroll position stays.
- Diagnostics builds: `ControlHost::DebugSetPointerDetails`, `Grid::DebugGetVerticalScrollOffsetDip`,
  `DebugSetVerticalScrollOffset`, `DebugGetHoveredRow`, `DebugGetPaintBookkeeping`, `DebugGetPlaceholderRowRects`,
  `DebugHoldsCellData`, `DebugCellDataCapacity`, `Tree::DebugGetVerticalScrollOffsetDip`,
  `DebugSetVerticalScrollOffset` and `DebugGetReorderDrop`.

## API 5

**API 5:** the recorded x64 library scope is qualified at `f6791b5070efd1fa8dc86601bc9422ae9a321d2e`;
see the [evidence](../Measurements/FailurePolicy_2026-11-06/README.md). Native ARM64 execution, formal
performance-policy qualification and each consumer product's integration remain separate. The exact lock below
identifies the tested library; applying it does not implement an application's host or adapter migration.
The application owns `Failure::ProcessHooks`, its reporter, crash storage and termination policy. Install it on the
application owner thread before constructing controls or entering DxUi. Pass its versioned POD `HostServices` to
each independently linked module and register there outside `DllMain`, before that module creates objects or starts
workers. Stop new work, join workers, destroy controls, detach every module, and uninstall the host on its installing
thread. [The example host](../Samples/Shared/FailureHost.h) illustrates ownership; consumers must qualify their own
original-context dump handling, module boundaries and native configurations. The
[implementation record](../Specs/Plans/Done/FailurePolicy_2026-11-02.md) records the scope and remaining limits.

Direct stack, `new` and `std::make_unique` control construction requires an enclosing host-owned `Failure::Scope`.
`Separator()` is again declared `noexcept`; this does not make member construction fallible or permit unexpected
exceptions to continue. `CreateControl` uses genuinely checked outer heap storage: check its HRESULT and retain the
existing output on failure. Nested C++/STL construction failure takes the fatal host route. Use the new checked
setters and query results for invalid input, preserve checked native HRESULTs, and handle `MarkdownParser::Advance`
returning `Failed` without replacing its prior publication. Audit custom allocations and placement construction.
Rebuild every EXE and DLL with the exact matching headers, archive, compiler, platform, configuration and CRT; API 5
changes both source contracts and object layout. Changing a lock alone neither ports nor qualifies an application.

SDK ZIP users keep the matching `DxUi.pdb` beside `DxUi.lib` when linking, and retain the resulting application/DLL
PDBs for dump analysis. The SDK manifest binds both producer files; copying the library alone can lose library
debug information. A source-pin build produces its matching compiler PDB in its isolated output automatically.

For ASan diagnostic applications, configure the existing `ASAN_SAVE_DUMPS` facility to an application-owned
location before startup and verify the actual written path; use a short name/path supported by the runtime.
MSVC's sanitizer can abort an allocation before the C++ new-handler; its saved dump is
sanitizer-owned evidence. Preserve Visual Studio's sanitizer callback rather than installing a competing one.
Ordinary Debug/Release and escaping C++ exceptions retain the failure-host contract described here.

Use failure host **protocol 2** consistently in every EXE and DLL. It adds native-call
entry/exit handling so Windows can handle its own internal exceptions while reentrant
DxUi callbacks remain protected. Prefer the provided `ProcessHooks` table; a custom
table must implement and qualify the complete protocol. Keep the reporter and module
registration alive until outstanding UI Automation peers, retained snapshots and
queued notifications are released. `Uninstall`/`Detach` returns `BUSY` while these
objects still pin the host; closing a view alone does not prove their completion.
Public input and callback-dispatch methods enter their own failure scopes even
when called directly. Keep your own construction and argument preparation scoped
where they can allocate; a callee's scope starts after its arguments are evaluated.

Keep application scopes around direct work and construction, and outside the native message pump and COM
initialization/cleanup. At final process shutdown, retire views/clients and invoke `UiaDisconnectAllProviders`
while COM and the reporter are still alive; a component DLL must not perform that process-wide operation.
Keep each STA that registered an asynchronous accessibility interface COM-initialized and pumping until its
GIT registrations have been revoked; disconnecting a view alone does not establish that an in-flight delivery
has finished. There is no per-view drain notification, so retain the registering STA through the process-owned
UIA and failure-host drain unless the application independently establishes completion.
The example's explicit `Host::UninstallWhenIdle` then retries `BUSY` with owner-message dispatch and a five-second
cooperative deadline. Stop new work first: a blocked application window procedure cannot be interrupted by that
deadline. Timeout remains a failed shutdown. Retired UIA providers keep readable immutable runtime IDs and null
windowless/non-root HWND-host answers so native cleanup can complete; their state, navigation and actions stay unavailable.
Asynchronous UIA delivery now owns a shared registration lease until its proxy is released. Closing a view
retires its cache and baselines, and a late query cannot recreate the old canonical root. Keep the failure host
installed until those leases and retained providers finish; do not discard `BUSY` or force an unowned COM release.

For editor configuration, handle `TrySetDefaultContextMenuLabels`, `TrySetMarkdownAnalysisProfile`,
`TrySetMarkdownAnalysisExtensions`, `TrySetMarkdownRenderingEnabled` and `TrySetOnCodeCopyRequested` results.
`TrySetDecorations` returns an HRESULT: invalid ranges use `E_INVALIDARG`, capacity uses `E_BOUNDS`,
and a stale source uses `HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH)`; native query errors are returned unchanged.
Use checked document and syntax queries such as `TrySlice` and `TryLexemeValue` for externally supplied ranges.
Handle checked native preparation HRESULTs in the application, including device loss and allocation refusal;
do not rely on catching a C++ exception as the native error channel. Legacy convenience entrypoints that cannot
report invalid input use the host contract-failure route.

Keep scheduling optional editor visuals after content becomes ready. `preparationPending` reports content
prerequisites; individual syntax, code-ink or source-guide diagnostics can still be pending. Embedded hosts
continue on `NeedsPreparation()` and the existing owner-turn request while composing the current coherent
surface. Custom hosts must preserve that continuation without polling. Tokenizers now run only for visible
code blocks plus overscan, at most once per turn; do not use those callbacks for document-wide side effects.
Returned token refusal uses ordinary ink; an unexpected tokenizer exception is fatal through the host.

Audit application callbacks, model/delegate methods and custom controls as part of the port. An unexpected C++
exception escaping a callback invoked by DxUi is fatal through the host, including after an editor change was
committed. Return expected refusal through that callback's documented status or value; do not depend on an
exception being caught and execution continuing. This also applies across Win32, COM and module boundaries.

### Port checked operations

Use the checked form whenever data, ranges, identities or configuration can come from the application or a user.
Legacy convenience forms that cannot report a refusal take the fatal contract path on invalid input. The table
is a migration map, not a substitute for each declaration's bounds and ownership contract.

| Earlier operation | API 5 checked operation and result |
| --- | --- |
| Editor `SetText`, `SetSelection`, `SetDocumentFilePath`, `SetViewMode`, `SetAppearance`, `SetZoom`, search/highlight, labels and Markdown configuration | Corresponding `TrySet...` returns `RichText::SourceResult`; `TrySetDecorations` returns `HRESULT`. Check the declaration for its exact parameters. |
| `Document::Reset`, `SetSelection`, `Replace`, `ReplaceWholeText`, `ReplaceTransient`, `ReplaceSelection` | Corresponding `Try...` returns `SourceResult`; replacements also write `changed`, distinguishing a successful no-op from a changed document. |
| `DecodeUtf8`, `EncodeUtf8`, snapshot/syntax slices and lexeme queries | Use `TryDecodeUtf8`, `TryEncodeUtf8`, `TrySlice` and `TryLexeme...`, with their checked output parameters. |
| Projection, source/display mapping and source search | Use `TryProject`, `TryPrepare`, checked `TryToSource`/`TryToDisplay` and range mapping, or `TryFindInSource`; inspect `SourceResult`. |
| Markdown command planning or application and source edits | Use `TryBuildMarkdownCommand`/`TryBuildMarkdownDeletion`, `TryApplyMarkdownCommand` and `TryApplySourceEdits`. Check `SourceResult` and the returned plan or `changed`; a successful inapplicable plan is not a failure. |
| Semantic construction and export | Use `SemanticBuilder::TrySetSoftBreakPolicy`/`TryBegin`, `TryExportSemanticDocument`/`TryExportMarkdownSyntax`, and checked word/heading helpers. |
| Prepared text/document layout and queries | Use `TryPrepare`, `TryHitTest`, `TryCaret`, `TryRange`, `TryDraw` and other matching `Try...` mapping/navigation queries; inspect the exact `HRESULT`. |

`SourceResult` distinguishes success from invalid source, capacity, invalid range, stale identity and invalid
argument. Checked refusals preserve the documented output or transaction state; replacement `changed` is false
on refusal. Do not read an output as a new result until its status succeeds. Unexpected C++ allocation failures
remain fatal rather than becoming a `SourceResult`; a returned native allocation or device HRESULT remains an
explicit error channel.

For incremental work, inspect `MarkdownParser::Advance` and `SemanticBuilder::Advance` for
`MarkdownPreparationStatus::Failed` and their `MarkdownAdvance::result`; do not treat it as `Pending`.
An advance capacity failure discards staged work and preserves the last publication. Admission refusal preserves
existing pending/published work; the semantic builder's zero-budget rejection also preserves staging.
`PreparedDocumentLayout::BeginPreparation` can return `LayoutPreparationStatus::Failed` and exposes `Result()`;
`AdvancePreparation` can return `Failed` with its exact `LayoutAdvance::result`, discarding staging while retaining
the published layout. Handle the returned status and native HRESULT before deciding whether to retry or fall back;
do not spin on a permanent failure.

**Historical failure-policy review, 2 November 2026:** the [target allocation/exception policy](../Specs/Core/Core_FailureHandling.md)
requires checked nonthrowing refusal or host fatal diagnostics with useful originating context and dump. Published
source `5fc4d4c383bfa4891ee57a138924107bbbf11a2e` still uses exception recovery and is not qualified against that
new requirement. Consult the [implementation record](../Specs/Plans/Done/FailurePolicy_2026-11-02.md); this guide's
description of current constructor/API behavior is not an endorsement of exception propagation as normal error handling.

The historical API 4 changes below come from the **2 November 2026 delivery**, merged in
[PR #159](https://github.com/RedSalamanders/DxUi/pull/159), and the application work needed to adopt it.
Its original runtime delivery commit is:

```text
6df17007875ae731a3808b475b10bd056328bbdf
```

The SHA above is the historical API 4 implementation/evidence cohort, not an API 5 pin. The tested API 5 library
commit is `f6791b5070efd1fa8dc86601bc9422ae9a321d2e` for the recorded x64 scope. Select a reviewed exact commit,
record its complete SHA in the consumer lock, review intervening changes and qualify the consumer's own targets.

The historical delivery declared **API revision 4** and one static target, **DxUi**. C++ object layouts have changed:
rebuild every module that uses DxUi with matching headers, archive, compiler, configuration and CRT.
An unchanged API revision does not establish binary compatibility.

`Debug*` declarations and explicitly named `ForDebug` helpers are diagnostic hooks, outside the stable
production API contract. They remain available at an exact pin for owned harnesses and diagnostics using
matching headers and library. Recheck that usage when updating a pin; ordinary product behavior must not
depend on it. This boundary does not remove existing declarations or change their build configuration.

## Choose the right migration

| Current consumer | Work to do |
| --- | --- |
| Already on API 5 | Supply an embedded clock and port the animation request where used. Forward `WM_SETTINGCHANGE` to `RefreshUserSettings` where required. Port Markdown and semantic consumers to the sequence and lifetime contracts, verify native presentation, then rebuild and qualify at an exact API 6 pin. |
| Already on API 4 | Implement the API 5 host, checked-result and rebuild obligations above. RedSalamanders applications carry those changes into the API 6 port and qualify the combined change at a reviewed exact API 6 pin. Consumers that ship an intermediate API 5 version must qualify that pin separately. |
| Still on API 3 | Also port the historical revision-4 Grid/Tree focus and selection, child/tab transfer and menu contracts below. Update the consumer's expected-revision guard together with its adapters and lock. |
| API 2 or older | First apply the earlier interface/script renames in the [compatibility contract](../Specs/Build/Build_ToolchainAndConsumption.md#compatibility-and-the-consumer-interface), then the revision-4 and API 5 migrations. |

Read the actual `Dependencies/DxUi.lock.json` in the application branch being upgraded. Historical pins in plans
or another application's successful build do not identify or qualify this application's starting point.

## Upgrade in the consumer repository

1. Create a consumer change and retain its preceding lock and adapter commit for rollback. Record the target
   platform/configuration and selected toolchain. Prerequisites and the supported MSBuild imports are in
   [getting started](getting-started.md#consume-the-library) and the
   [consumption contract](../Specs/Build/Build_ToolchainAndConsumption.md).
2. Use the consumer's existing update workflow, or edit its exact lock in that reviewed change. Preserve any
   additional consumer-owned fields. An API 6 lock uses this shape. Replace the placeholder with the qualified
   40-character commit before restoring.

   ```json
   {
     "repository": "https://github.com/RedSalamanders/DxUi",
     "commit": "<qualified API 6 commit>",
     "apiRevision": 6,
     "targets": ["DxUi"]
   }
   ```

   The earlier tested API 5 library lock was:

   ```json
   {
     "repository": "https://github.com/RedSalamanders/DxUi",
     "commit": "f6791b5070efd1fa8dc86601bc9422ae9a321d2e",
     "apiRevision": 5,
     "targets": ["DxUi"]
   }
   ```

   Port the adapters and update the consumer's expected-revision guard in the same change as the lock.
   The restore validates the full producer commit and the declared API revision.
3. Run the consumer's restore entrypoint for each target architecture. It resolves a clean, isolated source
   checkout and fingerprinted outputs; it must leave any developer sibling checkout alone. Its resolved
   `DxUiRoot`, lock and output root must agree. The public
   [pin validator](../Tools/validate_consumer.ps1) checks the canonical repository, exact clean checkout,
   API revision and single target. A pin validation pass does not build or test the application.
4. Restore dependencies using the same selected toolchain and output identity that the build will use. Keep
   MSVC 14.52.x/v145 and the exact selected version consistent across all LTCG objects. Use `/MDd` for Debug and
   `/MD` for Release, with matching architecture/configuration and ASan annotation policy. Existing
   [Consumer props/targets](../Build/DxUi.Consumer.targets) forward the producer settings. Retain one
   `src/DxUi.vcxproj` reference; newly owned parser/rendering sources are built by DxUi, without adding them
   individually to application projects.
5. Rebuild the complete application dependency closure, including EXEs, DLLs, adapters and custom controls that
   include DxUi headers. Use the consumer's supported clean/rebuild operation and the newly fingerprinted output
   root. A new `DxUi.lib` linked with old consumer objects is not a valid migration. Keep the build's zero-warning,
   zero-error result and source/dependency/toolchain identity.
6. Run the consumer checks below, record outcomes and remaining gates, then publish/merge the consumer change
   through its own workflow. A library delivery does not change an application lock or complete product adoption.

### Existing consumer entrypoints

The application owns these commands and their help. Check its current checkout before running them; these are
entrypoint examples, not a guarantee that every consumer branch has already been ported to API 4.

| Consumer | Update and restore workflow |
| --- | --- |
| RedSalamander | `Get-Help .\Tools\Update-DxUi.ps1 -Full`; preview with `.\Tools\Update-DxUi.ps1 -WhatIf`. Normal execution selects the current successfully validated main and then runs the product Full gate. Restore uses `.\Tools\Restore-DxUi.ps1 -Platform x64 -Configuration Debug`. |
| RedXe | `Get-Help .\Update-DxUi.ps1 -Full`; preview with `.\Update-DxUi.ps1 -WhatIf`. Normal execution selects the current successfully validated main and then runs `test.ps1 -Full`. Restore uses `.\restore-dxui.ps1 -Platform x64`. |
| RedPrism / RedTilde | Adopt the exact lock through the application's reviewed pin/adapter change, then use `.\restore-dxui.ps1 -Platform x64`; repeat for ARM64 when required. An old revision guard is part of the application port. |

The automatic updaters select **current main**, not an arbitrary historical commit, and can refuse while their
required CI result is pending. Verify the selected lock still names the candidate you intended to adopt.
`-UpdateOnly` skips product validation; it does not establish that the product passes. RedXe's
`-AllowApiRevisionChange` records another API revision for a deliberate port; it does not implement the adapter
or restore-guard changes. A successful coordinator/PR check also does not replace the separate
[main native qualification](../Specs/Build/Build_UnifiedCI.md).

## What changed in this delivery

This comparison is against pre-delivery main `4423074dee2410acb28e62b41072e6c561a79eb8`. A consumer pinned further
back must review the intervening changes too. See the [source-bound delivery report](../Measurements/WipDelivery_2026-11-02/README.md)
for implementation dispositions and executed evidence.

| Area | Change and application action |
| --- | --- |
| C++ compatibility | Public retained/host/document/clipboard types gained state. Recompile the full closure. Review aggregate initialization and exhaustive enum switches against the new headers; avoid positional field assumptions or persisted enum ordinals. |
| Rich editor appearance | `RichTextEditorAppearance` inserts fields before `maximumTextWidthDip`, including source presentation and the default-off `directSourceInkPreview`. Replace positional initialization with member assignment or designated members; keep the application's intended defaults. |
| Custom code | The historical API 4 delivery removed `Separator()`'s `noexcept`; API 5 restores it under the fatal host contract above. Review construction traits and ensure direct construction is scoped. New `PointerAction`, `WindowHostCursorKind`, Markdown diagnostic and semantic entries need appropriate handling in application switches. |
| Embedded rendering | `Prepare` can change PS shader-resource slot 0 and output-merger targets. Rebind application graphics state after preparation. Handle failed preparation without a tight retry loop; a superseded-frame `E_ABORT` requests another owner turn. See [hosting](hosting.md#embedded-view). |
| Native visibility | Optional `ControlHost::SetNativePresentationVisible(false)` suppresses native drawing and animation for application-known occlusion. Restore `true` when presentation is needed. It defaults to visible, requires the attached owner thread, and does not discover covering windows. Embedded hosting continues to use `SetVisible`. |
| Exact source and metadata | Counted RichText source preserves BOM, embedded NUL and mixed CR/LF/CRLF. Keep length/revision-aware mirrors and UTF-16 offsets. RichMarkdown closed front matter now has bounded YAML/TOML validation; handle syntax, duplicate-key, alias and capacity diagnostics separately. Application schemas and structured property editing remain application-owned. |
| File and clipboard transport | Optional STA OLE adapters support guarded drop-at-caret and source moves. Additive clipboard extensions cover structured file/HTML/bitmap and rendered-copy routes. Existing plain-text adapters need not implement those interfaces. See the integration notes below. |
| Rich presentation and images | Expanded bounded math/Mermaid, metadata, footnotes, tables, source-region editing, image and export mechanisms remain explicit profiles/opt-ins. Image authorization, workers, completion delivery and any network transport remain application-owned. Unsupported notation retains source fallback. See [current capabilities](rich-text.md#current-capabilities). |
| Input, accessibility and recovery | Lifetime/re-entry, prepared geometry, focus, image cancellation and resource failure handling were repaired and tested in library fixtures. Recheck the application's actual keyboard, pointer, TSF/UIA, teardown and device-recovery paths; physical AT/IME/touch acceptance is separate. |
| Build and distribution | Strict diagnostic acceptance requires complete successful zero-warning/error evidence. The production SDK is a separate compiler/CRT/source-bound artifact with an extracted-consumer smoke; a source-pin migration does not select an old SDK archive. Carry the updated [third-party notices](../THIRD-PARTY-NOTICES.md) through the application's packaging workflow. |

For example, preserve the appearance defaults and name only the application override:

```cpp
DxUi::RichTextEditorAppearance appearance{};
appearance.maximumTextWidthDip = 960.0f;
```

### Optional host features

For native visibility, check the returned `HRESULT`; `S_FALSE` means the value was unchanged, while unattached/
embedded and wrong-thread calls fail. Resume explicitly after a false signal. It preserves logical input/tree/
accessibility state and does not activate the window. The
[native host contract](../Specs/Rendering/Rendering_Win32Host.md) defines the exact behavior.

For OLE drop, use [`DxUi/FileDrop.h`](../include/DxUi/FileDrop.h) and the
[compiled application example](../Samples/EmbeddedControls/Main.cpp). Initialize OLE on the receiving UI thread
(for example, `OleInitialize` with `OleUninitialize` owned by `wil::scope_exit`, as in the sample); COM STA initialization alone is insufficient for
`RegisterDragDrop`. The application owns the HWND/router and OLE registration, retains a receiver, attaches the revocable adapter, and maps screen
coordinates to the target view's local DIPs. Route preview/commit through the native or embedded host after
coherent preparation. Revalidate the target and `RichFileDropGuard` after external `IDataObject` calls; a receiver
reports success only after one source transaction commits. Revoke registration before HWND/adapter destruction;
`Detach` makes retained target references inert. Source MOVE uses the captured source move/revision checks,
rather than deleting text just because another target advertised a move. Dropping a reference does not copy an
asset or start an image worker. The bounded drop profile is 16 files and a 256-KiB medium.

For rich clipboard transport, optional interfaces in
[`TextInputServices.h`](../include/DxUi/TextInputServices.h) extend discovery without replacing the existing
clipboard vtables. Review the concrete application adapter if HTML/bitmap/file paste, semantic cut or rendered
copy is wanted. Keep ordinary source copy and original EOL spelling intact. Image display still requires the
application's request/worker/completion service. Remote/data/SVG admission and direct source-ink rendering are
independent opt-ins; pinning this delivery alone does not enable them.

## Additional changes for API 3 consumers

These are the earlier revision-4 contract changes, not a new API bump in this delivery:

- Check the result of `Panel::AddChild` / `TabControl::AddTab` before dereferencing: callback-driven retirement can
  make insertion return null.
- Check `TakeChild` / `TakeTab` before transferring ownership. `Panel::TakeChild` leaves an empty slot;
  `TabControl::TakeChild` / `TakeTab` remove a tab. A focus/capture callback may prevent extraction. Passing an
  empty result to `SetRoot` or `PageHost::SetPage` must not accidentally destroy the still-owning tree.
- Treat Tree/Grid focus separately from selection membership. Wire `OnTreeFocusedItemChanged` and
  `OnGridFocusedRowChanged` where the application needs focus notifications, and review quoted TSV extraction.
- A described menu's accessible name is its label/explicit name, with secondary text in HelpText. Remove any
  application accessible-name duplication of that secondary text.
- Initialize `ContextMenuSessionCallbacks` by member: `flowDirection` precedes `minRootWidthDip`.

Use the [full compatibility contract](../Specs/Build/Build_ToolchainAndConsumption.md#compatibility-and-the-consumer-interface)
and [revision-4 compile fixture](../Tools/ConsumerApi/ConsumerApi.Tests.Revision4.cpp) when porting models/delegates.
The fixture is library source-contract evidence; application behavior still needs product tests.

## Validate and roll back

Use the consumer's affected-testing explanation to identify the relevant product coverage. Cover x64 Debug,
Release and ASan as required by that product, and its ARM64 build/runtime obligations. Native ARM64 execution
requires an ARM64 host. Retain missing native-platform or physical-input results as **NOT RUN**, rather than
counting a cross-build or a library suite as a product pass.

Exercise the application paths it actually uses: keyboard/Tab/Enter/Escape and focus return; Grid/Tree selection;
exact source, paste/cut and undo/redo; drop/image transport if enabled; metadata diagnostics; DPI/resize;
hidden/show and device replacement; cancellation and closing while callbacks or image completions are pending.
Verify every selected profile's zero-warning build, matching source/artifact identity and actual product execution.
Use the existing harness/desktop lease for foreground assertions and deterministic synthetic data for captures.

Record the old/new full pins, API revision, adapter changes, selected toolchain/CRT/configurations, build/test
receipts, remaining gates and rollback in the **consumer's** reviewed change. Its normal Full/pre-push and release
requirements continue to apply. The [shared qualification ledger](../Specs/Plans/Done/ConsumerUiQualification_2026-10-11.md)
remains open for the separately owned platform, physical-input, adoption and performance obligations.

An earlier paired study remained unqualified because its controls were unstable. In that historical cohort, the
same-toolset library archive grew 24.42%, and the EmbeddedControls sample grew 77.54%; these are historical
library/sample observations, not an application size or speed prediction. The user accepted the safety overhead
observed in the current descriptive construction study: median changes of +10.355 ns for Separator, +2.4 ns for
Panel and +16.285 ns for RichTextEditor. The formal performance policy remains unqualified; see the
[evidence](../Measurements/FailurePolicy_2026-11-06/README.md) for scope and limitations. Measure the consumer's
relevant workloads and packaged output.

For rollback, restore the preceding consumer commit containing its lock **and** related adapter/toolchain changes,
run its normal exact-pin restore, and rebuild the full dependent closure against that pin. Retain the failed new-pin
receipts for diagnosis. Do not mix the old archive with new-pin headers or objects.
