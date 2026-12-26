# Unicode rich text

Start with [common Markdown editing tasks](rich-text-usage.md) for editor setup,
selection wrapping, view/document switching and image policy. This page is the
detailed syntax and API reference.

API 5 uses checked nonthrowing refusal or host fatal diagnostics for unexpected C++ exceptions, as described by
the [failure policy](../Specs/Core/Core_FailureHandling.md) and [upgrade guide](upgrade.md#port-checked-operations).
The [implementation record](../Specs/Plans/Done/FailurePolicy_2026-11-02.md) and
[evidence](../Measurements/FailurePolicy_2026-11-06/README.md) identify the qualified x64 library scope and its
remaining performance/platform limits. Historical source `5fc4d4c` used exception recovery and does not qualify
the current fatal-stack/dump contract.

Native diagrams draw directly on the document canvas or export surface. Arrow labels blend into that
surface when text contrast is sufficient. Otherwise
the editor adds a subtle light or dark backing for readability. Label backgrounds stay opaque to mask
crossing lines; labels within notes or filled groups retain that container's surface. This presentation
does not alter Mermaid source, diagram placement, selection or history.

## Clipboard format preference

When Unicode text and a bitmap are both offered, ordinary paste chooses text by default. File lists retain
their existing priority. If the application supplies a bitmap paste handler, it can select
`TextClipboardPreference::ImageFirst` on the native `ControlHost` or its embedded `TextInputServices`.
A declined image leaves source, selection and history unchanged. Empty Unicode without an explicit HTML
conversion is also a no-op; it never deletes the selection or silently falls back to an image.
The transport reads the selected formats during one ownership attempt and copies admitted bitmap bytes
before calling the application. Asset persistence remains application-owned.

## Selection-to-block insertion

Use `RichTextEditor::WrapSelectionInMarkdownBlock` for an Insert action applied to selected text. Pass
`MarkdownBlockKind::BlockQuote`, or `MarkdownBlockKind::FencedCode` with an optional language such as `L"text"`.
The operation works in Rich and Source views without waiting for semantic geometry. It wraps the exact selected
source, including Unicode, original line endings and Markdown delimiters; code fences grow past embedded
backtick runs. Blank separators keep adjacent prose outside the new block. The body remains selected in the
same direction, with one text notification and one undo/redo transaction.

An empty selection returns false so the application can choose its insertion template. Read-only, disabled,
composition/preview, invalid language and capacity refusal leave source and history intact. A failed operation
on a nonempty selection must retain that selection. Code language is at most 255 valid UTF-16 units and cannot
contain NUL, line endings or backticks. Existing structural Markdown commands retain their semantics.

## Application document workspaces

Use `RichTextEditor::ExchangeDocumentState` with an application-owned `RichText::Document` to switch the
active document without clearing Undo/Redo. The exchange retains both exact immutable sources, oriented
selections and complete history branches. It creates no source edit or committed text callback; selection
publication follows the new binding, including when both documents have identical selection endpoints and
numeric revisions. The application retains each file's path, encoding, saved baseline and
recovery identity separately, and refreshes its derived views after a successful exchange.

Only call on the owner thread. Disabled/read-only input or a transient text-service preview in either
document refuses without changing either side. Native composition also refuses. Switching retires old
geometry, image requests and source-region presentation; an equal revision number in the incoming document
cannot reuse the outgoing document's syntax or native callbacks. The control keeps its appearance and
callbacks. This mechanism does not open, save or recover files and does not create a document limit in the SDK.

## Current capabilities

This table describes the available library mechanisms and their limits. Supported
means the stated bounded mechanism exists; Limited identifies a preview or a
partial language profile. Neither status supplies current-source build, runtime,
performance, physical-input or consumer acceptance. Those results retain their
own source identities in [the evidence archive](../Measurements/RichText/README.md).
`capabilities.json` owns the table; `validate-specs.ps1` rejects a changed, missing
or contradictory row. API revision is 6; pair headers with the exact library.
The source-bound x64 library qualification above does not establish the remaining
foreground, physical-input, consumer or formal performance gates.
The added control triple-click virtual has an ordinary-press default for existing
source consumers; rebuild control subclasses with their pinned headers and library.
The file-drop receiver's additive text-move hooks default to declining text;
receivers and the library must likewise be rebuilt from the same exact pin.

<!-- rich-text-capabilities:begin -->
| Feature | Status | Limits | Details |
| --- | --- | --- | --- |
| Source and history | Supported | 262,144 UTF-16 units, 128 undo items, exact counted source | [Details](#reusable-preparation-core) |
| Retained editor | Limited | Native and embedded preview; complete editor acceptance remains open | [Details](#retained-editor-preview-d2c) |
| Markdown analysis | Limited | Pinned CommonMark/GFM profiles and bounded RichMarkdown extensions | [Details](#owned-lossless-markdown-preparation) |
| Semantic rendering | Limited | Explicit opt-in; unsupported leaves preserve literal source | [Details](#semantic-rendering-preview-m4d) |
| Native HTML | Limited | Validated native subset; whole-leaf fallback; no browser or executable HTML | [Details](#semantic-rendering-preview-m4d) |
| Images | Limited | Caller-owned raster/SVG resources; bounded sizing/captions/frames; HTTP/data/SVG opt-ins default off | [Details](#retained-editor-preview-d2c) |
| File-reference paste | Supported | Ordered references; document-relative destinations; one undo transaction | [Details](#retained-editor-preview-d2c) |
| Clipboard format preference | Limited | Unicode-first default; explicit image-first; application-owned image assets | [Details](#clipboard-format-preference) |
| File-reference drop | Limited | App-owned STA adapter; 16 files; 256 KiB medium; guarded prepared caret | [Details](#retained-editor-preview-d2c) |
| Rendered export | Limited | Inert bounded semantic HTML and text; explicit clipboard; prepared page slices | [Details](#rendered-export-and-printing) |
| Metadata envelopes | Supported | Leading RichMarkdown YAML/TOML envelope; exact fences and source | [Details](#leading-metadata-envelopes) |
| Metadata validation | Limited | Single document; YAML 1.2.2 core schema and TOML 1.0.0; bounded capacity | [Details](#leading-metadata-envelopes) |
| Footnotes | Limited | RichMarkdown references, reordered bodies and source-exact backlinks | [Details](#footnote-rendering-and-navigation-m5b-preview) |
| In-place source editing | Supported | Scoped leaf or inline math; unchanged source ACPs and document history | [Details](#retained-editor-preview-d2c) |
| Decorations and search | Limited | 256 decorations; 4,096 mapped rectangles; source-revision retirement; opt-in source-backed UIA annotations in semantic presentation | [Details](#editor-presentation) |
| Link activation | Supported | Caller callback intent; no browser launch; local fragments use source navigation | [Details](#editor-presentation) |
| Source presentation | Limited | Optional wrapping; viewport guides with a stable five-digit gutter; cosmetic work never withholds current content; bounded zoom | [Details](#editor-presentation) |
| Code presentation | Limited | Optional visual token spans for visible blocks plus overscan; at most one callback per turn; Subtle frame and line labels; caller-owned copy transport | [Details](#editor-presentation) |
| Semantic accessibility | Limited | Source ranges, typed structure and actions; physical AT qualification separate | [Details](#semantic-accessibility-m4f) |
| Text services | Limited | Native and embedded TSF/IME and UIA adapters; physical IME qualification separate | [Details](#source-text-services-and-accessibility-d2d) |
| Native mathematics | Limited | Named DxUiMath1 subset; source-preserving per-object fallback | [Details](#native-in-document-mathematics-and-broader-diagrams) |
| Native Mermaid | Limited | Bounded flowchart, state, class, sequence, pie, ER, Gantt, mind map and Timeline profiles. Sequence supports actors, plain notes, bare autonumber and unheaded messages. Unsupported syntax remains source. | [Details](#native-in-document-mathematics-and-broader-diagrams) |
| Complete extension conformance | Not supported | Full-language parity is not established by bounded feature or corpus results | [Details](#current-capabilities) |
<!-- rich-text-capabilities:end -->

## Rendered export and printing

`ExportSemanticDocument` prepares owned Unicode text and an inert HTML
fragment from an immutable semantic publication, either for the entire display
or a half-open display range. Range endpoints must be valid UTF-16/CRLF
boundaries. `ExportMarkdownSyntax` synchronously builds the default semantic
projection from a published syntax tree; call it outside Paint. The output
retains selected structure and styles, escapes authored
markup, admits only HTTP, HTTPS, mailto and local-fragment links, and substitutes
readable alternatives for native objects. Images are text alternatives; the
fragment initiates no resource loading. Each output is bounded to 4 Mi UTF-16
units. The range is in display order, which can differ from source order for
footnotes; callers choose the display range deliberately. Heading IDs use the
semantic outline's collision-resolved slugs. A fragment whose heading is absent
from the selected export is emitted as inert text; unresolved wiki targets are
also inert. Rendered line breaks become HTML `<br>` elements outside literal
preformatted blocks.

`CopyExportToClipboard` is explicit and leaves ordinary source copy unchanged.
The system writer stages Unicode and UTF-8 CF_HTML before one nonblocking
clipboard ownership attempt. If the second format fails after Unicode has been
published, it reports failure while preserving the transferred Unicode format.
Legacy `TextClipboard` implementations receive the rendered Unicode text.
Embedded applications supply their own clipboard owner and adapter.

`RichTextEditor::DrawPreparedPage` paints a vertical content slice into a clip
using the current prepared layout and caller-supplied target-compatible brushes.
The caller owns the host device context's target, transform, BeginDraw/EndDraw,
page loop, print control and PDF or image destination. The destination width
must equal the prepared text viewport width; changed or unprepared geometry is
rejected instead of synchronously reflowed. The same D2D device generation is
required for prepared device resources. The call changes no source, history,
selection or scroll and does no C++ heap allocation. Focused parser, fake
clipboard and supplied-device raster probes passed before the heading-index
integration; integrated native, print-device and consumer qualification remain
pending.
The default page uses caller brushes for monochrome diagram and math ink;
optionally supply the page text, stroke and fill colors and enable
`preserveAuthorColors` to apply the prepared author palettes under the existing
contrast checks.

## Editor presentation

For a quieter Markdown document, set `markdownPresentation` to
`RichText::MarkdownPresentationStyle::Subtle` on the editor appearance or layout
options. H1/H2 gain subtle separators, tables fit their contents with horizontal
rules, standalone display equations/diagrams center, and quotes use a shaded
surface. `Default` retains the ordinary presentation. This setting does not
rewrite Markdown or affect Source-view styling, selection or undo history.
Quotes and ordinary callouts leave six DIP of inner space on each side, including nested lists and tables. Note, Information, Warning, and Stop panels use ten DIP per side, with a green palette for Information. Narrow
containers reduce the inset to keep a positive text width; selection and source hit testing follow the same layout.
Table columns measure both natural and minimum nonbreaking widths. A wrapping
column yields space to an unbreakable word before emergency character breaks
are needed; right-to-left cells use the same widths and source geometry.
Set `tableOverflow=true` to preserve the minimum widths beyond the viewport;
the retained horizontal extent then includes every column. The default retains
viewport-bounded wrapping. Column widths and scrolling never edit Markdown.
Exact library/header pairing is required when adopting the new public fields.

`RichTextEditor::SetAppearance` owns the editor's frame and text viewport. Keep
the default options for the existing input frame, or set `drawBorder=false` and
`blendWithWindowBackground=true` for a document surface. A positive
`maximumTextWidthDip` centers and bounds the text column; `paddingDip=-1` retains
the 8 DIP inset (6 when compact). Explicit body/code font families and sizes,
line-height multiplier, heading scale and per-level `headingFontSizeDip` /
`headingLineHeightMultiplier` arrays belong to the same prepared geometry,
including caret, hit-testing and UI Automation. Zero font sizes and line height
inherit the existing host/native defaults. Invalid options fail atomically.

`paragraphSpacingAfterLines` and `listItemSpacingDip` are optional semantic
spacing values, also available on pure `LayoutOptions`. With both unset, the
legacy 8-DIP gap after every native semantic box is unchanged. Setting either
engages minimum-gap spacing: an unset paragraph value means an 8-DIP minimum,
and real intervening blank-source caret lines contribute their full line-box heights
to the gap instead of adding a second margin. Set `paragraphSpacingAfterLines=1`
and `listItemSpacingDip=10` for one nominal body line after paragraphs and 10 DIP
between list items. Values accept finite 0..4 lines / 0..256 DIP; zero is an
explicit zero minimum. One separator line occupies the paragraph margin; two
real separator lines still occupy two lines. Leading, trailing, empty/container
and equal-ACP table caret sites retain their source identity and navigation.
Nested item entry and following siblings use the item minimum; continuation
paragraphs in one item use the paragraph minimum. Loose-list separator lines
contribute to the item minimum. Table row padding is unchanged. Source/v0 line
placement is unaffected. Both values belong to geometry reuse identity, and
changing them never edits source, selection or history.

These are gaps between complete content frames. Native caret rectangles use
DirectWrite hit-test extents, which may be inset and shorter than the line
advance. Compare full frames or equal-font caret-top advances when measuring
spacing; public semantic element bounds are clipped to the text viewport.

A nominal body line uses the configured body size and explicit line-height
multiplier, excluding enlarged headings and inline objects. If line height is
native, preparation measures one empty native body layout, counted against the
cooperative SDK budget. No measurement, traversal or allocation runs during
composition or caret queries. The gallery's document-presentation tile opts in.

`SetLinkUnderlinePolicy(RichTextLinkUnderlinePolicy::HoverOrCaret)` opts into
underlines on the whole link while its visible glyphs are hovered or its source
contains the focused caret. `Always` is the default. Explicit `<u>` style and
high contrast keep persistent underlines. `useAccentLinkColor=true` opts into
the theme accent ink. This presentation changes neither destinations nor link
activation policy. Source mode keeps raw syntax. Register `SetOnLinkActivated`
to receive a source-backed link intent; the application chooses whether and how
to open it. The library starts no browser or process. Without a handler, external
links have no Invoke action. Local heading fragments navigate the current source.

Authored link and image titles use the host's delayed tooltip when hovered in
Rich view. Editable editors require Ctrl; read-only editors do not. A nested
image title takes precedence over its enclosing link title. When no authored
title is eligible, the control's consumer-supplied tooltip remains available.
Scrolling, source replacement, hiding and detachment retire the old title.
Each prepared layout indexes its titled and underlined spans, so finding the
title under the pointer is a binary search however long the document is, and the
host does not look it up again while the pointer, modifiers and prepared view
stay unchanged ([receipt](../Measurements/PerformanceAndMotion_2026-11-13/W7.9/README.md)).

Temporary link and source-ink decoration follows the shared
[transient raster contract](../Specs/Core/Core_PerformanceAndResources.md#transient-raster-decoration).

`SetSourceHighlights` accepts bounded source ranges with an optional `current`
marker. These paint below selection and never alter source, selection or history;
source edits clear them so a search owner can recompute current results.
`FindInSource` returns ordered non-overlapping raw-source matches, with optional
ordinal case-insensitive and whole-word matching. Whole-word boundaries treat
letters, digits, underscore, combining marks and surrogate units as word
characters; this is a conservative source rule, not linguistic word breaking.
`SetSearchMatches` accepts the source snapshot, matches and optional active
index. `SelectSourceMatch` navigates with wraparound, while
`ReplaceSelectedSourceMatch` and `ReplaceAllSourceMatches` use undoable source
transactions. `SetSearchShortcutsEnabled(true)` opts into F3/Shift+F3; Ctrl+F
calls the consumer's `SetOnFindRequested` callback. The consumer owns the search
interface and query refresh after edits.

`SetDecorations` takes a current source snapshot and up to 256 background,
underline, squiggle or foreground annotations using accent, subdued, warning or
error theme roles. A squiggle follows one smooth wave across adjoining ranges.
High contrast uses the system text color. Edits retire decorations.
Before geometry is available, the request
can be accepted with `Pending` status; current geometry rejects a replacement
over 4096 mapped rectangles before changing state. After reflow, inspect
`GetDecorationStatus`: `CapacityExceeded` retains the
request, withholds stale annotation geometry and leaves document painting
available. A later admissible layout restores it. Selection and annotations are
staged before Paint. A decoration may opt into `Generic`, `Highlight`,
`SpellingError` or `GrammarError` annotation metadata; the default `None` keeps it
private to painting. In current semantic presentation, UIA exposes source-backed
annotation peers, type/object range attributes and TextPattern2
`RangeFromAnnotation`. Type names use the immutable accessibility dictionary.
Annotation boundaries split format navigation, without adding text or embedded
objects. Source edits retire annotations; replacing exposed annotation metadata
retires its old peers. Paint-only changes retain unrelated semantic peers.
Pending or capacity-exceeded geometry exposes no annotation bounds or peers.
High-contrast pixel qualification and performance evidence remain delivery gates.

`sourceTabSpaces` enables source/code Tab indentation using 1–16 spaces, or a
tab when `sourceTabUsesTabs` is set. Ctrl+Tab remains host traversal. Optional
Markdown shortcuts use Ctrl+Shift+0–6 for heading clear/levels, Ctrl+Shift+X for
strike, Ctrl+backtick for code and Ctrl+K for the consumer's link-edit request.
Ctrl+Insert copies, Shift+Insert pastes and Shift+Delete cuts. Ctrl+Shift+V
pastes Unicode text directly without the optional HTML, file or URL conversion.
Applications can opt into bitmap paste with `SetBitmapPasteHandler`. The
callback receives a borrowed, validated owned DIB and a DIBV5 flag after the
clipboard is closed; save the asset using application policy and return its
absolute supported image path, or return no path to cancel. The editor inserts
the reference in one undo transaction only if focus, selection, revision,
binding and composition still match. File lists retain priority. Unicode wins
over bitmaps by default, with optional HTML conversion; explicit
`TextClipboardPreference::ImageFirst` chooses a valid bitmap first.
Ctrl+Shift+V remains plain Unicode regardless of this preference.
Accepted DIBs are bounded to 32 MiB and 8192 pixels per dimension, with 24/32-bit
uncompressed RGB or 32-bit bitfields and no embedded color profile. The library
does not create the asset or retain clipboard handles. Existing clipboard
interfaces keep their signatures; bitmap-aware transports and embedded clients
use the new optional interfaces.
Alt+Up/Down moves a physical line inside a paragraph, a whole sibling list item
in Rich mode, or a raw physical line in Source mode. The selection follows the
moved text and Undo restores the original source in one step. List marker numbers
are retained; moving across a list boundary is unavailable.
`RenumberList` explicitly renumbers an ordered sibling list from its first
marker or the supplied `listStart`. Marker punctuation is preserved and owned
continuations follow any digit-width change. Overflow and ambiguous indentation
reject the whole command; untouched lists are never renumbered implicitly.
Task toggles default to editable controls. `SetTaskTogglePolicy` can opt into
`AlwaysInteractive` for read-only task checkboxes: pointer, Ctrl+Tab then Space,
and UIA Toggle change the marker as one undoable edit. Other source edits remain
read-only, and Undo follows the normal editable policy. The application owns
persistence of the text-change notification.
For a spelling or status-bar integration, obtain the acknowledged semantic
document and `GetVisibleSemanticDisplayRange`, then call `VisitSemanticWords`.
The synchronous callback receives each complete visible prose word and its
source fragments. Keep the document alive and compare its identity with the
current publication before applying decorations or suggestions; the existing
context-menu callback can present consumer-owned suggestions. `CountWords`
uses the same policy for the whole document. Code, literal HTML blocks, URLs,
metadata, generated text and native objects are excluded; supported inline HTML
prose remains included. Supplementary letters and digits are admitted as complete
Unicode 17 scalars, including mixed BMP/supplementary words under native/UIA navigation;
emoji are not counted as alphabetic word starts. Word traversal is interval-bounded but exclusion setup
scans the document's semantic records, so run it outside Paint. Dictionaries,
reading rates and status-bar presentation remain application policy.
`RichTextEditorAppearance::autoParagraphDirection` optionally selects first
strong Unicode 17 direction per semantic paragraph or table cell, including
DerivedBidiClass defaults for unassigned scalars. Nested bidi
isolates, generated chrome and object alternatives are skipped; a paragraph with no authored strong scalar inherits the host
direction. Table column order continues to follow the host. The default remains
the host direction for all paragraphs. This changes layout only and retains
in-flight image requests. Focused embedded WARP checks pass; native, consumer,
accessibility and performance qualification remain pending.
The feature is disabled by default. `QueryMarkdownCommandState` returns current
style/heading/list presentation without allocation. Applicability is unknown
when neither an immediate proof nor an exact prepared result is available.
For an arbitrary request, call `PrepareMarkdownCommandState(request)` on the
owner thread, then query the same request. Preparation can allocate; unexpected exceptions are fatal through the host.
it runs the execution planner without editing or notifying, and retains one owned
request/result. A false return means the current owner state cannot be prepared.
Changing source, selection, presentation, binding or policy retires the result;
prepare again for the new state. Request payloads are copied and compared by
value. While native composition is active the query reports unavailable; if it
ends with the same keyed inputs, the prepared result remains valid.
During an active or indeterminate native composition, every structural command
reports unavailable while its current style presentation remains visible.
Task, table and strikethrough commands also report unavailable when the active
dialect disables their corresponding extensions.
Paragraph and hard-break insertion reject selections spanning physical lines;
their remaining source and container admission is reported separately.
List state considers the complete selected source interval, including nested
and intervening list kinds, using an allocation-free syntax traversal. Beyond
64 nested items, parent-link recovery may add work proportional to ancestor depth.
`DebugGetListStateAncestorSteps()` reports the last query's recovery work for
qualification of deeply nested list and quote combinations.
For backward and forward structural join, noncollapsed selections and carets
outside supported text leaves or away from their visible edge are known to be
unavailable. Plain paragraphs without a compatible sibling are also unavailable;
ordinary document-level paragraph joins and heading removal report availability, while some
container edges still need their prefix and container predicates.
The structural backward-join command removes a heading marker when the caret
is at the start of its content; ordinary text inside the heading is unaffected.
`GetSourceCaretLocation()` reports a zero-based logical source line and UTF-16
column, independent of visual wrapping; its scan is allocation-free and linear
in the source prefix. CRLF counts as one line break.
`GetPreparedCaretWordSourceRanges(host)` maps the current displayed word to
source ranges using the shared word and grapheme policies. It can return several
disjoint ranges around hidden markup, or an empty range list for generated text;
stale layout returns no result. It examines a local prepared-display window,
expanding to cover unusually long words or grapheme clusters.

Supplying `RichTextContextMenuLabels` opts into the default edit menu. A consumer
context callback takes precedence. HWND-less embedded consumers can obtain the
default menu model and dispatch a chosen command through the editor; the host
remains responsible for presenting that model. Native popup qualification remains
pending.
`SetFocusModeEnabled(true)` draws inactive paragraphs with subdued text while the
caret paragraph stays normal, including the final source insertion. Selection
remains fully legible; source mode and high contrast disable dimming. These options work in both hosting modes and create no timer,
worker, native editor window or consumer-owned rendering workaround.

Use `SetOnSelectionChanged` for formatting state, selected-text actions and
position status. It includes native text/TSF, UIA and programmatic routes. During
pointer selection, `IsSelectionGestureActive()` lets the callback hide a transient
toolbar and return immediately. Release/capture cancellation publishes final
inactive state even when the endpoints are unchanged. Notification deduplication
includes source revision, endpoints and gesture state: changed non-notifying
text-service previews and cancellation are observable even at unchanged ACPs,
while an identical source/selection reimport is silent. Registration is silent.
The callback may replace itself, change selection or retire the editor safely.
These notifications do not create committed-text or history events.

When both text and selection callbacks are registered, a committed edit first
synchronizes native input, invokes `SetOnTextChanged` for the committed source,
then publishes the current selection. Nested source edits, rebind, detach or
retirement supersede the outer selection event. A text callback may clear or
replace its own registration without suppressing that surviving selection event.

`colorizeMarkdownSource=true` adds source ink from the configured Markdown
analysis profile in Source view: subdued syntax delimiters, accent heading/list
markers and link-colored exact source destinations. Configure analysis with
`SetMarkdownAnalysisProfile` first. Geometry, source UTF-16 offsets, native text
services, selection and history are unchanged. Preparation publishes complete
disjoint ranges; drawing never parses. High contrast uses the ordinary text
pair. The 65,536-event presentation bound falls back to the complete uncolored
source view rather than publishing partial syntax or repeatedly retrying it. `directSourceInkPreview` separately enables an experimental direct renderer; it defaults off and remains performance-unqualified. Source coloring still uses the canonical DirectWrite path when it is off.
Source view also supports `sourceWrap=false`, `sourceLineNumbers=true`, and
`sourceWhitespaceMarks=true`. The gutter and guides are prepared from exact
source; they do not change ACPs, selections or clipboard text. Horizontal offset
is available through `GetHorizontalScrollInfo`, `SetHorizontalScrollOffsetDip`,
and `SetOnHorizontalScrollChanged`; Shift+wheel scrolls overflowing content.
Rich tables with `tableOverflow=true` use the same horizontal offset. Native
input, hit testing and accessibility geometry follow the painted position.

Source colouring, line numbers and whitespace marks prepare as optional visuals.
They do not delay a usable text frame or block editing and selection. Source
analysis for colouring can continue after raw Source text is ready. Guides cover
the viewport plus overscan, with a stable five-digit gutter. While scrolling, the
last complete decoration remains visible where its coordinates are still valid;
unknown positions are omitted until a new complete publication is ready.
Colour spans also cover the visible source window plus overscan. Scrolling
requests the new window without changing source, selection or accessibility text.
The [source-bound D1 qualification](../Measurements/EditorCosmeticPreparation_2026-11-06/README.md)
records the independent readiness, viewport, allocation and source-coordinate checks and their acceptance limits.

For opt-in Subtle code blocks, applications can register `SetCodeTokenizer`
and use `TokenizeBuiltinCode` for JSON, C-like languages, PowerShell or diff.
Prepared bounded token spans change ink only. The Subtle frame shows a language
badge and physical line numbers within the documented bounds; their layouts are
built once per distinct number and language and shared across fences and edits
(a typed character builds none). Enable `TrySetNativeCodeCopy` with a localized
accessible name for a hover button, Ctrl+Shift+C and an accessible Invoke action.
The host copies the rendered code body as Unicode text and confirms a successful
write with a check. Under reduced motion, in
both forms (`MotionMode::Reduce` and `Remove`), the whole check shows at once. Use
`SetOnCodeCopyRequested` to supply a transport callback for the counted code body.
The tokenizer runs for visible blocks plus one viewport of overscan, at most once
per owner turn. Do not rely on callbacks for offscreen blocks or use them to
perform document-wide side effects. `TokenizeBuiltinCode` returns at most
`MaximumCodeTokens` (4,096) spans: a longer block keeps its first 4,096 spans
coloured and the rest of its code in ordinary ink. A declined block or invalid returned token set keeps ordinary ink;
an unexpected exception escaping the tokenizer takes the host fatal path.
Registering a tokenizer prepares its colouring and repaints the editor. Call the setter again after changing the rules used
by an existing tokenizer, including a plain function. Clearing an absent tokenizer leaves the settled view alone.
Content remains usable while later visual requests prepare other visible blocks.
List marker ink uses the parser's exact source token range, so nested, ordered,
quoted and task-list prefixes stay aligned with their original UTF-16 offsets.
Each owner preparation advance uses at most 256 work steps shared across block
markers, inline delimiter runs, link-label children, raw destination scans,
incremental event ordering and range publication. Long scans and bottom-up merge
passes resume on later advances; ranges remain hidden until the complete set is
ready. Source ink drawing uses the caller's target and borrows brushes only for
the draw call; a prepared layout retains no device-bound target or brush
capability and can be drawn on a replacement target.

The additive v0 API lives in `DxUi::RichText` and links through the single
`DxUi.lib`. Include `DxUi/RichDocument.h`, `DxUi/RichMarkdown.h` and
`DxUi/RichTextLayout.h`. The catalog also contains the retained
`DxUi::RichTextEditor` preview described below. Its bounded source TSF/IME and
UIA adapters are implemented in both hosts. Real IME/assistive-technology
qualification, complete semantic Markdown editing and accepted extensions remain
separate gates in the [active plan](../Specs/Plans/WIP/RemainingWork_2026-11-04.md).
The explicit bounded semantic rendering preview is available under M4d below.
Decoded local images use caller-owned image services and bounded native raster
publication. Alt text remains the source and accessibility alternative, including
failed or unsupported images. File-reference paste can insert displayed images
using an explicit document location:

```markdown
![description](relative/path.png)
```

The native extension engine choice is C++ only. `DxUiNativeFlowchart1` currently
has an internal CPU parser with focused Debug checks for rectangles, rounded nodes, circles,
diamonds, double circles, cylinders, stadiums, hexagons, subroutines, asymmetric and slanted polygons, and ellipses, with four directions and bounded solid, dotted, thick and invisible edge chains. Bounded state, class, sequence, pie, ER, Gantt, mind map and Timeline profiles are also available; other Mermaid families,
other expanded shapes/edges, advanced subgraph forms, additional styling, icons and executable directives remain
unsupported. The pinned original corpus distinguishes accepted graphs from
rejected definitions. Source-independent cooperative CPU geometry passes focused
x64 Debug checks, with stable ranks, four orientations and direct corridor elbows
for eligible unlabeled adjacent edges. Other forward/back/self/parallel edges use
exterior lanes. Unlabeled nonoverlapping rank intervals can share a lane; labeled
lanes remain exclusive. Bounded rank reordering is retained only when it reduces
both endpoint inversions and proper route crossings. It accepts measured label sizes
and creates no SDK resources; complete extents are capped at 65,536 DIP per axis.
DWrite node and edge labels wrap at 12.5 times the selected font size by default;
`diagramLabelWidthDip` selects a 1–4096 DIP maximum, or zero for the default.
Explicit line breaks and complete label text remain visible within the resulting geometry.
Repeated nonnumbered edge captions with the same text and style spans share one
native text layout within a prepared generation, including Cartesian edge products.
Each edge keeps its source, position and surface; different styles remain distinct.
Preparation budgets and reports count actual layout creation, with bounded work for cache hits.
Shaping and reusable native paint resources pass focused Debug checks, with intercepted
SDK-call budgets, independent Unicode/bidi/multiline raster checks, separate
typography/resource invalidation and compatible borrowed-target drawing. Edge
labels paint last over padded opaque backgrounds so routes cannot obscure them.
Source-backed objects pass focused x64 Debug/native/embedded/UIA checks:
RichMarkdown can project a prepared flowchart as one
source-backed graphic with a node/connection alternative. Quotes, lists and note
bodies retain original source provenance; unsupported, malformed, empty and
unclosed definitions remain code with diagnostics. Width/font rejection keeps
usable exact source and retries after a matching view/resource change. Source
fallback deletion edits raw graphemes/ranges; native object selection preserves
the resolved selection surface, including high contrast. F2 or UIA Invoke opens
the object's exact source in place. Esc, F2 or Ctrl+Enter finishes source editing;
committed edits remain undoable. Final extension build/runtime/resource qualification
remains pending. The generated gallery includes the native diagram and a literal
unsupported-family example in every theme.

The supporting semantic API also has a scoped source request, with focused
x64 Debug/native/embedded qualification:
`SemanticBuilder::Begin(syntax, sourceBlock)` presents a code, HTML or metadata
leaf's exact envelope while keeping other paragraphs rendered. The index belongs
to that immutable syntax; `SourceBlock()` reports it and `MarkdownNoNode` returns
to ordinary semantics. Hidden descendants of literal footnote declarations and
invalid indices are rejected before replacing pending work. The retained editor
uses an explicit `BeginSourceRegion` parser hint during editing: complete physical
lines remain literal even while fences, prefixes or body syntax are broken.
The authoritative Document, source ACPs, history and Unicode text store stay the
same. Other paragraphs remain rendered. Empty scopes have real caret geometry;
ordinary parsing removes the hint. `GetSemanticSourceRegion()` reports the active
envelope/session. Moving selection outside the envelope finishes its presentation.
Grapheme and word Backspace/Delete may cross that former boundary as ordinary source transactions; no
clamp traps the caret. Crossing retires the stale scope, and ordinary rich navigation/commands resume at
the current selection. Multiline Tab/Shift+Tab in rendered nested code edits after each quote/list prefix,
preserving those prefixes, original line endings, selection direction and one-step Undo. F2 raw source
continues to expose its complete envelope for literal edits.
Read-only inspection is allowed; active native/embedded composition blocks entry
and exit. UIA source actions preserve dispatch, lifetime and stale-provider guards
and do not acquire OS focus. Inline math F2/Invoke uses an exact raw interval within its existing paragraph, preserving neighboring formatting while source is incomplete or spans lines. F2 also edits an exact Markdown link or image envelope; UIA ExpandCollapse enters or exits that source presentation while link Invoke continues to navigate. Native HTML links and images do not expose this inline source action.
Hidden reference definitions can be opened at their source caret with F2, or by
passing their current syntax node to `BeginReferenceDefinitionSourceEdit`.
The definition stays available as exact source while incomplete; stale syntax
is rejected and read-only inspection is allowed.
See the [focused source-editing evidence and actual application captures](../Measurements/RichText/README.md).

RichMarkdown footnote definition containers, Unicode label binding, diagnostics
and reachable numbering have focused native/embedded checks. The footer preview
renders numbered references, reordered definition
bodies and distinct generated backlinks preserve exact source ACPs. Unused and
duplicate definitions retain literal fallback; structural commands over those
envelopes remain guarded. Internal navigation selects and scrolls without editing
history; read-only navigation is allowed. Ctrl+click, Ctrl+Enter at references
and UIA Invoke share publication guards. Ctrl+Tab and Ctrl+Shift+Tab cycle outlined
generated backlinks, and Ctrl+Enter activates the selected backlink. Note-aware
structural edits retain their owning definition prefixes. F8 and Shift+F8 select
the next or previous diagnostic in exact source order. Final extension qualification remains open.
Selection across reordered content still selects one raw source interval, which
can highlight several visual fragments; source copy/deletion follows that interval.

Parser staging is independently bounded to 32,768 combined block/inline records.
Sparse table rows preflight their entire header width before allocation, then
prepare one real/padded cell per resumable event. Capacity failure retains the
previous syntax publication. The editor displays exact source fallback and
remembers only that snapshot/revision/profile, avoiding repeated idle parsing.
Edits and profile changes retry; a returned transient native allocation-failure HRESULT remains retryable.
Unexpected C++ allocation exceptions are fatal through the host.
Admission uses `Document::MaximumUnits`. Physical, platform and formal
performance acceptance remain open.

## Retained editor preview (D2c)

For explicit semantic coordinate preparation, include `DxUi/RichSemantic.h`.
`SourceDisplayMap::Build` owns validated source/display spans and supports hidden,
decoded, generated, object, repeated and reordered content. Use `DisplayRanges`
for selection fragments and `SourceRanges` for edit fragments; mapped endpoints
alone cannot describe a reordered selection. Generated text edits nothing, while
decoded values and objects expand atomically to their complete source spelling.
Range queries accept normalized scalar/CRLF boundaries. Caret affinities are
explicit; grapheme movement remains the layout/TextElements responsibility.

`ApplySourceEdits(document, expectedSnapshot, expectedRevision, edits, selection)`
stages ascending disjoint source replacements as one undoable transaction. It
rejects stale or foreign snapshots before mutation. Retain the expected snapshot
when preparing commands, and apply only while the same document revision is
current. The primitive is independent of host editability and notifications;
control adapters must enforce those before calling it. The retained
`RichTextEditor::ApplySourceEdits` adapter supplies those guards, synchronizes the
source text store and notifies once after a committed source change. No-op plans
may silently update selection. These primitives do not change the retained
editor's v0 pixels or complete semantic Markdown editing.

`DxUi/RichSemanticDocument.h` adds the pure `SemanticBuilder` preview under M4
qualification. Begin with an immutable `MarkdownParser::Published()` result,
then advance a bounded number of block/inline events on each preparation turn.
`Published()` retains the previous complete result while work is pending;
consumers must check its syntax source/revision/profile before treating it as
current. Cancel preserves that publication; Clear releases builder ownership.
Held documents remain immutable. Queries and coalesced requests do not advance
work or start a worker.

Keep one builder per edited document: each `Begin` after an edit builds only the
top-level blocks the edit touched and shares the unchanged blocks before and after
them with the current publication: no element, string or display unit of them is
copied, only a few kilobytes of index. A block is shared only when the parse kept
its stored block (so keep one parser per document as well); a parse from another
parser shares nothing and builds every block again. The result is the same document
a fresh builder would produce, block identities included. Footnotes, an edited link reference definition, front matter or
abbreviation definition, a scoped source block and the other cases listed in the
[contract](../Specs/UI/UI_ControlsAndLayout.md#block-incremental-semantic-projection)
build the whole document. `Clear` (or a new builder) always starts from scratch.

The document supplies a source/display map, style runs, semantic roles and ordered
paragraph/table-cell metadata. Its source remains exact; code/escape/entity
normalization has token-level edit affinities. Tables include padded cells;
task markers and image alternatives are atomic objects. HTML uses the bounded
native subset below with whole-leaf literal fallback. Links/images retain inert
metadata without loading or executing anything. The retained rendering opt-in
consumes this data separately; source-exact structural commands follow below;
structured UIA is described under M4f below. Admission limits combined syntax
nodes to 32,768 and geometry paragraphs to 4,096, alongside the bounded model/map.

Include `DxUi/DxUi.h`. The same control works under native `ControlHost`
and supplied-device `EmbeddedHost::Controls()`:

```cpp
auto root = std::make_unique<DxUi::Panel>();
auto* editor = root->AddChild<DxUi::RichTextEditor>(
    L"# Notes\r\nSelect **Unicode** text.");
editor->SetBounds(D2D1::RectF(16, 16, 480, 280));
editor->SetOnTextChanged([editor] {
    // Persist editor->Snapshot() through application-owned storage.
});
host.SetRoot(std::move(root)); // ControlHost, or embedded.Controls()
```

All mutable operations belong to the host/UI owner thread. Source UTF-16
anchor/caret offsets include Markdown delimiters; checked setters reject invalid scalar/CRLF boundaries
without mutation. `SetText` resets history without invoking the committed-
text callback. `SetSelection` and `SetViewMode(Source/Rich)` preserve source bytes
and do not invoke that text callback; installed selection observers follow the
source-revision, selection and gesture publication contract above.
`ReplaceSelection`, `ToggleFormatting`, `Undo` and `Redo` invoke the text callback
once per actual committed source change. The four supported v0 formatting markers
are described below. Read-only/disabled controls reject source commands; read-only
allows selection and copy. `SetOnTextChanged` runs after publication and may replace
or destroy the sender. Unexpected callback exceptions are fatal through the host diagnostic path, including
after commitment; use the callback's documented result for expected refusal. A scheduling callback that
retires, rebinds or supersedes the editor stops the old notification.

The preview implements pointer selection/word selection, Shift extension, host
capture and cancellation, logical DirectWrite cluster navigation, word navigation,
line/document Home/End, Up/Down/PageUp/PageDown, Backspace/Delete, Enter in the document's first EOL spelling (CRLF when absent),
Ctrl+A/C/X/V/Z/Y, Ctrl+Shift+Z and Ctrl+B/I. Copy/cut transfers exact selected
Markdown source and original EOLs through the host's bounded Unicode clipboard;
after a successful copy, Cut applies semantic empty-wrapper cleanup in Rich view.
busy/failed clipboard writes never cut. Counted U+0000 remains exact in RichText source, UTF-8 codecs, text services and UIA; CF_UNICODETEXT copy/cut refuses a selection containing it instead of truncating. Paste validates before committing and
rechecks owner/revision/selection after clipboard callbacks. Surrogate pairs
commit together, orphan halves are discarded, and AltGr Unicode input is accepted.
This does not qualify full visual bidi/UAX navigation.

File-reference paste uses `SetDocumentFilePath(L"C:\\docs\\note.md")` as explicit
document metadata. In prepared Rich mode, pasting an absolute Unicode path
(optionally quoted) or an Explorer file list inserts a Markdown image for each
recognized image suffix and a named Markdown link for every other file. For example:

```markdown
![photo](images/photo%20one.png)

[report\.pdf](attachments/report.pdf)
```

The destination is relative to the document's parent. An unsaved document or a
different drive/UNC share uses an absolute `file:` URI. Unicode uses UTF-8 URI
escapes, punctuation in the filename-derived description is Markdown-escaped,
and directory component case is preserved. No current-directory lookup, asset
copy/move or remote request occurs. Location changes do not edit source/history
or cancel composition. Callers update this metadata when opening or saving a file.

One paste is one undoable source transaction. Multiple files preserve clipboard
order, including mixed image/link lists. Blank paragraphs retain list and quote
continuation prefixes; table cells use spaces to keep the row intact. Image
descriptions use the filename stem; text links display the complete
filename. If any structured path cannot be represented safely, the complete list
keeps its original displayed spellings as quoted literal text; Rich mode escapes
Markdown punctuation so a filename cannot become a live image or link. Malformed
Unicode, NUL, quotes and CR/LF inside structured paths reject the complete batch.
Extended-length Windows paths remain supported. Code, HTML, metadata, active source editing and Source mode keep literal
text. Partial inline code/link/image contexts also keep literal text. Pending
analysis uses ordinary Unicode paste. Read-only/disabled/composing editors reject
mutation. Native and application-owned embedded TSF clipboard routes reject stale
source/selection/base/owner state. Existing Unicode-only controls retain their
text clipboard behavior; structured file transport is an optional interface.
Embedded text clients may additionally implement `TextClipboardFilePaste` to
commit a prepared file list through the view's source-site-aware transaction;
the replacement-only transform remains available to existing clients.
The sample adapter also implements `TextClipboardSemanticCut` and forwards the
original snapshot to `EmbeddedHost::ApplyClipboardCut`. The host revalidates
focus, revision, source and selection after the clipboard write; `E_NOTIMPL`
leaves non-rich clients on their existing raw text replacement path.
Limits are 16 paths, 32767 UTF-16 units per path and 65536 total path units, plus
the existing document source limit. Clipboard paths may recognize formats whose
decoders are not available. Displaying an image also requires the application to
service its image request; a paste alone preserves the descriptive alternative.
Text file links use the existing inert underlined link presentation; paste does
not open a file or add navigation. File type classification is lexical and does
not check existence. Drag-and-drop and copying assets into the document folder
are outside this paste feature.
Drop-at-caret is implemented through the optional application-owned revocable OLE
adapter in `DxUi/FileDrop.h`. The application owns OLE initialization on its UI thread, registration,
receiver lifetime and screen-to-view DIP routing, then uses the native or embedded
host's guarded preview/commit path. See the [consumer upgrade guide](upgrade.md#optional-host-features)
and [compiled application example](../Samples/EmbeddedControls/Main.cpp).
The [completed file-drop plan](../Specs/Plans/Done/RichTextFileDrop_2026-10-20.md) and
[delivery evidence](../Measurements/WipDelivery_2026-11-02/README.md) record local implementation
and checks; consumer integration, physical/native-platform and performance qualification
remain separately owned in the [shared ledger](../Specs/Plans/Done/ConsumerUiQualification_2026-10-11.md).
The [file-reference qualification packet](../Measurements/RichText/README.md)
records all six builds and 57 ordinary x64 scope passes for image/link and mixed
paste, including native/embedded transport, semantic roles, history and fault
recovery. The earlier [image-only qualification packet](../Measurements/RichText/README.md)
records source/binary identities, scope results and remaining gates. The later [native image packet](../Measurements/RichText/README.md) qualifies the decoder, async service and native/embedded raster implementation.

Native image rendering now uses immutable `RichText::RichImage` resources and
owner-thread request/completion APIs. All 19 ordinary suites pass in each x64 Debug, Release and ASan profile. Checks cover actual
native/embedded pixels, clipboard-to-worker decoding, source/history preservation
and UIA alternatives/bounds. All six build profiles pass, including ARM64 cross-builds. Final native-platform/resource qualification remains
open in M5g; this prototype does not close the D4c performance hold.

Applications call `TakePendingImageRequests` after owner preparation, inspect
`SourceKind()`, authorize each source and use their own worker service.
`LocalFile` requests expose the absolute path through `Source()` and `FilePath()`;
run `RichImage::LoadFile` for those requests.
The caller initializes COM and supplies its WIC factory. It marshals the result
back to the owner and calls `CompleteImageRequest`; a null result preserves the
alternative. Source/base/binding/visibility changes cancel tokens and reject stale
completion. Selection-only changes do not invalidate a file. `ReloadImages`
explicitly refreshes the cache; failed completions stay cached across unrelated edits until reload, document location or remote-image policy changes. The control does not watch the filesystem.
`Samples/EmbeddedControls/RichImageLoader.h` demonstrates one application-owned
threadpool callback, fixed queues and owner messages. Its default policy rejects `NetworkFile` requests and
lexically UNC-prefixed paths before filesystem I/O. An application can explicitly authorize network files;
their canonical source path is used without treating them as ordinary local requests. This lexical check is
not a filesystem or network security boundary: mapped drives, reparse points and redirected paths may still
reach remote storage. Neither the
control nor composition owns a loader, thread, device, HWND or timer. The worker
uses only its owned request/pixels and posts a cookie-bearing owner message;
closing retires queues without joining a filesystem or codec call.
Draining or pruning canceled results wakes valid queued work when it frees a
completion reservation. Resource statistics describe retained admitted image
placements/sources, rather than every image token or a cumulative error count.

The raster profile is built-in PNG, JPEG, BMP, GIF and TIFF, with one static first
frame. GIF respects its logical canvas/offsets/background/transparency; JPEG/TIFF
Valid EXIF orientation is applied to the pixels; missing or malformed optional
orientation leaves otherwise decodable pixels unrotated. Remote images are disabled by default;
call `SetRemoteImagesEnabled(true)` only after the application authorizes network
loading. Absolute HTTP(S) destinations then produce `RemoteHttp` requests with
the URL in `Source()` and an empty `FilePath()`. UNC paths, `//host/...`, file URLs with an authority (even
localhost), and relative images beside a UNC document use the same permission and produce `NetworkFile`
requests with a canonical path in `Source()` and an empty `FilePath()`. Branch on `SourceKind()` before I/O;
the application may decline an unsupported transport. Permission never grants credentials or loads a share
through the ordinary local-file decoder. Opt-out immediately cancels and evicts both network kinds.
HTTP requests retain
their URL spelling. The application fetches bounded
encoded bytes on its worker and calls the existing `RichImage::Decode`; DxUi
does no HTTP, DNS, proxy lookup, authentication, cookie storage or cache I/O.
URLs are bounded to 8,192 UTF-16 units and accept ASCII DNS/punycode or bracketed
IPv6 authorities; credentials, fragments, control characters and malformed
percent escapes are refused. Path/query case remains exact. Toggling the policy
off immediately cancels remote jobs and evicts their pixels while preserving
local jobs, local completions, source, selection and history. A later opt-in
creates new remote identities. The sample file loader handles local files and explicitly authorized
network-file paths; HTTP fetching requires the consumer's own transport and failure policy.

`SetDataImagesEnabled(true)` independently admits bounded `data:` destinations.
The caller receives their exact source as a `Data` request, validates and decodes
it using its own media policy, and completes the existing bounded image request.
Turning remote admission off cancels HTTP/network-file work; data admission has its independent policy.
An optional `SetOnImageActivated` callback receives a current image's source
range, destination, title and alternative for Ctrl+click or Ctrl+Enter. The
application owns any resulting action; an enclosing link takes precedence.
Applications that decode animated media may schedule immutable frames with
`ReplaceImageFrame` against the current acknowledged document and completed
request. DxUi does not own a timer or decoder; stale submissions are refused.
SVG requires `RichImage::CreateSvg` and independent `SetSvgImagesEnabled(true)`.
The bounded ASCII profile accepts basic paths and shapes only; it rejects CSS,
references, embedded images, entities, animation and scripts. The application
supplies nominal dimensions and performs admission on its worker. Unsupported
devices and unavailable formats keep their alternative. SVG byte storage counts
against the same retained image budget reported by `decodedBytes`; preparation
also bounds its device bitmap and creates it in budgeted tiles for the current
viewport and DPI. The source parser still preserves every original
destination. Limits are 16 MiB encoded, 4096 pixels per side, 4,194,304 decoded
pixels, 32 unique sources, 128 native placements shared with diagrams and 64 MiB
of unique retained CPU pixels. Shared images also share prepared GPU bitmaps.
The sample's completion queue has its own 64-MiB bound. Decode/staging/driver
overhead and transient old/new graphs are separate from those retained limits.
`Decode` reads the caller's encoded bytes in place for the duration of the call
and `LoadFile` decodes from its single read buffer; a GIF canvas and EXIF
orientation are applied in place, except that a transposing orientation (5-8)
of a non-square image uses one extra decoded-size buffer.
Cancellation is checked between 64-KiB reads, decoder phases and pixel rows;
an individual codec call is not preemptible. Painting uses fully materialized
pixels and prepared bitmaps, preserving image aspect, source ACPs, selection
tint and Unicode UIA alternatives. Composition still draws the cached surface.

The control borrows shared host fonts, DWrite/D2D, brushes, focus/capture, clipboard,
theme, DPI, invalidation and animation. It owns no HWND/device/swap chain/thread/
timer. Layout and clipped text/selection/caret rasterization happen during host
preparation; EmbeddedHost's unchanged composition path only draws its cached
surface. Layout is reused for selection/palette-only repaint, rebuilt for source/
mode/width/typography/flow/DPI changes, and retired on hiding or host rebinding.
A hidden control paints nothing even when installed directly as the host root.
Scrolling is bounded to the viewport and caret changes reveal the selection.
Wheel movement never changes source/history. The caret uses host timestamps,
including an embedded epoch of zero; read-only/reduced-motion/hidden controls
request no caret animation.

This is an explicit bounded v0 preview. The D2d source adapters described below
use the existing shared OS services; real IME/candidate-window, screen-reader and
physical-input qualification is still required before production acceptance.
Large-document layout, math/diagram rendering and validated metadata objects
remain open. The newer analysis, semantic, structural and footnote previews below
extend this original v0 surface. Unsupported presentation remains editable source.
No consumer pin is changed automatically.

## Source text services and accessibility (D2d)

Native ControlHost activates its existing text-input cache and TSF/IMM adapter
for RichTextEditor. `SetFocusControl(editor, false)` establishes logical focus
without taking HWND focus. The native host owns TSF activation, the system caret
and IME candidate placement only while its HWND owns keyboard focus. No editor
HWND or private OS service is introduced.

Embedded applications use the same `ReadTextInput`, `ApplyTextInput`,
`HitTestTextInput` and `GetTextInputRangeBounds` bridge as TextField. Keep one
TextInputServices client for the immutable focusId, reject stale revisions,
convert view DIPs to physical screen coordinates, and call NotifyLayoutChanged
after coherent preparation/placement changes. Clear the application-side client
on focus loss or view retirement. The view owns no HWND or TSF thread.

ACP offsets, service snapshots and UIA text all refer to exact Unicode Markdown
source, including hidden delimiters and original CRLF. Geometry maps source
ranges through the current prepared projection, wrapping, scroll, flow and DPI.
A hidden delimiter range has no pixel rectangles. Source mode displays its
rectangles again. Hidden/retired controls and incoherent embedded preparation do
not supply current geometry. `GetVisibleSourceRange(host)` includes complete
wrapped lines intersecting the viewport, including partial lines.

Composition Preview updates are silent and preserve undo and redo entries; undo
and redo are unavailable while a changed preview is active. Cancel
restores entry source and selection; Commit restores entry source before recording
one ordinary transaction and one callback, including when the result equals its
last preview. Revisions remain monotonic. The reusable Document::ReplaceTransient
performs the history-preserving update; callers must restore composition-entry
source before recording the final replacement. Invalid UTF-16, NUL, oversized
source and scalar/CRLF-splitting selections are rejected atomically. An application
edit supersedes an older service preview. Retained services cannot write through
replacement focus or a retired owner. Callback-driven removal stops old publication.
Composition uses the shared caret ink for a 1 DIP underline and a 2 DIP conversion
target underline inside the text viewport.

Both UIA hosts publish Document semantics, Text, Text2 and TextEdit patterns through
the same immutable snapshots and stable control identity. Text2 reports the actual
caret of backward selections. TextEdit reports composition/conversion ranges;
Text exposes exact source, selection, visible ranges, point hits and projected
rectangles. Read-only documents permit selection and expose IsReadOnly; disabled
controls reject actions. Multiline documents do not duplicate their content in
ValuePattern. Endpoint-to-range movement validates a common live owner and
collapses crossing endpoints. Retained rich ranges read current published source
at bounded source offsets, clamping scalar/CRLF boundaries after replacement;
they do not track the semantic identity of text shifted by an edit. Reacquire
DocumentRange for the complete grown document. Bounded GetText never returns
half a supplementary scalar. Retained providers/ranges disconnect on owner replacement. Unknown
text attributes and annotations are unsupported in source/v0 presentation.
Explicit semantic presentation adds the bounded M4f attributes/children below;
rendered-only TextPattern text remains future scope. The opt-in decoration
annotations described above require current semantic presentation.
The bounded source range commands include scrolling, selection union/subtraction,
text search and uniform read-only attribute search. The rules below apply in both
hosts; the M4f opt-in extends them with prepared style and structure.

`ScrollIntoView(true)` aligns the range's first painted edge to the viewport top;
`false` aligns its last edge to the bottom. Document extents clamp both offsets,
and ranges taller than the viewport reveal the requested edge. A degenerate range
reveals its caret. Hidden-only markers have no painted extent and do not jump to
an offscreen anchor. Scrolling preserves source, selection and undo/redo, takes no
keyboard focus, and uses existing preparation/invalidation services. The public
owner-thread `ScrollSourceRangeIntoView` validates source boundaries; UIA clamps
retained offsets to current source before calling it.

The editor reports `SupportedTextSelection_Single`. `AddToSelection` selects a
range when there is only an insertion point, or unions overlapping/touching
ranges. `RemoveFromSelection` trims a selected prefix/suffix; removing the entire
selection leaves its active insertion point. Both preserve backward direction.
Disjoint addition or middle subtraction returns `UIA_E_INVALIDOPERATION` atomically.
A degenerate add moves the insertion point; degenerate/nonoverlapping removal is
a no-op. Selection commands preserve history/revision and emit selection events,
without text-change callbacks. Read-only permits these operations and scrolling;
disabled controls reject them. Retired/hidden providers cannot act on successors.
Native foreign-thread actions use bounded owner dispatch. Embedded mutation is
owner-thread-only (`RPC_E_WRONG_THREAD` otherwise); snapshot searches remain reads.
Other text controls without these optional range actions report
`UIA_E_NOTSUPPORTED` instead of a success-only no-op.
The contiguous union/subtraction and rejection policy follows Microsoft's
[single-selection TextRange contract](https://learn.microsoft.com/en-us/windows/win32/winauto/uiauto-implementingtextandtextrange#selecting-text-in-a-text-range).

`FindText` searches exact source within the range, forward or backward, with
ordinal Unicode case-sensitive/insensitive comparison. Hidden syntax is searchable;
matches cannot bisect a surrogate or CRLF pair. Empty/malformed search strings
return `E_INVALIDARG`, and no match returns a null range with `S_OK`.
`FindAttribute` supports `UIA_IsReadOnlyAttributeId` with `VT_BOOL`: a matching
uniform attribute returns the bounded range, and a mismatch returns null.
Unimplemented rich attributes return `UIA_E_NOTSUPPORTED` for searches.

Clone, comparison, endpoint movement/collapse, word/character/document movement,
source text, enclosing element, visible bounds and source-only empty children are
covered in both hosts. `Line` movement uses the prepared wrapped rich projection
through `GetSourceVisualLineRanges`, including exact source CRLF and hidden
syntax. In source/v0 presentation unsupported Format units promote to Word; Paragraph/Page promote to
Document. Invalid units/endpoints/lengths are rejected. Character commands now
use shared Unicode 17 default extended grapheme rules. Visual bidi/word
navigation remains separate work; rich style/structure semantics are described below.

Caret, visible, composition and conversion ranges retain source offsets and
identity while reading the published document. They do not copy the full source
per query. The supplied-device regression bounds warm caret plus visible-range
C++ allocation requests to 4 KiB for sources of 32 units and
`Document::MaximumUnits`. The budget covers the queries after snapshot and layout
preparation and excludes Windows and driver allocations.

The non-activating native IMM/TSF protocol tests, embedded preview/revision tests,
actual application-bridged UIA client navigation/event tests and WARP captures
qualify these bounded adapters. They do not substitute for real input languages,
Narrator/NVDA or native ARM64 execution. See the [input contract](../Specs/UI/UI_InputAndAccessibility.md)
and [active qualification plan](../Specs/Plans/WIP/RemainingWork_2026-11-04.md).

## Reusable preparation core

Native windows isolate a checked content-preparation failure to its control.
Healthy siblings still render and accept commands; the failed editor preserves
its source and paints safe chrome instead of using stale document geometry.
Unrelated repaints do not retry it. Content/bounds changes or a new resource/font
epoch permit a new attempt. Embedded hosts keep their `Prepare` HRESULT contract.
Unexpected C++ exceptions retain the separate fatal-diagnostics policy.

```cpp
#include <DxUi/RichTextLayout.h>

DxUi::RichText::Document document(L"# Heading\nSelect **Unicode** text.");
document.SetSelection({2, 9});
document.ReplaceSelection(L"Title");
const auto snapshot = document.Snapshot();
auto projection = DxUi::RichText::Project(snapshot, document.Revision(),
                                          DxUi::RichText::ViewMode::Rich);
DxUi::RichText::PreparedLayout prepared;
DxUi::RichText::LayoutOptions options;
options.widthDip = 420;
options.fontFamily = L"Segoe UI";
options.fontSizeDip = 18;
prepared.Prepare(borrowedDWriteFactory, std::move(projection), options);
// During raster preparation only: caller owns BeginDraw/EndDraw, clip and target.
prepared.Draw(borrowedD2DTarget, borrowedBrush, D2D1::Point2F(8, 8));
```

`Document` is mutable on its owner's thread. `SourceSnapshot` shares immutable
buffers and can be handed to an application/shared preparation worker. Document's
source-taking methods borrow `std::wstring_view` only for the call and copy changed
source into immutable owned storage before returning. No-op admission precedes
owning-string/history construction, including Debug iterator proxies. Caller
buffers and temporary strings need no lifetime beyond the call. The WIP core's
source signatures changed from owning strings to views; rebuild against matching
headers and DxUi.lib. This does not provide compatibility with an older archive.
The core creates no worker, queue, HWND, graphics device, swap chain, timer or file. The
caller owns cancellation, request/revision keys, scheduling, stale publication
checks and view lifetime. `PreparedLayout` is also owner-thread mutable; do not
prepare or query it concurrently. Use checked `Try...` forms for external arguments, ranges and native
DirectWrite failures, and inspect their `SourceResult` or `HRESULT`. Legacy convenience entrypoints take the
fatal contract route on invalid input; unexpected C++ exceptions are fatal through the host.

`Selection` stores anchor/caret UTF-16 offsets and preserves backwards direction.
Replacements are one source/selection transaction. Undo/redo restores snapshots
and selections while revisions increase. A same-content replacement only changes
selection without allocating source/history and preserves history/revision.
Invalid source, ranges or resulting
selection leave source, selection, revision and history unchanged. Reset clears
history and selection. The v0 bounds are 64 Ki UTF-16 units and 128 history items.
There is no ANSI API; UTF-8 conversion rejects malformed input and embedded NUL.
It rejects impossible byte lengths and decoded lengths above capacity before
allocating the UTF-16 result. Exact three-byte BMP and supplementary-scalar
capacity limits remain accepted. Accepted BOM and mixed line endings round-trip unchanged.

`SourceSnapshot::IsBoundary` and `Slice(first,last)` inspect shared pieces without
flattening a revision; `UnitAt(offset)` reads one unit by tree lookup and `LineStart(line)` finds a
logical line's start (CRLF is one break) from the immutable line summaries, neither scanning nor
copying source. Text input reads the editor's revision the same way: a keystroke, an arrow key or a
word movement copies no whole document, and a TSF lock materializes at most one contiguous copy
(see `KeepsDefaultTextInputState` in [controls](controls.md)). Slices and edits preserve scalar and CRLF boundaries,
including CR/LF split across two pieces. A persistent B+ tree stores cumulative
piece/subtree ends, with 16..32 entries in each non-root node. Reads descend by
binary search and slices visit only intersecting entries. Edits copy boundary
paths, reuse untouched subtrees and rebalance split/merged nodes before publication.
Captured snapshots support concurrent immutable reads while the owner changes
its document. The Document itself remains owner-thread mutable. Changed edits
allocate the inserted buffer and copied paths. The capacity is unchanged. Current
semantic preparation also reuses eligible retained block layouts as described below;
this does not establish incremental processing for every projection or qualification
beyond the bounded source.
Future selection checks run against the virtual replacement before storage/history
allocation. Reset, replacement, transient replacement, undo and redo stage all
required storage before publishing. Checked validation or capacity refusal preserves
the transaction state; an unexpected C++ allocation failure is fatal through the host.
Default, moved-from and fully deleted snapshots are empty
queryable values. The node representation stays private behind shared ownership.

`SourceSnapshot::ChangedRangeFrom(previous)` returns a conservative replacement
interval with bounds in both immutable snapshots. Recent edits, transient
previews, undo/redo and copied-document branches use bounded numeric metadata;
the latest 96 edits are always tracked, with at most 128 retained. Missing
history or reset falls back to the complete source. Returned boundaries are
safe for `Slice`, including newly joined CRLF. Queries allocate nothing and change
no shared cache. Numeric pages keep no old source buffers alive. This source
service supports incremental preparation and retained block reuse described below;
whole-document projection work and shared scheduling have separate bounds and
qualification requirements.
Whole-text IME previews are narrowed to their changed prefix/suffix interval
before replacing source. Shared fragments are compared without materializing old
text; scalar and CRLF edges remain intact and unchanged buffers stay shared.

The v0 grammar handles ATX headings, paired strong/emphasis/strike/code, nesting
and paragraphs. Unknown/incomplete syntax remains editable source. Source and
rich projections carry source/display mapping and explicit revision/mode. Hidden
markers have leading/trailing affinities. ToggleMarker supports `**`, `*`,
backtick and `~~` source transactions, including backwards selections. This is
not complete CommonMark/GFM. This legacy `Project` API does not implement math,
Mermaid, footnotes, front matter, tables, links, images or structural editing;
use the newer lossless syntax/semantic APIs below for their declared previews.

Preparation borrows a DirectWrite factory synchronously and owns its resulting
layout with WIL. Font/monospace families, locale (including DirectWrite
default empty locale), reading direction, size and width are caller settings; brush/color/transform/clip/target remain caller owned. Invalid public
projection/style/font input or DirectWrite failure retains the previous matching
projection and geometry. `Clear()` retires geometry, increments generation and
preserves the separate document/history. Draw accepts a replacement device's
caller-owned target without retaining it. Draw performs raster work: never call
it from allocation-free embedded composition. The retained preview uses the
host cached-surface preparation/composition boundary.

Rich arrows, deletion, UIA character commands and mouse hit stops use the shared
Unicode 17.0.0 default extended grapheme rules. Hangul, Indic conjuncts, contextual
emoji ZWJ and regional-indicator sequences are covered by all 766 original
conformance vectors at every UTF-16 offset. Prepared stops and password mask
indices use a forward walker with no C++ heap requests. A single arrow step,
caret snap or UIA character expansion starts that walker at the nearest preceding
position where the rules always break, so it reads about one element rather than
the text before the caret; long regional-indicator runs and emoji ZWJ chains are
the cases that read further back. Font glyph clusters
still belong to DirectWrite; explicit ACP caret/range geometry remains available
inside an element for text services. [Pinned data and regeneration](../ThirdParty/Unicode/README.md)
are kept in the repository. Logical grapheme support does not establish visual
bidi/word navigation or physical IME/AT behavior. This core supplies no TSF/IME/UIA,
clipboard, file persistence, retained theme/DPI invalidation or viewport scheduler.
The standalone prototype still owns those demonstration-host responsibilities.

`PreparedLayout::DeletionRange(position, backwards)` uses the prepared grapheme
stops to return a display interval. Both deletion directions enclose a complete
grapheme when an explicit ACP lies inside it. Exact-boundary deletion keeps the
usual preceding/following behavior; empty edges yield empty intervals. Invalid
positions or retired layout are reported by `TryDeletionRange`. Rich keyboard deletion maps this interval
back to source. Explicit noncollapsed source selections retain their exact
scalar/CRLF meaning, and undo restores the original source and caret ACP.

`Caret(position)` places a caret at a soft wrap at the start of the following
visual line. `Caret(position, CaretAffinity::Upstream)` places it at the end of
the preceding line instead; at every other position, including a hard line
break and the text's end, both affinities return the same geometry. The editor
keeps this visual choice beside its source selection: `End`, a click past a
line's end and a vertical move that lands on a line's trailing edge choose
`Upstream`, so `End` on a wrapped line shows the caret at that line's end, and
`Home`, `End` and vertical movement continue from the line the caret is drawn
on. Any other selection change, edit or document change returns to the default.
The affinity changes only where the caret is drawn and the caret bounds the text
service receives; it never changes the source model, the ACPs that text services
and UI Automation see, or undo history.

Bulk UIA character movement uses bounded forward traversal, with overflow-safe
INT_MIN/INT_MAX handling and actual signed counts. It adds no C++ heap work or
mutable index. This command improvement is separate from Default frame timing
and does not clear the performance hold.

Tests span the document, Markdown and layout suites under [Tests/Controls](../Tests/Controls), including Controls.Tests.RichTextEditor, Controls.Tests.RichTextInput and Controls.Tests.RichTextAccessibility; shared semantic/resource cases also run in the Embedded suite under [Tests/Embedded](../Tests/Embedded). They retain the
prototype's randomized/history/codec/projection/real-DirectWrite scenarios and
add cross-piece Unicode/CRLF oracles, slice/failure/no-op contracts, font changes,
invalid projection retirement and actual drawing on two separate WARP devices.
This does not replace native/embedded retained-editor, IME, AT or large-file tests.

The migration is source-coordinated within one module; no C++ ownership crosses
plugin ABIs. The earlier source-coordinated addition was API 4; the current failure-policy migration is API 5
and remains unqualified. Consume a qualified exact clean pin via the normal
[props/targets](../Build/DxUi.Consumer.targets); no sibling cpp enumeration.

Historical source-bound runs are retained in [the qualification history](../Measurements/RichText/2026-11-01-usage-history.md). They do not qualify a later source revision.

At the earlier bounded preparation checkpoint, the follow-through removed redundant source correlation
when trusted snapshot change metadata is already available, and avoids indexing
discarded old children for a full replacement. Read-spy and parser identity/event
budget tests and focused x64 Debug/native/embedded qualification pass. Source ownership
copies, line scans and complete incremental preparation remain separate work.
`Document::ReplaceWholeText` also localizes notifying
RichTextEditor service commits, sharing unchanged pieces while recording one
undo transaction. It reuses transient Unicode/CRLF boundary comparison. Focused
x64 Debug model/adapter/native/embedded, observed failure and controlled C++
storage checks pass. Complete incremental preparation, retained source-edit
integration, final profiles and frame-performance acceptance remain separate.
`PreparedProjection` is the supporting v0 line-block preparation service. Call
`Prepare(snapshot, revision, mode)` on the preparation owner, then use `ToDisplay`,
`ToSource` or immutable `Blocks()` with document-wide source/display prefixes.
Block `content` uses local offsets and revision zero; the service's `Revision()`
and `Mode()` describe the published document. Unchanged outer blocks stay shared;
adjacent equal physical lines may share one local payload. `DisplayText()` is an
explicit flat copy. `LastPreparation()` counts rebuilt/reused block slots and
widened source units, not parser calls or elapsed-time acceptance.

Updates use tracked source intervals widened to physical lines and neighbors.
Mode/reset/missing ancestry falls back to complete bounded preparation. The
prefix index remains linear in line count. All new state is staged before one
publication; failure leaves the prior revision, payload identities and mapping
intact. `Clear()` releases its state and rejects content/mapping queries until
prepared again. This helper still uses v0 syntax. Its original qualification
preceded the guarded geometry integration below and provides no shared host
scheduling. No complete Markdown claim follows.
Historical source-bound runs are retained in [the qualification history](../Measurements/RichText/2026-11-01-usage-history.md). They do not qualify a later source revision.

The retained editor prepares bounded geometry updates.
`PreparedDocumentLayout` joins source-line projections into chunks targeting
1,024 source units and caps the published document at 128 chunks. Unchanged
chunks reuse immutable DirectWrite layouts after source edits; source and geometry
publish together only after preparation succeeds. `Invalidate()` rejects stale
queries while retaining bounded reuse state. `Clear()` releases that graph.
Drawing remains owner-thread raster preparation and visits only visible chunks;
embedded composition keeps using its cached surface. `Clone()` creates an
independent projection service while sharing immutable block payloads; clearing
or preparing the clone does not change the original. Full shared scheduling,
complete Markdown/extensions and platform/performance acceptance remain pending.

The implementation reserves one of its 128 geometry slots for a canonical whole-layout
compatibility cache. Each chunk is laid out at its own origin and placed at the sum
of the heights of the chunks before it; carets, hit tests, selection rectangles and
drawing add that offset. Line tops follow the exact sum of the line heights (within 1/64 DIP
below 2^17 DIP), where one whole layout drifts slightly through single-precision accumulation. An
unchanged chunk is reused wherever it moves, so typing or pressing Enter re-lays at
most the chunks that contain the edit. An explicit line-height multiplier, in Source
and Rich alike, uses the same chunks, spaced with the whole document's largest font
size. An empty displayed suffix retains whole geometry to preserve terminal-font
behavior. The editor names its viewport while it prepares: chunks it shows (plus one
viewport of overscan) are laid first and painted before any off-screen chunk is laid,
whether the document is new, reflowed or edited. Until the rest is laid the editor's
geometry is not current: caret, selection, find, scrolling, UI Automation and text-input
rectangles wait as for any pending preparation, and the first visible line keeps its place.
Long documents can differ from one whole layout by a device pixel where that layout's own
single-precision line tops have drifted.
`UsesWholeGeometry()`, `UsesWholeRaster()` and the separate whole-layout preparation,
reuse and source-unit statistics make that work visible. Prefix indexing remains
linear in line count. Positioned lines pass all three x64 profiles and ARM64
cross-builds. The original height/pixel failures stay preserved; no oracle
or performance threshold is relaxed to accept the new cache.

Historical source-bound runs are retained in [the qualification history](../Measurements/RichText/2026-11-01-usage-history.md). They do not qualify a later source revision.

The cooperative core exposes `BeginPreparation`,
`AdvancePreparation` and `CancelPreparation`; synchronous `Prepare` drains those
phases for direct core users. The control uses shared host turns, never an input/
geometry callback drain. An embedded pending turn returns S_FALSE with
`NeedsPreparation()` true; process the next wakeup before composing or publishing
geometry. Source typing, history and IME remain available while glyph work waits.

Hiding a native window or making either client dimension zero cancels retained
content, even if the shaping width stays unchanged. Show/restore prepares again
without losing source, selection or undo history. Native swap-chain ownership
and WM_SETREDRAW handling stay with the host.

The default owner advance permits four SDK layouts and 4,096 block/placement
steps. A physical paragraph/whole SDK call and the bounded v0 projection pass
remain indivisible. Logical commands without current geometry may project source
without DirectWrite. No hard input latency, large-document or resumable full
parser claim follows. All ordinary x64 Debug/Release/ASan suites and all six build profiles pass; native ARM64 runtime and physical IME/AT remain separate.

Parser design references requested for the complete engine:

- [MD4C](https://github.com/mity/md4c/tree/60e8065cfccd5d7ac561115f9a9bfbdf811f5cc9)
  uses block/span/text callbacks and offers a Windows UTF-16 build. Borrow its
  parsing/rendering separation and explicit callback handling. Callback abort
  is not resumable pause; complete-document parsing still needs scheduling and
  cancellation. Current-head claims are separate from release-0.5.2 and our
  pinned conformance corpora.
- [Discount](https://github.com/Orc/discount/tree/0cc4fef6b7ccdc19a8e64ef73aa21596b47c335b)
  separates input, compilation and document generation, with explicit dialect/
  feature flags. Use that separation to inform selectable profiles; its legacy
  Markdown compatibility is not a strict CommonMark/GFM oracle.
- [cmark-gfm](https://github.com/github/cmark-gfm/tree/27d942c8b0a62d192f616e5bf3578f4b6a89e180)
  exposes an AST, source positions, input feed/finish and extension interfaces.
  Use these to inform semantic nodes, extension boundaries and independent
  tests. Feed/finish alone does not establish resumable edit reflow or bounded
  CPU time.

These are design inferences from pinned public README/API/license snapshots.
No parser implementation/dependency is adopted. The owned editor still needs
lossless anchors, explicit UTF-8/UTF-16 mappings where applicable, the accepted
extensions and full corpus qualification. An HTML output renderer or private
Microsoft engine does not replace the owned Unicode control.

The [cooperative preparation record](../Measurements/RichText/README.md) retains native/build/pixel/fault/resource evidence, all original failed/interrupted attempts and pinned parser references. This closes the scheduling component; the full engine and original frame-performance HOLD remain open.

## Owned lossless Markdown preparation

Malformed inline HTML and repeated failed table/link candidates have bounded
scan work. Unterminated HTML uses four final-terminator facts per leaf; repeated
invalid table delimiters do not re-flatten the growing paragraph. Bare link
destinations support up to 32 balanced parenthesis levels; deeper destinations
stay literal, preserving their complete source. Ordinary `foo(and(bar))` links
remain supported. These are logical work/capacity bounds, not timing guarantees.

`DxUi/MarkdownSyntax.h` starts the owned parser independently of the v0 renderer.
It retains exact Unicode source, root block ranges, a container/leaf tree and an
independent complete lexical partition. Since API revision 6 the source is a
`TextSequence` and each collection a `RecordSequence` (`DxUi/RichRecords.h`):
records come back by value with absolute offsets and indices (keep a copy or the
index, never the address of an element), their strings are views borrowed from
the parse, and `SliceInBlock(range)` reads a record's own
range in place while `Slice(range, buffer)` reads any range (see
[upgrade](upgrade.md#markdown-syntax-records-read-on-demand)). A parse stores its
source and records per top-level block, and a parse after an edit shares, by
pointer, every block the edit cannot change with the parse before it; a range is
one stored piece exactly when it lies in one root block, so `Slice` returns a view
there and assembles in the caller's buffer across blocks. Inside the library only
the command planner assembles such ranges (into storage it owns, valid while it
lives); every non-throwing command admission reads units in place and cannot
assemble. The index over N stored blocks keeps at most ceil(N / 32) + 1 leaves
of up to 64 blocks and a root of one 64-byte entry per leaf, so an edit rewrites
one or two leaves and the root: a few KiB on `FX8` (the 24 KiB per keystroke is
committed for `FX8`), but about 67 KiB on the most adversarial document at the
cap (65,528 blank lines, 1,024 leaves). A block keeps its parse's text buffer only
when it uses at least half of it, so the text a publication keeps alive is at
most twice its live text plus the text of its last full parse. Block recognition covers nested/lazy
quotes and lists, tight/loose and empty items, headings, thematic breaks,
indented/fenced code, seven HTML forms and multiline reference definitions. Original
delimiters, trivia, unknown constructs, mixed line endings and entity spellings
are preserved. The parser accepts raw NUL and supplies a replacement lexical
value; the editor Document, UTF-8 codecs and text services retain counted NUL as exact source; CF_UNICODETEXT cannot represent it and copy/cut refuses such selections.

The three grammar targets are CommonMark0312, Gfm029 and RichMarkdown. They are
versioned grammar keys. The bounded base parser and specified GFM extensions pass
the original semantic corpora; RichMarkdown also provides the bounded opt-in extensions described below. Lexical
candidates include all 2,125 semicolon-terminated named references, bounded numeric
references and ASCII punctuation escapes. A candidate inside code/HTML cannot be
rendered by decoding it in isolation; use the resolved inline forest described
below. `LexemeSourceAnchor` expresses leading/trailing source affinity when one
reference expands to several UTF-16 units. It does not replace model edit-boundary
checks or provide generated-object/footnote semantic anchors.

In a GFM table cell, an escaped pipe is one displayed character whose inline
source range includes both the backslash and the pipe, including inside code spans.
Angle-autolink recognition stops at the first forbidden whitespace, control, or
nested angle opener, so repeated rejected prefixes do not rescan the remaining leaf.
Each non-final table cell contributes a generated tab after its content even when
that content ends in an HTML line break; a trailing break in a paragraph does not
generate an additional line.

RichMarkdown additionally enables `==highlight==`, `^superscript^`,
`~subscript~` and `++inserted++`; `~~strike~~` remains GFM strikethrough.
These can be selected individually using the RichMarkdown extension flags; use
`MarkdownExtensions::All` for the earlier GFM-only mask or `RichAll` for all
defaults. CommonMark and GFM do not admit the extra bits. Scripts use the same
prepared typography as supported native HTML scripts. An unsupported drawing
target retains the owning leaf as exact source and retries after resource change.
Mixed paragraphs such as `x^2^ 😀` and `<sup>2</sup> 😀` use their native script presentation when the supplied
target supports color glyphs. The preparation records target capability before releasing its staging raster.
Legacy targets keep the exact source fallback for the affected color/script paragraph; ordinary noncolor
scripts continue to render. An unexpected native capability-query error preserves the last complete geometry
and is reported as a checked preparation failure.
The [source-bound script packet](../Measurements/ScriptColorPreparation_2026-11-06/README.md)
records native target checks and local functional qualification. Physical input,
platform and paired-performance acceptance retain their separate scope.

RichMarkdown also enables bounded `[[target]]`, `[[target|alias]]` and
`![[target]]` wiki objects. Link activation passes the unresolved target,
rendered label and `wiki` flag to `SetOnLinkActivated`; it never follows a wiki
fragment internally. Embeds publish `RichImageSourceKind::WikiTarget` requests
whose `Source()` is the exact target and whose `FilePath()` is empty. The
application resolves those requests and supplies pixels. Code/HTML/math keep
precedence; nested brackets, escapes, multiple separators and multiline or
oversized targets stay literal. `MarkdownExtensions::All` disables wiki syntax;
`RichAll` includes it. No vault lookup, networking or page creation is implicit.

Two further RichMarkdown features are explicitly opt-in. Pass
`RichAll | DefinitionLists | Abbreviations` to `MarkdownParser::Begin`, or to
`RichTextEditor::SetMarkdownAnalysisExtensions` after selecting RichMarkdown.
A plain term followed by up to 16 `: description` lines becomes a native
definition list; descriptions support single-line Markdown inline formatting.
Terms inside lists/footers retain their inherited marker. Callout headers own the
outer marker once, while body continuations and nested lists keep their own scope.
HTML, cross-line owners and forms exceeding per-line or aggregate capacity
remain ordinary Markdown. A top-level single-line `*[HTML]: Hyper Text Markup Language`
defines an exact case-sensitive ASCII word and its authored hover/UIA help. Up to
128 declarations are recognized; duplicate, malformed and oversized forms stay
ordinary Markdown. In a manuscript the word is also recognized in text that holds a
citation or a figure reference. Hidden declarations retain F2 source editing, and changing
the mask preserves same-source in-flight image requests. These bounded projections retain the complete raw source and
history; they are not a general definition-list or abbreviation grammar.
Switching profile resets an explicit editor extension mask.

Use opt-in analysis in either retained host:

```cpp
editor->SetMarkdownAnalysisProfile(DxUi::RichText::MarkdownProfile::CommonMark0312);
// Continue the host's ordinary preparation turns. This query never drains them.
if (auto syntax = editor->GetMarkdownSyntax())
{
    auto exactSource = syntax->Source(); // A TextSequence: borrow while retaining syntax.
    auto rootBlocks  = syntax->Blocks(); // Record sequences, held by value.
    auto nodes       = syntax->Nodes();  // nodes[0] is the document root.
    auto documentIdentity = syntax->DocumentIdentity();
    // A node's own range lies in one top-level block: read it in place.
    auto firstBlock = nodes[0].firstChild != DxUi::RichText::MarkdownNoNode
                          ? syntax->SliceInBlock(nodes[nodes[0].firstChild].block.source)
                          : std::wstring_view{};
}
// Optional analysis can be disabled without editing source or history.
editor->SetMarkdownAnalysisProfile(std::nullopt);
```

`MarkdownParser` is also usable without a control. Begin owns/validates bounded
source; Advance resumes stored scanning cursors with an operation budget (default
4,096). Zero budget does nothing. Cancellation and failed staging retain a prior
published result; a current control getter rejects obsolete revision/profile
results immediately. Held revisions remain immutable after edits or detachment.
No worker, timer, graphics resource or additional HWND is created. Begin's copy,
validation and same-source comparisons remain indivisible, and operation budgets
bound scanning steps. The parser admits up to `Document::MaximumUnits`.

Prefer the `Begin(SourceSnapshot, revision, profile)` overload when maintaining
an edited document. The retained editor does so: tracked edit ranges distinguish
which identical paragraph was removed. Node identities are scoped to one parser
until Clear and reconciled under compatible parent identities. Generated missing
table cells may share empty ranges; each consumes one prior identity in traversal
order, retaining distinct IDs across unrelated edits and undo/redo. String Begin uses
common-prefix/suffix mapping; deleted/reclassified/reparented nodes may acquire
new IDs, and no unbounded syntax history is retained. An edit reparses from the
top-level block that encloses it (unchanged blocks before it count only when an
unchanged blank line or a closed front-matter fence ends them) to the first
unchanged top-level block the new parse reaches with no container, paragraph,
fence or table still open; every other top-level block is the previous parse's own block, shared with its inline content
and identities and not copied, and front
matter is validated again only when its envelope may have changed. The result is
always identical to parsing the new text from scratch; a change to a link reference
definition or a footnote label parses the whole text again. Per-line transitions, paragraph
finalization and tree compaction remain indivisible; step budgets are not hard
latency guarantees.
`BlockStatistics()` reports deterministic prefix inspection and container closure
counts. Prefix lookahead uses bounded thresholds and line metadata; lazy lines
share a deferred accepted container end. These counters support regression tests
and do not measure complete CPU time. Node identity is a logical handle, not a
cache-validity or geometry-generation key; also check the source revision/profile.

HTML blocks remain exact opaque source. A later semantic stage will map an
explicit safe subset to our native renderer. No browser DOM, script execution,
event handler execution or automatic remote loading is introduced. Unsupported
HTML remains editable source. Analysis alone retains the v0 preview; the explicit
semantic rendering option uses the bounded native HTML policy below.

The native tests preserve all 652 CommonMark and 672 GFM original example inputs
and check all named entity values against independently transcribed standard data.
The independent M3 semantic checks described below additionally compare every
original expected HTML output. Later sections cover implemented semantic editing,
footnote presentation, metadata validation and bounded native math/diagram rendering. Full profile and final-source platform/performance qualification remain open.
Pinned inputs, attribution and offline generators are described in
[ThirdParty/Markdown](../ThirdParty/Markdown/README.md). The control catalog,
styles and existing gallery example remain unchanged; embedded exact-pixel tests
compare the same preview with optional analysis disabled and enabled.

The [parser-stage qualification](../Measurements/RichText/README.md) retains all 57 ordinary x64 suite receipts, six root builds, 324 exact rendering pairs, complete parser failure traces/storage measurements and the original failed fixture. Full grammar/HTML conformance, semantic rendering/editing, extensions and the original platform/performance gates remain open.

The [M2 block-tree qualification](../Measurements/RichText/README.md)
adds 568 independent pinned block-structure/code-content/ordered-start expectations,
conservative snapshot-based node IDs and native/embedded grammar/Unicode edge tests.
All 57 ordinary x64 scope obligations, six root builds, eight isolated failure
probes and 324 exact raster pairs pass. It retains the original failures and the
MSVC Debug proxy-allocation fix. That historical packet does not qualify later
inline/GFM work, semantic rendering/editing or physical/platform/performance gates.

## Resolved inlines and GFM extensions (M3)

The owned parser now resolves emphasis/strong, code spans, escapes/entities,
inline and global reference links, images, URI/email autolinks, raw HTML and
line breaks. GFM options add tables with cell alignment, task metadata, two-tilde
strike, extended autolinks and tagfilter metadata. The source always stays exact.
Analysis alone retains the v0 native formatted renderer. The explicit semantic
rendering preview described below consumes the resolved document separately.

```cpp
using namespace DxUi::RichText;
MarkdownParser parser;
parser.Begin(L"~~text~~ and [reference]\n\n[reference]: /local\n", 1,
             MarkdownProfile::Gfm029); // All specified GFM extensions by default.
// Call again on a later owner turn if preparation is still pending.
parser.Advance(4096);
if (auto syntax = parser.Published(); !parser.HasPendingPreparation() && syntax)
{
    const auto& inlines = syntax->Inlines();
    // Each leaf's firstInline roots a dense firstChild/nextSibling forest.
    // Semantic values and raw enclosures are not source/display editing maps.
}
```

An optional fourth Begin argument selects `MarkdownExtensions` explicitly.
CommonMark defaults to None and rejects GFM options; Gfm029 defaults to All and
RichMarkdown defaults to RichAll. Request identity includes the options. RichMarkdown adds leading
metadata envelopes and footnote syntax/binding. Closed envelopes receive the bounded
[YAML/TOML validation](#leading-metadata-envelopes); native layout services render the documented
[math and diagram subsets](#native-in-document-mathematics-and-broader-diagrams).
Published inline indices belong to
one revision; stable block IDs do not validate reference-dependent semantics.
Reference edits re-resolve links even when the referring paragraph is unchanged.

Values decode ordinary escapes/entities. Code stays literal; semantic HTML uses
the explicit validated native subset below with whole-leaf literal fallback.
Extended autolinks retain their own literal entity/backslash spelling. Unicode
17 full default case folding resolves labels without normalization or OS locale
dependence. ASCII label whitespace, P versus P/S punctuation and inline declaration
rules preserve the requested dialect. Table cells unescape pipes before inlines.
Immutable syntax exposes task state; the editor's source-command API performs checkbox edits.
Opaque Html values
carry sorted `filteredHtmlOpeners`, pointing to '<' values filtered by GFM.
This metadata is not sanitization or a browser preview API.

The independent conformance test compares all 652 CommonMark and 672 original
GFM expected HTML vectors, including each example's extension flags and both
task vectors marked disabled by the original harness. Nine printed GFM examples
flatten directly nested redundant strong tags; the test serializer preserves
that output convention while the syntax retains every wrapper/source delimiter.
Original standards and expected values are unchanged. Directed core/native/
embedded tests also cover Unicode and profile boundaries, global reference
edit/undo/redo, immutable old trees, option identity and deep iterative forests.
The [sealed M3 qualification](../Measurements/RichText/README.md)
retains 57 fresh complete ordinary x64 scope/profile runs, six root builds,
12 isolated probes, 324 exact raster pairs and full validation/format checks.
Both hosts also verify padded-cell identity across edits/undo/redo. That M3
receipt is historical. Current document/UTF-8 codecs, source maps, UIA and
text-service state retain counted NUL without truncation; clipboard Unicode
transport refuses it atomically. Software tests cover these separate boundaries.
Native TSF, physical IME and platform qualification retain their own scope;
an ARM64 cross-build does not establish native execution.

The earlier M4/M5/M6 milestones describe the implementation sequence. Current
support and bounds belong to the capability table and the
[controls contract](../Specs/UI/UI_ControlsAndLayout.md). Source admission uses
`Document::MaximumUnits` and parser staging permits 32,768 combined block/inline
records. Table padding preflights its whole width before allocation and yields
between cells. Advance budgets count operations; lookahead, stack resolution,
sorting and allocation can inspect more than one character per step and are not
wall-clock guarantees. Physical/platform and performance acceptance remain open
in the [current plan](../Specs/Plans/WIP/RemainingWork_2026-11-04.md).

## Semantic rendering preview (M4d)

```cpp
auto editor = std::make_unique<DxUi::RichTextEditor>(
    L"# Heading\n\n| left | right |\n| :--- | ---: |\n| **bold** | &amp; |\n");
editor->SetMarkdownAnalysisProfile(DxUi::RichText::MarkdownProfile::Gfm029);
editor->SetMarkdownRenderingEnabled(true);
// Give ownership to the native or embedded ControlHost as usual.
// Its preparation turns parse, build semantics and prepare native layouts.
```

The option requires an analysis profile and defaults off. Source mode always
displays raw text; clearing the profile disables semantic rendering.
`GetMarkdownRenderingStatus()` reports Disabled, Pending, Semantic or
SourceFallback. `GetSemanticDocument()` returns completed current CPU data, which
can be ready before native geometry; neither getter advances preparation.

The preview displays resolved Unicode values, styles, headings, quote/list
indentation, rules, code/image outlines and equal-width table cells with declared
alignment and RTL columns. Images show their alternative; destinations remain
inert. By default, links are underlined in inherited theme text ink; the public
presentation options above own opt-in accent ink and conditional cues. Validated native HTML
uses the policy below. Selection, composition rectangles and scrolling
use mapped source fragments. Text services and UIA still expose exact source
ACPs, including hidden Markdown and original line endings.

Admission overflow uses exact source geometry once and reports SourceFallback;
it preserves source, requested view, selection and history. A new source/profile
request can retry. In addition to `Document::MaximumUnits`, semantic admission
allows up to 4,096 native layouts (including separate marker/body layouts,
cells and caret boxes) and 32,768 elements. These are
preview bounds, not large-document latency or performance qualification.

Empty, trailing and container-only source lines have distinct prepared caret
sites. `MarkdownSyntax::EmptyLines()` exposes their exact raw source/EOL ranges,
insertion ACPs and revision-local container owners. Code-body blank lines reuse
the code layout. Empty/padded table cells retain visual affinity even when they
share the same real row-end ACP. Clicking, navigation and same-source reflow do
not modify source or add undo entries. Hidden/generated source ranges still
have no selection glyph rectangles. Empty physical-line deletion uses raw
Unicode graphemes/whole CRLF; a cell scaffold owns no token to delete.

The [source-caret qualification packet](../Measurements/RichText/README.md)
records the native/embedded scenarios, nine x64 scope passes, three ARM64 builds,
fault/resource observations and actual sample capture. The separate performance
HOLD remains open, including the retained clean-frame diagnostic warning.

List markers are measured with native no-wrap layouts. A shared maximum gutter
aligns 9./10. siblings, wrapped text and loose continuations; nested lists/tables
inherit ancestor gutters. RTL mirrors placement. Marker and body share their first
baseline; block-only items retain their existing standalone marker rows. Marker
ink stays outside source selection ownership and adds no synthetic arrow stop.
Task checkboxes use `Segoe UI Symbol` for both states, avoiding color-emoji
fallback and keeping their bullet column, hit box and text stable when toggled.
This affects owned task glyphs only; body text and list numbers keep their fonts.
The [task-alignment evidence](../Measurements/RichText/README.md)
includes source/interaction regressions, native captures, profile receipts and
the unresolved performance diagnostic.

The native HTML subset accepts balanced attribute-free b/strong/i/em/u/s/del/code/
span tags, br/br / breaks, and anchors with exactly one quoted href plus optional
quoted title. One outer p/div/h1-h6/pre wrapper is allowed in an HTML block.
References use the parser's pinned decoder; decoded tag-looking text stays text.
Inline HTML preserves Markdown inline semantics. HTML-block text preserves
normalized whitespace and treats Markdown spelling literally. Empty balanced
wrappers have a real interior raw insertion, so typing retains both tag pairs.

Unknown/active tags or attributes, CSS/class/events, malformed/unbalanced/crossed
tags, nested/sibling block wrappers, overlapping Markdown/HTML anchors, more than
32 open tags or 4,096 total tags retain the complete normalized leaf contents in
literal code ink. No valid prefix is partly hidden. This local policy can still
report Semantic; whole-document capacity failures report SourceFallback.
HTML href values allow http/https/mailto and relative/fragment/empty values after
reference decoding, with ASCII spaces/C0/C1 controls, quotes/angle brackets,
backslashes and other schemes rejected. Accepted anchors use the same explicit
link-activation intent as Markdown links: editable activation requires Ctrl,
and the application owns external navigation. The control opens no URL/resource.
Validated HTML `img` uses the same bounded caller-serviced image lifecycle as
Markdown images. HTML lists/tables and DOM/CSS recovery/layout remain outside
this subset; their Markdown counterparts retain native rendering.

The [native presentation qualification packet](../Measurements/RichText/README.md)
records the M4d.3 native/embedded tests, profile and resource checks, actual sample,
five-theme review and retained diagnostic comparison. The D4c HOLD remains open.

Source-exact structural editing and semantic UIA are described below. Footnotes, bounded native math/diagram rendering, metadata validation and native image rendering are implemented. Application metadata schemas, full TeX/Mermaid parity, remaining object editing and physical IME/AT/platform/resource/performance qualification remain separate.

Run `.build/x64/Release/DxUi.EmbeddedControls.exe --rich-text` for the current
branch's interactive semantic preview. It uses the sample application's existing
device, host loop and text-service bridge. `--rich-text --output image.png`
captures the same scene without desktop takeover. Running this sample does not update a consumer's pin.

For document-relative image and file-link paste, launch the sample with an explicit location:

```powershell
./.build/x64/Debug/DxUi.EmbeddedControls.exe --rich-text --document-path 'C:\notes\note.md'
```

This sets location metadata only; it does not load or save that Markdown file.
Copy files in Explorer, or copy one quoted absolute path, and paste in ordinary
prepared rich text. Images display through the application worker; other files
appear as underlined full-filename links. A sample without a document location
inserts absolute file URIs. These links remain inert in the current preview.

The deterministic image capture uses the same sample scene and caller-supplied
synthetic pixels, with a missing-file alternative. The independent worker test
covers real file decoding. These captures are generated offscreen by
`DxUi.EmbeddedTests.exe --capture-rich-images output.png Dark` (or `Light`).

![Actual native image sample, dark theme](images/rich-text-local-images-dark.png)

[Light theme capture](images/rich-text-local-images-light.png).

## Source-exact structural commands (M4e)

Include `DxUi/RichTextCommands.h` for the reusable Unicode command planner. It
consumes an existing current `MarkdownSyntax` and owns its replacement strings;
it never reparses, advances preparation or calls a host. A plan binds the exact
snapshot, revision, syntax and directional source selection. Apply it once
through the existing atomic source transaction. Untouched spelling and mixed
line endings remain exact; one undo/redo restores the complete original/result,
including backward selections. A stale revision stays stale after undo returns
to the same spelling. Checked planning and capacity refusals change no source,
selection or history. Unexpected C++ allocation failures take the host fatal path.
Identical and navigation-only operations add no history.

```cpp
using namespace DxUi::RichText;
MarkdownCommandRequest request;
request.command = MarkdownCommand::SetHeading;
request.headingLevel = 2;
auto status = editor->ExecuteMarkdownCommand(request);
// Changed, Unchanged, or Unavailable for an incompatible/currently pending target.
```

The retained API requires explicit semantic rendering in Rich view, an editable
control and current published analysis. `ApplyMarkdownCommand(plan)` also checks
the current syntax owner; it does not revive a plan from a replaced publication.
Composition blocks structural commands. Pending analysis never triggers an inline
parse: explicit commands report Unavailable; hardware Enter can still insert
the document's first EOL spelling, or CRLF when none exists. Source-view Enter
and Shift+Enter use the same policy. TSF imports and programmatic replacements retain exact raw
replacement semantics. Pure plans have no host binding and are also usable with
`BuildMarkdownCommand` / `ApplyMarkdownCommand(Document&, plan)`.

`RichTextEditorAppearance::softBreakPolicy` defaults to `Space`; `LineBreak`
renders soft breaks as line breaks without changing source. `enterPolicy`
defaults to `RawNewline`; `NewParagraph` inserts a blank source line with proven
container prefixes in ordinary Rich paragraphs. Lists and code keep their
continuation behavior. Shift+Enter still inserts a hard break, and Source view
and pending-analysis fallback retain raw insertion. The same Enter policy is
available on an explicit `MarkdownCommandRequest` and is part of prepared
command-state identity.

| Command family | Source behavior |
| --- | --- |
| Lists | Enter continues the owned bullet/ordered marker and padding, increments its ordinal and resets a continued task to `[ ]`. Empty items exit one level. SetList changes only selected sibling markers/tasks; None removes their own list prefixes. Existing ordered numbering is preserved unless listStart is supplied. Indent needs a previous sibling; Outdent removes one proven ancestor indentation. Continuations and child indentation move with changed marker width, including 9 to 10. Untouched siblings are never renumbered. |
| Joins | Backspace/Delete at compatible paragraph boundaries joins plain paragraphs or sibling items with one paragraph each. Delete can join a following ATX heading in the same document or quote. It removes the owned boundary and markers and inserts one space for nonempty content. At the first item, Backspace exits a list level. |
| Headings | SetHeading accepts levels 0 through 6; zero removes heading syntax. Existing ATX marker spelling/closing trivia and setext underlines are edited locally. Converting a multi-line body to ATX adds a heading marker to each affected physical content line. Empty source/container sites can start a heading. A task paragraph cannot simultaneously become an ATX heading. |
| Styles | ToggleStyle supports strong, emphasis, GFM strike and code. It unwraps an enclosing Markdown style or splits an existing style around a partial selection. New non-code styles retain existing syntax and outside whitespace; literal punctuation is escaped when the changed delimiter context would reinterpret it. Code conversion uses resolved Unicode text, chooses a sufficient backtick fence, and escapes punctuation on removal so literal code stays literal. This deliberately reserializes the affected body; untouched text and exact undo remain preserved. Cross-line code wrapping, partial multiline-code removal, images/HTML conversion, clipped nested/atomic tokens and ambiguous neighboring literal delimiters are unavailable. |
| Links | SetLink creates/updates an inert inline link with encoded Unicode metadata; RemoveLink unwraps its label without changing reference definitions. Literal URI/label punctuation is escaped where needed to preserve Unicode values and prevent automatic relinking; entity-looking autolink bytes stay literal when retargeted. A validated native HTML anchor updates only raw href/title values, preserving tag case, quote choice, attribute order and spacing. Removing it deletes only its opening/closing tags; an opening HTML-block anchor is unavailable because unlinking it would reinterpret a literal block body. The existing URI policy applies. No link activation or resource fetch is added. |
| Tasks | ToggleTask changes the actual first paragraph's checkbox state character, including when an empty marker line precedes the task paragraph. Marker spelling, indentation and EOLs survive. Multiple selected existing tasks invert independently; converting mixed items to tasks preserves existing states. Removing a following-line task is unavailable when the opening marker and continuation indentation lack one owned edit range. CommonMark without TaskLists rejects the command. Pointer press stages a plan; matching release inside the checkbox commits once. Capture/focus loss, leaving the checkbox, source/layout replacement and stale selection cancel the gesture. |
| Tables | InsertTable creates a bounded GFM scaffold at an empty site or over a selected single-line paragraph. Insert/DeleteTableRow and Insert/DeleteTableColumn preserve unaffected cell bytes, escapes, edge pipes, alignment markers and EOLs. Deleting a header promotes the next body row while retaining the separator; deleting the last row/column removes the table. SetTableCell accepts raw single-line Markdown with escaped pipes. Missing padded cells materialize only the necessary delimiters/cells. Next/PreviousTableCell retain separate native affinity at equal ACPs; Tab from the final cell appends one row. |

`MoveLineUp/Down` moves an owned sibling item or two physical lines of one paragraph.
It refuses a nested item sharing its parent's opening marker and paragraph exchanges
that would expose list/code/HTML/heading, setext/table or link-definition syntax.
Lazy container continuations cannot exchange their prefixes. Ordinary repeated-prefix
quotes and nested siblings whose parent starts on an earlier line remain movable.
Refusal preserves the complete source, selection and history.

`SetTableAlignment` changes the target column's delimiter colons without rewriting
its whitespace or hyphens. `MoveTableRowUp/Down` exchange adjacent row contents,
including a header, while retaining each line's container prefix and EOL. A
sparse row moved into the header gains empty cells; a wider row extends the
delimiter if the table remains within its limits.
`MoveTableColumnLeft/Right` exchange adjacent cell spellings and delimiter alignment
throughout the table, materializing missing cells only when required. Selection
follows moved content; boundary moves and selections outside the owned row or
cell are unavailable. These operations are one undo transaction.

For an explicit paste-as-table action, pass the clipboard's counted Unicode text
in `MarkdownCommandRequest::text`, set `command` to `InsertTable`, and select
`tableInputFormat` TSV or CSV. The first record is the header and short rows are
padded. Quoted fields support embedded delimiters, line endings and doubled
quotes. Malformed or oversized input is rejected before editing. Quoted CRLF and
CR normalize to LF in the resulting cell text. The exact prepared command state
includes both format and payload.

In Rich view, place the caret in the top-left target cell and press Ctrl+V to
paste tab-separated cells. The block must have the same number of columns on
every row and fit within the table. Pasted fields are literal text, and one Undo
restores the original cells and caret. Applications can request the same edit
through SetTableCell with a TSV or CSV input format.

Use `RichTextEditor::TrySelectTableRange(host, scope)` with
`RichTextTableSelection::Row`, `Column` or `Table` to extend the active cell
to its logical scope. The range includes header and padded cells when applicable.
The operation returns false without an editable cell in current Rich geometry.
It leaves text and undo history intact and does not request a caret reveal.

Table commands admit at most 64 columns, 256 body rows and 4,096 declared cells,
within the existing 64 Ki UTF-16 source cap. `targetCell` is an optional index in
the exact plan syntax, required to distinguish padded cells sharing an ACP.
Creating cells/rows uses the local EOL (then the document's first EOL, then CRLF).
Marker widths use parser tab columns. Transformations that would relocate owned marker tabs across stops are unavailable. Ambiguous partially consumed tabs, missing lazy container prefixes, mixed opaque
selections, incompatible/mixed list targets and invalid metadata are rejected
as a whole. A command is not a general Markdown document reformatter.
Removing a task prefix also rejects a literal label that would become a block
marker. Metadata and deletion fragment requests are bounded before staging.

In semantic Rich view, Enter continues a list or inserts a table row; Shift+Enter
inserts a raw newline. Tab/Shift+Tab first navigate cells or indent/outdent an
eligible list, otherwise the host retains ordinary focus traversal. Ctrl+B/I
toggle styles, Ctrl+Enter toggles tasks, and Ctrl+Z/Y retain transaction history.
Read-only editors leave editing chords and their Shift aliases unhandled for the
host. Select-all, copy and acknowledged navigation still work. A native composition
metadata update refreshes underlines even when its text and caret stay unchanged;
it preserves prepared command state and creates no source or selection transaction.
`SetAutoPairEnabled(true)` wraps a selection as one undo transaction. At a caret,
it avoids doubling punctuation next to word content and advances over a matching
closer without editing source. Brackets still pair after a word when the following
position is empty. Unicode neighbors and reversed selection direction are retained.
Typing a literal pipe/backslash in an empty/padded cell escapes it and uses the
focused cell's real source insertion. Visual deletion removes empty owned
Markdown/validated inline HTML wrappers only when their complete body is deleted;
code spans use their normalized visible body and exact source mapping, including
newline padding and nested container prefixes. All-space code bodies retain all
their spaces. Raw TSF/programmatic replacement does not run cleanup.

The sample toolbar exercises all these families with the same retained API.
At the M4e checkpoint, structured UIA was still pending; M4f is described below.
Extended Markdown, physical IME/AT,
native ARM64 execution, consumer adoption and the D4c performance HOLD remain
separate gates. The [M4e evidence packet](../Measurements/RichText/README.md)
records 57 ordinary x64 scope/profile passes, all three ARM64 build-only results,
allocation-failure and actual transport/client tests, the reviewed toolbar sample
and gallery, preserved failures and the unresolved performance diagnostic.

## Semantic accessibility (M4f)

The semantic opt-in also supplies native and embedded UIA structure/style. There
is no application-side replacement provider to implement. TSF and TextPattern
continue to expose exact Markdown source, including hidden delimiters and CRLF.
Heading/list/quote/link/image/task/table children provide rendered names and
source-backed structure beside that editable source interface.

Text ranges report typed weight, italic, underline, strike, heading StyleId,
nominal body/monospace font name, point size and read-only attributes. Mixed and
unsupported values use UIA's reserved values. FindAttribute searches exact raw
source in either direction and validates VARIANT types. Format units include
unformatted hidden syntax: expanding inside `**bold &fjlig;**` returns
`bold &fjlig;`, preserving the entity's original spelling. Source/v0 mode keeps
the original unsupported-Format-to-Word behavior; Paragraph/Page still promote
to Document.

RangeFromChild returns a current child's exact source interval. DocumentRange
encloses the editor and enumerates its immediate semantic children; inner ranges
enclose their innermost semantic owner. Padded cells can share an empty raw ACP
while their explicit child ranges/clones retain distinct cell identity. Table
patterns provide rows, columns, cells and column headers. Bounds come from native
prepared geometry with viewport clipping, including RTL/reflow. Links remain
inert and advertise no navigation action. Images expose their Unicode alternative.

Tasks advertise Toggle. Its action changes only the source state character,
preserves directional selection and creates one undo entry. Read-only, disabled,
active composition and pending/stale owners reject the action. Queries never
prepare content or take focus. Native foreign-thread actions use the existing
bounded host dispatch; embedded clients route through the owner's COM apartment.
Committed callbacks may retire the editor safely.

Semantic Toggle and Expand/Collapse publish state-change events from the current
successor child after preparation. Reacquire the child after the structure changes;
the peer used for the action stays retired. Native and embedded hosts share this
contract, including marshalled embedded delivery. Unchanged, refused or superseded
actions do not report a stale state. At most 128 pending action hints are admitted
per host; a full queue returns `ERROR_BUSY` before changing source or view state.

`SemanticDocument::SourceRuns()` is a prepared complete source-format partition;
`Identity()` distinguishes process-local semantic publications. The retained
`GetAcknowledgedSemanticDocument(host)` and `GetSemanticElementBounds(host, index)`
read only current prepared state. `ToggleSemanticTask(host, expected, index)`
uses the same guarded source transaction as UIA. Child providers retain weak
publication identity and the owner binding epoch, so old children cannot act on
an edited, replaced or rebound successor. Reacquire children after a semantic
structure invalidation. Pure CPU semantics may survive geometry-only changes.

Applications can localize library-generated accessibility names and help with
`RichTextEditor::SetAccessibilityLabels` (or the same setter on a standalone
`SemanticBuilder`). Construct a shared immutable `RichText::AccessibilityLabels`
from `AccessibilityTextOverride` entries keyed by `AccessibilityTextId`.
The dictionary copies the supplied text, so caller buffers can then be released.
Missing entries and a null dictionary retain the original English text.

For example, override `FootnoteName` with `L"Note {0}"`, `GoToFootnote` with
`L"Aller à la note {0}."`, or `ReturnToReference` with
`L"Note {1}, référence {0}"`. Numbered templates require each specified token once
and allow reordering. Entries must be nonempty valid UTF-16 without NUL, at most
1,024 units; `AccessibilityLabels::TryCreate` reports invalid identities, duplicates or templates without
replacing its output. The convenience constructor treats invalid input as a contract failure.
Static help entries use literal text. Pie, ER, Gantt and mind-map headers and
help, ER relationship vocabulary and missing display-math delimiters use the
same dictionary. Timeline keeps the `timeline` keyword and uses
`DirectionLeftRight` and `EnterSource` for the direction and source help.
Authored diagram labels, chart dates and values, TeX source,
link titles and image alternatives remain unchanged. Changing labels retires stale UIA
children and rebuilds semantic metadata while preserving source, selection and
undo/redo. A changed dictionary schedules preparation in embedded and native
hosts; setting the same identity does not reschedule it. Held semantic documents keep their earlier labels. Foreign UIA reads
consult immutable data without calling application code.

The bounded M4f implementation and M4 component closeout are
[functionally qualified](../Measurements/RichText/README.md):
all 57 ordinary x64 scope/profile runs, three ARM64 builds, failure/resource
probes, validation and formatting pass. Native/embedded client tests are distinct
from physical Narrator/NVDA/IME and native ARM64 acceptance. This accessibility
change alters no drawing inputs; fresh reviewed rich captures are pixel-identical
to published regions, so existing gallery assets are retained. D4c remains HOLD.

The C++-only Mermaid engine implements the bounded native profiles described below. Unsupported diagrams remain exact editable source;
no JavaScript or headless-browser helper is deployed.

## Leading metadata envelopes

The YAML and TOML parsers validate the structured front matter described here.
They belong in DxUi because RichMarkdown owns its source ranges, diagnostics and
Properties presentation. They are private implementation dependencies: libfyaml
0.9.4 for YAML and header-only tomlplusplus 3.4.0 for TOML. They add no TOML runtime
DLL or metadata syntax to the CommonMark/GFM profiles. Applications continue to
own property schemas and settings policy.

RichMarkdown analysis now recognizes a leading YAML `---` or TOML `+++` envelope,
with an optional initial BOM. Fence lines must be exact, without spaces. YAML
closes at `---` or `...`; TOML closes at `+++`. Later thematic breaks, indented
or quoted markers and markers in code retain normal Markdown interpretation.
CommonMark0312 and Gfm029 do not acquire metadata syntax.
Tracked edits at document start recognize the envelope again, even when its bytes are unchanged. Inserting
a prefix removes its metadata interpretation; deleting that prefix can make it metadata.

`MarkdownBlockKind::FrontMatter` and `MarkdownNode::frontMatterKind` identify the
source owner and language. `block.content` excludes fences; `block.source` retains
the entire envelope, comments, order, spelling and original EOLs. An incomplete
envelope extends through EOF with `block.closed == false`. No Markdown references,
headings or inline styles are extracted from metadata.
YAML accepts LF, CR and CRLF while retaining the exact original source and diagnostic ranges. TOML keeps its
own line-ending rules. The private libfyaml 0.9.4 borrowed-memory event adapter returns a checked capacity
result when its bounded native budget is refused; completed syntax reports the capacity diagnostic and retains
the exact envelope. Previous syntax stays published while its replacement is staged. Physical native
allocation failure and unexpected C++ allocation failure take the host fatal path in every configuration.
`Diagnostics()` carries a source-ranged `UnclosedFrontMatter` issue naming the
opener and final syntax node. The semantic child exposes a missing-fence
explanation through UIA HelpText; closing the envelope retires that diagnostic.
Semantic children also carry a data-only liveness revision. Source commits/reset,
service previews, presentation/profile changes and binding retirement withdraw
old children before a replacement snapshot. Pure geometry reflow may preserve
their identity. Foreign UIA reads do not dereference the control to check it.

A validated, closed envelope presents a localized collapsed Properties header.
Expand it by mouse, Ctrl+Tab/Space or UIA to see the original fence-excluding
content in subdued text; high contrast uses ordinary text. F2 opens the exact
raw envelope for source editing. Invalid, over-capacity or unclosed envelopes
remain fully literal, including their fences and diagnostics. This is presentation
only: applications own property schemas and any structured editing. Ordinary
source edits/undo/redo remain available;
Markdown style, heading, list, quote and table commands reject metadata targets. Closed TOML
content is checked against TOML 1.0.0 and reports invalid input or a nesting-
capacity refusal while preserving the entire source. YAML 1.2.2 core-schema validation
distinguishes invalid syntax, duplicate mapping
keys, unresolved aliases and explicit capacity limits. The pinned native validity
corpus covers 717 TOML and 382 single-document YAML cases; 20 multi-document YAML
streams are explicitly excluded, and two duplicate-key cases have specific
diagnostics. Historical throwing-allocation sweeps preserve the previous publication and permit retry under the
earlier implementation. They do not qualify the new [failure policy](../Specs/Core/Core_FailureHandling.md):
recovery requires checked nonthrowing refusal, while unexpected exceptions require host fatal diagnostics.
Capacity refusal remains distinct from invalid input. See the
[TOML pin](../ThirdParty/Markdown/corpora/toml-test-96fd088/README.md),
[YAML pin](../ThirdParty/Markdown/corpora/yaml-test-suite-6ad3d2c/README.md),
[native corpus test](../Tests/Controls/Controls.Tests.RichMarkdown.cpp) and
[allocation-failure sweep](../Tests/Embedded/Embedded.Tests.RichTextResources.h).
These checks do not validate decoded values or establish full YAML/TOML value
conformance. See the [source-bound evidence report](../Measurements/WipDelivery_2026-11-02/README.md)
and [shared qualification ledger](../Specs/Plans/Done/ConsumerUiQualification_2026-10-11.md)
for execution and remaining platform status.

## Footnote rendering and navigation (M5b preview)

`InsertFootnote` takes a valid raw label in `request.text`, inserts its reference
at a collapsed safe RichMarkdown caret and appends an empty top-level definition
as one undoable transaction. The caret moves to the new definition. A matching
normalized definition or existing reference is unavailable, as are terminal
unclosed fences/metadata, terminal HTML blocks, unmatched inline brackets and
an odd backslash escape immediately before the caret. Existing source and EOL
spelling are retained; the new definition uses the document's EOL policy.
Raw labels cannot end with an unpaired backslash, which would escape the generated
closing bracket. Paired backslashes and escaped brackets remain supported.

Select `MarkdownProfile::RichMarkdown` and enable semantic rendering for the
`DxUiFootnotes1` extension. CommonMark0312 and Gfm029 keep their pinned grammar.
Definitions use `[^label]: body`, with four-column body continuation. Unicode
case folding and whitespace collapse resolve labels without changing spelling.
The first definition wins; duplicate and missing labels retain ranged diagnostics.

References become atomic superscript numbers. Primary used definitions move to
root footer bodies in reachable first-reference order, with a distinct generated
backlink for every occurrence. A manuscript paper heading places each primary
definition after the section containing its first reference. Internal body lists and quotes
retain their structure. The declaration's outer container adds no bullet or gutter. Unused
and duplicate definitions keep their exact literal fallback.

### Paginated manuscript typography

`PaperLayout` can justify wrapped column prose, reserve leading alignment for a
reference section, and draw consecutive running page numbers. `PaperHeading`
supplies the title, compact byline, author details, and optional running title.
It may also supply a `citationStyle` and `references`, a table in ascending order of
key. `TrySetAppearance` returns `InvalidSource` for an unknown style, another order,
or a record with a string that is not valid UTF-16 or holds a NUL, so check text that
your application shortens: a cut inside a surrogate pair is refused.
The native layout prepares the running header and proportional line geometry
before drawing. A tall equation expands its line. Callers may synchronize two
editor projections with `TryGetScrollAnchor` and `TryApplyScrollAnchor` using
the same source revision.

Content before `PaperLayout::wideUntil` uses the full page width, and what follows reads down the columns. Put
`wideUntil` between two blocks. A callout panel that contains it closes at the width of its last content.

For local SVG bytes, `RichImage::DecodeSvg` obtains dimensions from the root size
or viewBox and uses the same restricted parser as `CreateSvg`. Spaces around a
root length are ignored. A length it cannot use, one too large for a float in pixels
included, leaves the size to the viewBox. The control still
requires the caller to enable SVG images and supply the decoded resource.

Use quote markers `[!NOTE]`, `[!INFO]`, `[!WARNING]` and `[!STOP]` for themed
panels in rich text. `[!INFORMATION]` is an alias for `[!INFO]`. The panel keeps
space around its text and its border fits inside the prepared column.

`SemanticDocument::Navigation()` and `NavigationTarget(element)` separate action
targets from display/source ownership. A reference targets the definition content;
each zero-source backlink targets its complete original marker. Use the current
acknowledged document with `NavigateSemanticElement`; stale, disabled or composing
targets refuse the action. Navigation selects and scrolls without history edits
or focus acquisition. Read-only navigation is allowed. Ctrl+click activates an
internal link, Ctrl+Enter at a reference activates its definition, and UIA exposes
Hyperlink/Invoke with the host's existing thread/publication guards. External
destinations remain inert.
Resolved references participate in the native HTML no-overlapping-anchor rule.
A conflicting `<a>` leaf remains entirely literal rather than exposing competing
actions; its footer backlink still selects the exact raw reference. Unknown
literal markers do not introduce an action or invalidate ordinary HTML styling.

Selection remains one raw anchor/caret interval. Dragging or Shift+Down from main
text into a footer can highlight disjoint fragments. Copy, keyboard deletion,
undo, TSF and UIA preserve that exact source interval. Generated backlinks add
neither raw text nor line units. UIA source enclosure accounts for moved content;
explicit `RangeFromChild` keeps its requested child identity and raw envelope.

Focused x64 Debug proof includes both retained hosts, actual clients, complete
EditorControls/Accessibility/Embedded runs, 18 independent binding/rendering
fixtures, exact line/atomic-EOL cases, source edits and observed allocation
failures. The five themed gallery tiles show numbered/styled bodies and repeated
backlinks. Keyboard traversal and guarded note-aware structural planning are implemented; final runtime/build profiles remain M5f. This preview does not close metadata, math, diagrams or performance acceptance.

## Native in-document mathematics and broader diagrams

Class-diagram direction follows the written relationship order. For `classDiagram`, `direction LR`,
`Document <|-- Markdown`, Document is left of Markdown and the hollow triangle points at Document.
The marker does not reverse the diagram. A leading triangle or diamond shortens its own connector end and
keeps the opposite node connected. Pipeline flowcharts align independent inputs near their shared
successor and give fan-in separate box attachments. A short unobstructed link uses a straight path when both
faces allow it. Longer links use the shortest available port corridor. Dense labeled joins reserve separate ports, routing
channels and label space. An unobstructed solid crossing can display a small bridge over a break in the other line.
A short feedback arrow can return through clear space beside its own branch. It uses separate
attachment points and keeps its label beside the path. When both ports align, the return can be
straight. Horizontal cyclic diagrams also look for clear lanes for longer returns and skip links.
A straight branch can place its label farther along the line to leave a neighboring path clear.
Dense joins align nearby ports when the straight route has room.
State diagrams use a compact dot for entry and a ringed dot for exit.
State and class diagrams order the nodes and long connectors together. A flowchart, with or without
subgraphs, does the same when its first layout has crossings, touches a label or is wider than a page,
and the clearer of the two layouts is shown (up to 128 boxes and links). Captions of a wide top-down
diagram are staggered so that the text stays readable at the column's width. Wrapped labels are centered.
Each incoming arrow has its own attachment point. A state can loop back on one side,
leaving its other transitions clear. A small raised arc over a gap means the two lines cross
without connecting.
`EncodeDiagramSvg` and `EncodeDiagramPng` write a transparent background. Pass a `background` color to
keep a dark-theme diagram readable on a light page (`DXUI_HAS_DIAGRAM_EXPORT_BACKGROUND`).
The rich editor fits admitted diagrams proportionately to the text column and keeps their editable source.

Math accents sit close to the visible letters with a remaining gap; dots stay visible and a wide-tilde
fallback uses a smooth wave. Nested matrices and paired delimiters use visible ink for spacing, including
gathered vector/inner-product examples. Aligned/gathered/alignat cells use display style in both inline and
display formulas. `\substack` remains a centered script-style subarray; explicit style commands still work.
Small `\left`/`\right` delimiters stay proportional to their contents; a font's subformula threshold does
not enlarge ordinary inner-product brackets. Tall matrices still request the taller native fence variants.

Styled Mermaid labels retain valid style ranges after unquoted trailing-space trimming. ER/class fan-in and
fan-out relationships reserve separate endpoint slots and measured cardinality space; unsupported or genuinely
over-capacity geometry still retains exact source. Task checkboxes replace unordered bullets and use a rounded
outline or a filled checkmark with the same layout in either state. Ordered task numbering stays visible. Subtle code language badges and line numbers use foreground text ink in all themes.

Adjacent labeled links reserve measured text space between boxes and use that corridor directly in LR/RL/TB/BT
diagrams. Branching links also reserve cross-axis room between sibling boxes. Exterior lanes provide room for
routes with occupied interior corridors. Subtle table cells have ten-DIP side insets
when space permits; inline-code chips add three DIP at each text endpoint in native layout metrics. A Subtle table's
column measurements are kept from one preparation to the next while the table's top-level block is reused unchanged:
typing outside a table or resizing the editor then does not measure its cells again (a resize lays out only the cells at
their new widths). Editing the table or changing its font, DPI, direction or presentation measures it again, and so does
a table that holds an image, a formula or a diagram, a table whose top-level block was rebuilt (another item of the list
that holds it, or the table becoming the first block of the document), and any step after a publication that was never
laid out.

Task markers use the current theme accent, with foreground ink in high contrast. Set
`RichTextEditorAppearance::strikeCompletedTasks` (or `RichText::LayoutOptions::strikeCompletedTasks`) to opt into
completed-task body strikethrough. It defaults to false, leaves nested unchecked items unchanged, and never rewrites
Markdown or changes selection, revision, history or accessibility text. Explicit `~~text~~` remains independent.
This additive API remains revision 4; rebuild the library and consumers with exact matching headers and native tools.

RichMarkdown recognizes `$...$` and `\(...\)` inside ordinary
inline leaves. Single-dollar math is single-line and requires nonspace content edges;
a closing dollar followed by a digit is currency text. Explicit `\(...\)` delimiters
permit edge whitespace and a following digit, while retaining the physical-line bound.
Escaped delimiters, code spans, other fenced/indented code and CommonMark/GFM
profiles retain their existing grammar. Closed `math` and `latex` fenced blocks
render as display-style native formulas with source-owned editing and UIA ranges;
unclosed fences and unsupported formulas preserve exact source with a diagnostic.
Paired `$$` or `\[` / `\]` delimiters on their own logical lines own display
math across blank lines. A complete line `$$x$$` also displays native math, including
inside a quote or list. Spaces and tabs after the closing pair are allowed. The body
must be nonblank and the first unescaped closing pair must end the expression's line.
An incomplete multiline display keeps its source and has a diagnostic. In prose,
`Energy $$x$$ here` stays literal, as do `\[x\]` on one line and dollar pairs in code.
Original source, delimiters, CRLF,
selection and history remain authoritative; one successful formula owns one atomic
native display position and a `SemanticRole::Math` child named with its TeX notation.

`RichMath.h` exposes the data-only `ParseMath` model. A hash-pinned KaTeX 0.16.11 symbol source supplies 411 explicit alphabetic, one-codepoint commands with native atom classes; the four vertical delimiter commands retain the paired-delimiter glyph contract. Dynamic definitions, accents, operators and spacing remain handled only by the explicit native grammar. Supported notation includes
fractions (`frac`, `dfrac`, `tfrac`), parenthesized two-row binomials (`binom`, `dbinom`, `tbinom`), indexed roots, simultaneous scripts, above/below annotations (`overset`, `underset`, `stackrel`), Greek and
operator symbols, named functions, text/operator names (including `\textbf` and
`\textit`), roman/bold/italic and blackboard, script, Fraktur, sans-serif and
monospace alphabets, accents, scalable paired delimiters, matrices, cases,
aligned and gathered rows. Matrix and substack rows use `\\` or `\cr` and matrix cells use `&`; shorter rows
are padded with empty cells to the widest row, within the total-cell limit. User macros, packages, file input, evaluation and full LaTeX
compatibility are unsupported. Rejection retains the complete literal equation with
a source-ranged diagnostic, rather than drawing a misleading partial expression.
Native preparation preserves the reason for a local refusal: geometry capacity
reports `MathCapacity`, while unsupported syntax or native operations report
`UnsupportedMath`. The exact equation stays editable and neighboring rich
content stays prepared. Changing typography or the view can retry a geometry
refusal; idle preparation does not retry an unchanged key. Held semantic
documents retain their original diagnostics after later publications.
Alphabet mapping covers ASCII letters; blackboard, sans-serif and monospace also
map ASCII digits, while other characters are preserved. A prepared text leaf may
hold up to twice the authored source-unit limit to allow surrogate-pair alphabet
expansion; the authored source limit itself is unchanged.

The bounded native profile records atom classes, font styles, script style and
operator limit policy in its typed model. Variables are italic by default; numbers,
text groups and named operators are upright. Binary atoms at unary positions use
ordinary spacing. The `\ldots` command is an Inner atom; a literal ellipsis
retains its ordinary character class. Explicit math atom wrappers, display/text/script declarations,
`limits`/`nolimits`, starred `operatorname`, sized `big`/`Big`/`bigg`/`Bigg` delimiters,
and `tilde`/`widetilde` are admitted. Escaped `\|` produces a double vertical bar
as an ordinary atom and as a scalable or sized delimiter. Paired and sized
delimiters also accept `\lparen`, `\rparen`, `\lt`, `\gt`, `/`, `\backslash` and
single or double up, down and up-down arrows.
Text groups collapse source whitespace and remove grouping braces while retaining escaped literal braces. Matrix rows may
have a trailing separator; gathered rows have one column and cases at most two.
`\boldsymbol` and `\bm` request bold while retaining the current math slant;
`\mathnormal` restores default math weight and per-atom slant inside its argument.
Inside an admitted math envelope, `align`, `align*` and `split` use aligned-row
geometry; `gather`, `gather*`, `equation` and `equation*` use centered one-column
geometry. Equation forms admit one row. These bounded aliases do not add numbering.
`\substack{...}` provides up to 64 centered one-column rows, including inside
operator scripts; a trailing row separator is accepted.
`\not` admits ungrouped single relation glyphs `= < > ≤ ≥ ∈ ∋ ⊂ ⊃ ⊆ ⊇ ∼ ≡ ≈ ∣ ∥`
and substitutes their Unicode negations; other operands retain exact source.
Group-level `\over` and `\atop` produce ruled and ruleless fractions respectively; `\choose`, `\brace` and `\brack` produce two-row parenthesized, braced and bracketed forms. Each group permits one infix operator and nested groups have independent operators. `array` accepts 1–64 explicitly ordered `l`, `c` and `r` columns, pads short rows, and stages single solid or dashed vertical `|`/`:` and horizontal `\hline`/`\hdashline` rules; repeated separator rules or excess columns preserve source. Dashed staging is bounded to 128 segments per rule and 32,768 staged lines per formula. Hat accents retain a triangular vector fallback when a usable font variant is unavailable. Dot and double-dot accents use filled circular marks. Single italic-glyph accents use the shaped glyph logical center and half its bounded font italic correction; compound bases retain box-centered positioning. The native accent subset stages over/under left, right and bidirectional arrows, over-harpoons, double right arrows and line segments with end bars. It also provides `check`, `widecheck`, `breve`, `acute`, `grave`, `mathring`, `underbar` and `utilde` with staged bounded geometry. `overbrace`, `underbrace`, `overgroup` and `undergroup` stage bounded outlines and place scripts above/below the body. The extensible `xrightarrow`, `xleftarrow`, `xleftrightarrow`, double-arrow variants, hook and double-headed arrows, opposing arrows, single and paired harpoons, `xmapsto` and `xlongequal` size their staged shafts to the wider label and accept the optional lower label. `genfrac` supports native single-character fences, default or explicit nonnegative rule dimensions and the four TeX style selectors. `above` accepts the same explicit dimension. `LayoutOptions::mathAbsoluteUnitScale` defaults to 1 for standalone semantic layout; the editor supplies its zoom so `pt` scales with presentation while `em` and `ex` follow font size. Dimensions use `pt` (up to 64) or `em`/`ex` (up to 4); unsupported units and negative or excessive values retain source. `genfrac` accepts native delimiter commands in unbraced positions; `above` accepts a braced dimension. Display `align`, `alignat`, `gather` and `equation` environments accept one text `tag` or `tag*` per row, stage labels independently and anchor them at the containing box trailing edge; duplicate row tags, nested row tags and inline tagged formulas retain source. `nonumber` and `notag` are consumed without geometry because this profile does not synthesize equation numbers; explicit tags remain independent. `alignat`, `alignat*` and `alignedat` accept 1–32 explicitly declared column pairs and do not add automatic inter-column gaps. `subarray` accepts a single left or centered column in script style; `darray` uses display-style cells with the bounded array column and rule grammar. `rcases` places the brace on the right, while `dcases` and `drcases` use display-style cell contents; all cases forms retain at most two columns. `textup`, `textmd` and `textnormal` groups reset inherited italic, weight or both, respectively; text family, weight and shape commands may nest within bounded text groups. `cfrac` uses display style and a bounded numerator strut; optional explicit alignment is not admitted. The six starred matrix families accept optional `[l]`, `[c]` or `[r]` alignment, preserving their respective fences and source. Matrix and substack double-backslash row separators accept an optional nonnegative spacing dimension using the same bounded pt/em/ex policy; point spacing follows the absolute-unit scale. Invalid or unsupported spacing and spacing after `\cr` retain source. Flat text groups and colored text admit single-scalar TeX text accents as Unicode base-plus-combining sequences; malformed or multi-scalar accent arguments retain source. `textsf` and `texttt` use the configured body and code font families, respectively, including in colored text; `textrm` returns to the mathematical family and `emph` toggles inherited italic style. Scoped legacy math font switches `bf`, `it`, `rm`, `sf`, `tt` and `cal` are accepted; `bold`, `frak` and `Bbb` each style one argument. `mathscr` admits uppercase Latin letters using a distinct, verified system Segoe Script face; if the face or its alphabet is unavailable the formula retains exact source. Its native shape and metrics approximate, rather than reproduce, the pinned KaTeX script font. Text-family commands nested under alphabet-remapping switches retain source until their precedence is supported. `pmb` retains the original font and stages a small offset text overprint, including colored text, with ink bounds included in preparation. Unsupported commands remain local exact source. This is a named native profile,
not a claim of all KaTeX functions or identical TeX font metrics. Prepared math reads bounded OpenType MATH italic corrections, selects adequate precomposed vertical delimiter variants, and assembles up to 32 distinct part records and 64 total compatible vertical glyph parts per delimiter, with 512 per formula when the selected mathematical face supplies them. Assembly connector overlap follows the [OpenType MATH format](https://learn.microsoft.com/en-us/typography/opentype/spec/math); part origins whose ink metrics do not match their advance within two design units use vector fallback. Missing, truncated, oversized or unavailable font data also uses vector fallback. For `\widehat`, `\widetilde` and `\vec`, bounded horizontal variants or assemblies are used when their metrics fit the reserved accent envelope; missing, malformed or incompatible data retains vector fallback. Validated OpenType Device-table deltas for the supported math constants and italic corrections are applied at the formula ppem and converted from pixels to DIP using the effective DPI. Missing or malformed records fall back to the unadjusted design value; variable-font VariationIndex corrections remain unsupported. The at-most-4-MiB MATH snapshot and glyph-indexed lookup data are shared within one geometry generation; painting performs no font-table reads.
Font lookup and glyph-query HRESULT failures remain retryable; only a known
unsupported font operation or absent/invalid font data uses the vector fallback.
ASCII minus and asterisk use mathematical operator glyphs, tilde supplies spacing,
and successive primes are raised as one superscript. A second explicit superscript
on the same atom remains source with a diagnostic. Formula preparation uses the enclosing run's effective body, code or
heading font size with the shared 1.15 math scale; the caret at a formula edge
follows its text line.

Script and fraction gap constraints use staged DirectWrite ink bounds for text,
same-baseline rows and transparent styles, with positioned ink unions for nested
fractions and ordinary scripts. Decorated constructions and limits retain
conservative box bounds. Measurement and placement share the same staged shifts;
paint performs no font queries.
Flattening the bounded syntax uses an explicit preparation stack, preserving
the same source-order boxes and inherited style without recursive native frames.

`LayoutOptions::mathFontFamily` selects the mathematical family independently of
body and code text; it defaults to Cambria Math. The retained appearance's
`mathFontFamily` override is empty by default and preserves that choice. Math
shaping uses the layout/host locale, shares text formats by exact size and style
within one preparation generation, and retains em/stroke fallback for missing
MATH data. Changing family or locale rebuilds mathematical geometry; width-only
reflow can reuse it. Font names follow the other families' 255-unit UTF-16 limit.

Image-capable semantic advances also honor
`LayoutWorkBudget::maximumUploadBytes` (4 MiB by default, minimum four bytes).
Larger images copy pixel tiles over several turns and publish only when complete.
Duplicate placements share the completed bitmap. `LayoutAdvance::uploadedBytes`
and the editor's `lastAdvanceUploadBytes` report transferred pixel bytes. Bitmap
allocation remains indivisible and bounded by image capacity; no elapsed-time
guarantee is implied. Text-only/v0 preparation ignores this image budget.
`DebugGetState().activeStage` identifies pending Markdown, semantic, image,
geometry, code-ink, source-ink or source-guide work. Optional overlay fallback
dirtiness is reported separately from a ready content frame.
`lastAdvanceImageWork` counts image candidates actually visited in the last
owner turn, including rejected candidates, independently of geometry block steps.

Editing outside a formula, diagram or image does not prepare it again: the next
geometry carries each prepared object whose content and inputs are unchanged (the
formula's source, mode and font size; the diagram's source; the same decoded
image and raster size) from the current one, including when blocks are inserted
before it, so typing uploads no image bytes. Editing inside an object, or a
change of font, DPI, locale, direction, raster target or device, prepares the
objects that read it again. A deleted object is released when the edited
geometry is published. The keys are in the
[contract](../Specs/UI/UI_ControlsAndLayout.md#prepared-objects-across-edits).

Limits are 16,384 source units, 4,096 staging/syntax nodes, 64 parsed nesting
levels, 64 rows/columns and 1,024 cells per formula including generated padding.
Math nodes, graph nodes/edges/groups and image placements share 32,768 records
and 128 admitted native objects per document. Excess notation keeps exact source
with a capacity diagnostic. The bounded data-only AST permits up to 130 levels
to include group rows and script wrappers around those parsed nesting levels.
Preparation shapes at most one mathematical leaf per SDK-layout event. Cached
DirectWrite glyphs and line geometry draw in the owner's target with caller brushes;
no filesystem, worker, font downloads or allocation occurs in drawing. Reflow and
device replacement regenerate prepared geometry without changing source.

Every rejected formula has its own Math element, accessible explanation and exact
source diagnostic; rejection cannot overwrite its enclosing link's title or destination.
A persistent native geometry-capacity failure falls back only the affected formula
or complete Mermaid fence, including its original container prefixes and EOLs.
Other semantic content stays rich. The presentation rejection key includes immutable
syntax, width, direction, host typography/resource generation, binding and local
appearance geometry revision. Repeated idle preparation does not retry the same
rejection; changing a key retries it. Allocation exhaustion and transient SDK/device
errors are separate failures and cannot become permanent syntax rejections.

The native Mermaid engine additionally accepts a bounded `stateDiagram` /
`stateDiagram-v2` profile: direction, simple declarations/quoted aliases,
`[*]` initial/final states, explicit `state Name <<choice>>` diamonds and `<<fork>>` / `<<join>>` bars perpendicular to graph direction, transitions with colon labels and state descriptions. Pseudostate labels are not admitted.
The first nonempty state description replaces the implicit ID label. Later quoted
or colon descriptions append in source order; empty descriptions keep the current label.
The bounded `classDiagram` profile accepts direction, simple class declarations,
colon members and bounded multiline `class Name { ... }` member blocks, directed/undirected associations and inheritance (`<|--`, `--|>`). Blocks require a standalone closing brace; nested blocks and markup retain exact source with a diagnostic. Nonempty, non-nested generic arguments such as `List~int~` display as `List<int>`; malformed and nested forms retain source.
One alphabetic `<<annotation>>` per existing class is accepted on a separate line
or inside its block and displayed as `«annotation»` above the class name; repeated,
nonalphabetic or undefined-class annotations retain source.
Quoted `note "text"` and `note for Name "text"` provide standalone and attached
class notes. Simple `namespace Name { ... }` groups can nest four levels; IDs
remain globally unique and overlapping groups retain source with a diagnostic.
State/class layouts use the deterministic native graph router; members are plain
multiline node labels. Inheritance uses a hollow triangle without a line through its
interior. Flowchart stadiums use capsule outlines and shape-aware connection ports;
`{{label}}` hexagons preserve their six-sided outlines and enclose their labels;
`[[label]]` subroutines retain their inset vertical rules and label clearance;
grouped/chained endpoints expand into bounded Cartesian edge products in source order. Flowchart edges support dotted `-.->` / `-.-`, thick `==>` / `===`, and invisible `~~~` layout constraints. Visible solid, dotted and thick edges accept bounded plain inline text (for example `A -- text --> B`, `A -. text .-> B`, `A == text ==> B`); quotes and pipe characters within that text, and invisible edge labels, remain unsupported.
Visible links can request up to 16 minimum ranks by adding dashes, dots or equals
signs, including after inline edge text. Forward links constrain the DAG ranking;
back edges and self-loops do not. Requests outside the link or 256-rank bounds
retain source with a capacity diagnostic.
Flowchart node and edge labels decode Mermaid decimal and named `#...;`
references through the pinned Markdown reference table and accept `<br>`, `<br/>`
and `<br />` line breaks. Attribute-free, properly nested `<b>`, `<strong>`,
`<i>`, `<em>`, `<u>`, `<s>` and `<span>` pairs provide bounded native text
styling. Other HTML, attributes and unsupported references retain source.
Plain hashes, comparison characters and ordinary `fa:` substrings remain text;
actual Font Awesome icon markers still retain the original diagram as source.
This is not
Mermaid coordinate compatibility. Advanced composite-state syntax, nested class generics,
other stereotypes, unsupported styling and interaction directives remain exact
fenced source. Families outside the documented bounded flowchart, state, class,
sequence, pie, ER, Gantt, mind map and Timeline profiles remain exact source as well.
Unsupported shape productions retain the complete fence instead of becoming plain
rectangle or rounded labels. Source-provenance rules remain unchanged.

Aligned rows alternate right-aligned left operands and left-aligned right operands at each ampersand pair. Cases use left-aligned expression/condition columns (at most two); ordinary matrices center their columns. Gathered rows have one column. Geometry tests compare the actual cached glyph positions consumed by drawing.

Over-capacity notation conservatively retains the remaining physical inline line (display notation: logical leaf) as literal source with a diagnostic. This prevents nested Markdown interpretation and bounds repeated failed delimiter scans. The consumer inspector uses MathMaximumSourceUnits and clears rather than accepting an oversized value.

`SetOnLinkActivated` receives external link intents without opening anything in the
library. Ctrl+click, Ctrl+Enter and UIA Invoke share this route, including read-only
editors. The callback borrows destination/title text from a retained immutable
publication and may retire the editor. Local fragments resolve heading IDs using
Unicode reference folding, spaces as hyphens and ASCII punctuation removal
(except `_` and `-`); repeated IDs gain source-ordered numeric suffixes. `#` moves
to source start. Unresolved or malformed UTF-8 fragments leave selection unchanged.

`GetScrollInfo` reports current prepared offset, viewport height and document
height. `SetScrollOffsetDip` clamps a finite owner-thread request without changing
source, selection, undo history or focus. Read-only views allow scrolling.
Opening or closing a disclosure keeps its summary at the same viewport position
and reuses compatible geometry outside the changed block. It does not move the
caret or publish a selection-change event.
`SetOnScrollChanged` observes committed offsets, including caret reveal during
preparation; no-op offsets are silent. Observers may replace themselves, scroll
again or retire the editor. `showVerticalScrollbar` reserves a theme-colored
vertical lane (on the left for RTL) and enables thumb dragging and page clicks.
It defaults to false for existing layouts. Wheel input bubbles at either edge.
Geometry getters and drawing only read the offset; caret reveal runs during
owner preparation.

Attribute-free `<sup>` and `<sub>` use smaller text on a raised or lowered
baseline, preserving exact source, editing and selection. They can contain
ordinary nested text styles and links; conflicting nested scripts and embedded
images or math remain literal. Color fonts require a compatible color-glyph
target; unavailable support retains the entire affected HTML leaf as source.

RichMarkdown recognizes GitHub-style quote headings such as `> [!NOTE]` and
Obsidian-style `> [!tip]- Title` as callouts. Fourteen documented kinds use a
native bold heading, icon and theme-accent bar; `+` and `-` enable an initially
open or closed disclosure. Click the title, use Ctrl+Tab then Space, or use UIA
ExpandCollapse to change a foldable callout. Only plain titles are admitted;
unknown kinds, malformed headings and formatted titles remain ordinary quotes.
Source, selection and undo history are preserved. CommonMark and GFM do not
change their quote behavior.

A complete HTML block with `<details>` (or `<details open>`) and a nonempty
first-child `<summary>` presents a native disclosure. Click the summary, use
Ctrl+Tab then Space, or use UIA ExpandCollapse to reveal or hide its body.
The bounded form permits native inline text styles in the summary and ordinary
inline HTML in the body; links and images in the summary, nested block wrappers,
other attributes and malformed markup stay literal. The state belongs to the
view and preserves source, selection and undo history. Up to 4,096 changed block
states are retained and a full source replacement clears them.

Balanced HTML-block `<p>` and `<div>` wrappers accept one quoted `align`
attribute with `left`, `center` or `right`; physical alignment is preserved in
left-to-right and right-to-left text. Unsupported values, duplicate attributes
and other attributes keep the complete HTML leaf as editable literal source.

The native HTML presentation also hides complete `<!-- ... -->` comments,
without interpreting their bodies, and accepts `kbd` as monospace text and `ins`
as underlined inserted text. Attribute-free `mark` retains a theme surface,
including nested emphasis; high contrast outlines the range. Source view, source selection and clipboard copy
retain every original character. Other unsupported HTML remains literal for the
complete leaf; no DOM or script execution is involved.
Quoted `img src` with optional quoted `alt` and `title` uses the same atomic
alternative, base path, cancellation, resource bounds and caller-owned completion
as Markdown images. Remote images still require explicit opt-in. Unknown
attributes and unsupported source schemes keep the complete leaf as exact source.
Standalone attribute-free `hr` / `hr/` uses the same native horizontal rule as a
Markdown thematic break. Inline, attributed and closing forms remain literal.

`SetZoom` and `GetZoom` expose font scale in `.25..4`; Ctrl+wheel, Ctrl+Plus/Minus
and Ctrl+zero use the same presentation setting. Effective font sizes remain
within `1..512` DIP. Source, selection, history and focus are preserved.
Zoom retains the first visible prepared source line, including across multiple
zoom changes before preparation. Explicit caret navigation still reveals the new
caret; a replacement document cannot inherit the previous document's scroll anchor.
`sourceMonospace` selects the code family for Source view, and `tabStopDip`
sets an explicit tab interval independently of typed indentation. Both remain
optional; existing Source view typography is preserved by default.
The bounded `gantt` profile draws up to 32 dated tasks on a shared day scale,
with optional title and sections. The axis shows ISO dates at measured intervals, and each bar starts and
ends on the same day scale. Tasks use an ISO start and either a positive whole-day duration or an ISO end,
with half-open intervals and a 366-day chart limit. Dependencies, task IDs, status tags and other unsupported syntax retain
the exact source with a diagnostic.

The bounded `timeline` profile draws one column for each period, from left to right
in source order. Periods can be words or dates. Equal dates keep separate columns.
Use a second colon or a continuation line for another event in the same column.
Each section heading spans its own columns, and long labels wrap. Use `<br>` to
choose a line break.

```mermaid
timeline
    title Field notes
    section Survey
    April : Measure : Photograph
          : Record observations
    April : Revisit<br>the site
    section Review
    May : Compare results
```

A Timeline supports one optional leading title, up to 16 sections, 32 periods
and 128 events in total. Each period needs an event. A continuation needs a
preceding event in the same section. Unsupported markup, empty sections,
direction overrides and over-limit diagrams retain the exact fence with a diagnostic.

The bounded `erDiagram` profile renders named entities, plain attribute blocks,
solid/dotted relationships, labels and standard one/optional/many endpoint
multiplicities as native bars, circles and crow's feet. Unsupported forms retain
their complete source with a diagnostic.

The bounded `pie` profile renders up to 16 unique quoted plain labels and nonnegative
decimal values, with optional title and `showData`. Values have at most 15 integer
digits and two fractional digits and require a positive total. Sectors follow
source order clockwise; an ordered legend matches the theme-derived shades. Invalid
or unsupported forms retain exact source with a diagnostic.

The bounded `sequenceDiagram` profile supports ordered implicit participants,
`participant` and stick-figure `actor` declarations with plain `as` aliases,
filled-head `->>` / `-->>`, open-head `-)` / `--)`, unheaded `->` / `-->`
and self-message loops. Plain `Note left of A: text`, `Note right of A: text`
and `Note over A,B: text` frames retain timeline order. Bare `autonumber` starts
at one and counts messages, excluding notes. Accessibility includes aliases,
notes and numbers; the complete authored fence remains exact and editable.
Custom number arguments, activations, loops, creation/destruction, directives
and other excluded forms retain the full source with a diagnostic.
Directionless `flowchart` and `graph` headers default to top-to-bottom layout.

Default diagram connections, arrowheads, lifelines and outlines use readable
foreground ink, including in Subtle and high contrast. Decorative Markdown borders
remain separate; supported authored colors retain their contrast checks.

```mermaid
sequenceDiagram
actor Writer as Notebook author
participant App as Draft editor
autonumber
Note left of Writer: Draft ready
Writer->App: Save draft
Note over Writer,App: One exact document
App-->Writer: Saved
Note right of App: Keep revision
```

The bounded `mindmap` profile draws one root and up to 127 descendants with
space-indented levels through depth eight. Plain, rectangular, rounded and
circular labels are supported. Each branch goes to the less crowded side of the
root. Single children line up with their parents and siblings share a rounded
fork. Unsupported icons, shapes or indentation preserve the complete source
with a diagnostic.

Vertical flowcharts keep short returns close to their endpoints when an open
lane exists. Shared ports can align with a decision directly below them.
Moving focus to a toolbar and back preserves the editor's scroll position.

Flowchart node styles support `stroke-width:1px` through `3px`,
`stroke-dasharray:5 5` or `0`, bold/normal weight, italic/normal style, and
`fill`, `stroke`, or `color` using opaque `#RGB` or `#RRGGBB` colors. Use
`style ID`, a named `classDef` with `class ID name` or `ID:::name`, or
`classDef default`; definitions may follow their use. Lists of identifiers and
classes are supported. `linkStyle N` or `linkStyle default` applies width, dash
and stroke to existing edges. An edge is stroked as one path through its bends, so a
dashed edge's pattern runs on around a corner and a thick edge is joined there.
Author colors are used only when their text and
outline contrast is sufficient. High contrast and selection use theme colors.
High contrast also overrides author colors in recorded SVG and PNG drawings.
Translucent or separately shaded surfaces also retain theme colors when their
backdrop is not known to the prepared color context.
Unsupported properties and colors preserve source with a diagnostic.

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

State diagrams admit nested `state ID { ... }` composites and
`state "title" as ID { ... }` composites under the same 16-container and
four-level limits as flowchart groups. Initial and final `[*]` pseudostates are
scoped to the enclosing composite, so separate regions do not share a terminal.
Composite boxes, titles and membership are rendered and included in the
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
The final collision check includes orthogonal routes and edge captions crossing
a note. Such a layout retains exact source instead of publishing partial geometry;
notes with clear routes remain rendered.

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

A published SemanticDocument provides Headings() for source-ordered outline entries
and ResolveHeadingFragment() for the same fragment targets used by the editor.
Since API revision 6 its records (`Elements()`, `Paragraphs()`, `Headings()`,
`Navigation()`, `Diagnostics()`, `Runs()`, `SourceRuns()`) are `RecordSequence`
values read on demand, element and heading strings are views borrowed from the
publication, and `Map()` is a `SemanticDisplayMap` whose display text is a
`TextSequence`: read a range with `DisplayText(range, buffer)` and the source
through `Syntax()->Source()` (see
[upgrade](upgrade.md#semantic-document-records-and-display-map-read-on-demand)).
A publication keeps its records, display text and spans as one immutable block per top-level block, shared with the
publications before and after it, and a record or a string view it hands out stays valid while you hold the publication
(or, for a parse, the `MarkdownSyntax`): hold the `std::shared_ptr`, not a pointer into it, and read records through the
sequences, by value. A record read costs more than an array element (in Release on the 65,280-unit `FX8` document about
48 ns per element in order, 6 ns per display unit, 76 ns per display-to-source and 264 ns per source-to-display query):
read in order through one sequence or iterator you keep for the loop, which remembers its block, rather than calling
`Elements()` again for each read, which searches the block index every time; the publication itself keeps no reading
position, so a held publication is read from any thread. A keystroke's cost grows with the top-level block that encloses it, not with the document: the parse
reads a window from that block to the first one it can stop at, and the build rebuilds the edited block. On the `FX8`
typing fixture (a 7,936-unit and a 65,280-unit document) a one-character insert or an Enter press builds only the edited
block, copies no element and no display unit, copies at most 24 KiB into the publication and at most 24 KiB beyond the
blocks it parses again, and parses a window of blocks, not the document. The 24 KiB is committed for `FX8`; at the
editor's cap the index that every edit rewrites grows with the number of blocks (68 to 71 KB per insert for about 65,500
one-line blocks). A keystroke in one large block costs in proportion to that block: in the last item of one list of 3,001
items (52,900 units) it parses the whole list, about 12 to 16 ms in Release. An edit that changes a link reference
definition, a footnote label or the spelling of a footnote reference parses and builds the whole document, and so does
the first open: a keystroke in a definition of a document of 15,000 one-letter paragraphs takes about 40 ms in Release,
and about 5 ms on the 65,280-unit `FX8` document with three definitions. These figures hold whether or not a definition
is followed by text in its paragraph ([receipt](../Measurements/PerformanceAndMotion_2026-11-13/W7.1/README.md), section 8).
`TryBuildHeadingTableOfContents()` returns Markdown links without changing the document and reports capacity
refusal at the display-unit limit without replacing its output.

## Mirrored read-only preview and scroll synchronization

An application can pair an editable RichTextEditor with a separate read-only
RichTextEditor in its chosen split pane. Configure the preview's Markdown profile,
semantic presentation and resource policy explicitly, then mirror each committed
source change on the owner thread. Capture the editable editor's Snapshot and
use SynchronizeReadOnlySourceSnapshot only while the destination is read-only
Source view; if it returns false, or the preview uses semantic view, copy the
snapshot text with SetText. SetText resets the preview's local history; never use
it to mirror back into the editable editor. The immutable snapshot keeps the
captured source stable while an update is queued. Drop queued updates when a
newer source revision or a replaced control supersedes them.

For source-position synchronization, register SetOnScrollChanged on the active
pane. Once both panes have prepared their current source, obtain the active pane's
GetVisibleSourceRange(host) and pass its first source offset to the other pane's
ScrollSourceRangeIntoView(host, first, first, true). The method preserves focus,
selection and history. Use an application-owned reentrancy guard around the
programmatic scroll to avoid callbacks echoing between panes; coalesce rapid
notifications and check control/host lifetime and a matching application source revision before
applying a queued request. A missing visible range or a false scroll result can mean unavailable geometry,
a detached or disabled target, or an invalid boundary. Retain only the newest
request and retry when host preparation or binding changes; do not spin. Snapshot
identity is shared only after successful synchronization; SetText creates a
distinct revision, so track the mirrored source revision in application state. Offset alignment is approximate because wrapping,
hidden syntax, collapsed content and inline objects differ between views. The
application chooses which pane drives synchronization and how to handle those
ambiguous positions; no proportional pixel offset is assumed.

### Application-owned shortcode insertion

Emoji shortcode expansion is an application insertion policy, not a Markdown
parser extension. Source containing `:smile:` remains literal until the application
chooses to replace it. An application may keep its own pinned, bounded shortcode
table and opt into expansion at insertion time. It captures the editor's
`Snapshot()`, `Revision()` and `GetSelection()` on the owner thread, checks its
own focus, read-only and composition policy, and resolves only an admitted
shortcode to valid UTF-16. Before committing it rechecks control lifetime,
focus and selection, then calls `TryApplySourceEdits` with that exact snapshot and
revision, one source-range replacement and the desired post-edit selection.
The edit ranges must be valid source boundaries and the replacement storage must
remain alive through the synchronous call. `TryApplySourceEdits` returns `SourceResult::Stale` for a stale snapshot or revision; applications must separately guard selection and their
own asynchronous lookup/ownership state. A changed or invalid context is
left untouched. The resulting source contains the chosen Unicode text, and the
existing edit transaction owns undo; no parser-level shortcode table or display
transformation is implied.

### Authored image presentation

Standalone RichMarkdown images may use an immediately adjacent bounded suffix:

```markdown
![map](map.png){width=48 height=40 align=center caption="Map overview"}
```

Dimensions are optional integer DIPs (1–4096), alignment is left/center/right,
and an optional plain caption is explicit; it excludes quotes, backslashes, control characters and closing braces. One dimension preserves intrinsic
aspect ratio. Unsupported or malformed suffixes stay literal, and CommonMark and
GFM keep this spelling literal. The image and suffix form one atomic source owner;
the caption is generated display text anchored to its authored source and F2
edits the full image syntax. It is not an authored title or separate source edit.
Native HTML `img` supports quoted `width` and `height`; standalone images also
admit `align` and `data-caption` under the same bounds. Unsupported HTML leaves
remain literal. Image preparation and caption shaping use existing owner budgets;
this does not fetch, decode, or draw resources outside the established pipeline.
