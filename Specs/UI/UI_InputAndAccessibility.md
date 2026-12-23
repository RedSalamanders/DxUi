# Input and accessibility

The [failure policy](../Core/Core_FailureHandling.md) governs C++ callbacks, allocation and ABI containment.
Expected refusals use explicit nonthrowing results. Unexpected exceptions require host fatal diagnostics and
termination. API 5 implements this routing; final qualification remains tracked in the linked migration plan.

Selection-to-block insertion preserves source ACP boundaries and selection direction in Rich and Source
views. It declines during active composition or an uncommitted text-service preview, and in read-only or
disabled state, without consuming the preview or adding history. A successful explicit Insert action applies
one source transaction and one text notification; menu/toolbar transport retains selection and focus ownership.

## Paste format preference

The owner decision of 5 November 2026 defines the default format policy below. Capability claims and
source-bound acceptance remain owned by [the active plan](../Plans/WIP/RemainingWork_2026-11-04.md).

- When both Unicode text and a bitmap are available, default paste prefers text. Applications may explicitly
  opt into image-first priority. Declined image handling preserves source and selection; current clipboard
  ownership, stale-request and one-transaction rules continue to apply.

## Current input contract

RichTextEditor layout retirement MUST NOT itself request a caret reveal. Explicit
selection/edit/navigation transitions retain their reveal behavior. A disclosure
change preserves the viewport and selection, emits no selection-change notification,
and retains compatible geometry for unaffected blocks. View-only reflow, including
zoom, preserves the first visible prepared source line and its relative vertical
position when no caret reveal is pending. One bounded source-revision/binding anchor
survives successive appearance changes until preparation; explicit scrolling or a
new caret intent supersedes it, and a replacement source/binding cannot consume it.
Without current prepared geometry, reflow retains the offset and clamps it to the
new extent. Composition only consumes the prepared result and performs no anchoring.

Source-region editing permits natural navigation and edits across a previous active interval. Grapheme and
word Backspace/Delete may cross its edges in one source transaction. The former presentation retires on a
crossing edit or outside selection; ordinary rich navigation resumes at the current caret. Multiline code
indentation uses parser-owned content starts and preserves quote/list prefixes, Unicode, terminators, oriented
selection and history. The older proposal to contain every edit inside one region is superseded.

Network image permission also covers UNC paths, `//host/...`, authority-bearing file URLs and relative images
under a UNC base. They produce separately classified `NetworkFile` requests only after opt-in, with an empty
local-only `FilePath()` accessor. Revocation cancels their jobs and pixels immediately. Applications own any
transport, permission and unsupported-location refusal; lexical classification grants no network access.

TextField, editable ComboBox and RichTextEditor preserve a buffered UTF-16 lead across `VK_PACKET` and bare
modifier transitions. They publish the matched scalar once and retain one-step Undo/Redo. Editing/navigation,
focus loss, text replacement, read-only transitions and non-trail character input keep cancelling a pending lead.
Native key/character messages and supplied-device dispatch obey the same rule without taking desktop focus.

Read-only RichTextEditor editing chords MUST remain unhandled so the host can route them: Ctrl+X/V/Z/Y/B/I,
Ctrl+Shift+V/Z, Shift+Insert/Delete and the editing fallback of Ctrl+Enter. They change no source, selection,
history or logical focus and emit no edit/selection notifications. Select-all, copy and navigation remain
available, including acknowledged link/footnote activation and closing an in-place source view.

Native imports whose source and selection are unchanged MUST still invalidate prepared composition and
conversion overlay geometry. The host owns that metadata independently of document revisions. Schedule
preparation and redraw while retaining prepared command availability, source/history and selection semantics;
do not synthesize selection-change notifications for a metadata-only update.
With unchanged source, extent, theme and device, an overlay-only refresh MUST reuse source-layout geometry.

RichTextEditor local-fragment links expose Invoke and support Ctrl+click or Ctrl+Enter at the
source caret. External links expose Invoke only while an activation handler is registered. A current, enabled, non-composing semantic publication is required;
read-only editors permit navigation. External destinations invoke
`SetOnLinkActivated` with borrowed immutable source/destination/title data. DxUi
does not launch a process or access a destination. Callback retirement is safe.
Local `#` fragments navigate to heading content without editing history or taking
focus. Heading IDs use Unicode reference folding, space-to-hyphen conversion,
ASCII punctuation removal except hyphen/underscore, and source-ordered `-1`, `-2`
collision suffixes; empty IDs use `section`. URI escapes decode as strict UTF-8;
malformed escapes or unresolved headings refuse atomically. `#` targets source
start. Navigation preserves source and current requested view.

Lossless Markdown analysis is preparation metadata. Enabling or changing its
grammar target must preserve the existing RichTextEditor source ACP contract,
Unicode source transactions, history, composition and source UIA text. Parser
queries and UIA/TSF geometry queries never advance parsing. While source analysis
or geometry is pending, current glyph bounds remain unavailable; a previous
acknowledged embedded text snapshot must never acquire unrelated current glyph
bounds. The opt-in semantic accessibility contract below adds source-backed
structure/style after coherent preparation. RichText source and its counted
text-service/UIA transport preserve U+0000; unpaired surrogates remain invalid.
This does not change other controls or null-terminated clipboard formats.
Opt-in native HTML and hanging marker presentation preserve that same source
contract. Markdown/HTML links retain source-backed destination/title metadata;
clicking places a caret and double-clicking selects source text. Neither action
navigates or creates a text/history transaction. Explicit link activation follows
the caller-owned callback/local-fragment policy above. Validated tag/attribute ranges
have no source glyph rectangles but remain searchable/selectable raw TextPattern
text. HTML references and br tags are atomic visual source tokens; TSF imports
still use exact raw ACPs. An empty balanced HTML leaf has a real insertion between
its opening/closing tags, with no generated text or virtual ACP in the model.
Unicode preview/cancel/commit, one undo/redo, hide/reflow and stale-result rejection
apply identically in native and embedded hosts. Equal-ACP affinity remains valid
for padded cells; ordinary marker boundaries must not add invisible arrow stops
or move a logical Left forward/Right backward. Structured link/HTML children,
style attributes and task actions follow the semantic accessibility contract below.
Document/node identities are syntax handles, not UTF-16 ACPs or semantic editing
anchors. The retained editor supplies SourceSnapshot ancestry when preparing a
new block tree, including edits among equal paragraphs. UIA/TSF continues to expose
exact source; block analysis never silently substitutes native rich-text ranges.

Rich editor link decoration is presentation state. UIA `UnderlineStyle` MUST
report the currently rendered underline for every source-format run, including
hover/caret opt-in, explicit `<u>` style and high-contrast override. Changing
decoration MUST retain Hyperlink children, names, destinations and inert action
semantics. UIA font families/sizes MUST reflect explicit appearance overrides
and heading scale. Source mode continues to expose exact raw text without
inventing semantic styles. Queries read captured owner-published state and never
perform layout, take focus or retain a consumer callback.

Source decorations MAY opt into generic, highlight, spelling-error or
grammar-error annotation metadata. `None` is the default and exposes no
annotation. Only a current semantic publication with ready decoration geometry
publishes annotation peers, `AnnotationTypes`, `AnnotationObjects` and
TextPattern2 `RangeFromAnnotation`. Peers MUST retain exact source ranges,
localized type names, an editor target and a raw-view parent; they MUST NOT add
TextPattern text or appear as embedded-object children. Format units split at
every annotation boundary. Type attributes compare distinct type sets, while
object attributes compare identities: adjacent same-kind annotations can retain
one type while their objects vary. Type search and queries read bounded prepared
coverage runs; they MUST NOT reparse, lay out or scan source-format runs against
every annotation. Source edits retire annotations. Replacement of exposed
annotation metadata retires old peers even at the same source revision;
paint-only decoration changes MUST preserve unrelated semantic peers. Pending
or capacity-exceeded geometry exposes no annotation peers. UIA actions and
queries neither take focus nor alter source, selection or history.

`SetOnSelectionChanged` publishes owner-thread source-selection state from the
same canonical path as keyboard, native text/TSF, UIA and programmatic selection.
It changes neither source nor history. Unchanged source revision, endpoints and
gesture state are silent; callbacks may replace themselves, change selection
reentrantly or retire the editor. Notification state MUST publish before invocation so those changes cannot
replay an older event. Standard callback failures retain committed selection;
allocation failure is fatal at the native callback boundary.
For a notifying source transaction with both `SetOnTextChanged` and
`SetOnSelectionChanged` registered, the editor first synchronizes native text
input and internal selection state, invokes the text callback for the committed
source, then publishes the final selection if the original editor, host binding
and source revision remain current. The text callback may clear or replace
itself without suppressing that transaction's selection notification. A nested
source edit, rebind, detach or retirement supersedes the outer selection event;
the outer transaction MUST NOT publish stale selection state. This ordering lets
the consumer derive document facts from committed source before receiving the
selection notification. Selection-only changes and non-notifying TSF preview,
cancellation and selection imports retain their immediate selection callback. A
non-notifying text-service preview or cancellation that changes the source
revision publishes selection state even when its anchor, caret and gesture state
are unchanged; reimporting the same source revision and selection is silent and retains any still-matching prepared command state. Such
transient notifications never become committed text or history events;
`SetText` remains silent for the text callback.
`IsSelectionGestureActive` identifies pointer selection/press updates. Consumers
may hide transient selection UI and return immediately while it is true.
Hiding or disabling the editor during a selection gesture MUST synchronously publish its inactive state; later capture cleanup MUST NOT duplicate that notification. Matching pointer release or capture cancellation MUST publish a final inactive
gesture notification even when the source endpoints did not change. No polling
timer or consumer subclass of pointer/key handlers is required.

RichTextEditor object source editing shares the authoritative full-source ACP
store. F2/UIA Invoke opens an acknowledged code/HTML/metadata leaf in place;
Esc/F2/Ctrl+Enter closes it while preserving committed history and redo. Raw
Unicode input and native/embedded previews/cancellation rebase one opaque
physical-line envelope. Entry/exit MUST refuse active composition, stale or
unprepared targets and disabled/hidden owners. Enabled read-only owners may
inspect source. UIA actions MUST retain owner-thread dispatch, embedded foreign-
thread refusal, binding/publication/epoch and lifetime guards, and MUST NOT
acquire OS focus. Presentation transitions retire old fragments immediately
even without changing source revision. Old providers cannot reappear after
reflow, detachment or restoration. Synthetic protocol coverage does not replace
the separate physical IME/assistive-technology gates.
Source-bearing leaves without a diagnostic expose source-entry help through
HelpText. An existing diagnostic explanation takes priority; finishing an
incomplete metadata fence removes that explanation and restores action help.

Status: normative intended contract
Last reviewed: 2026-10-25

RichTextEditor v0 is a bounded retained preview using ControlHost's shared native
TSF/IMM and application-bridged embedded text services. SupportsTextInput is true;
ReadTextInput publishes exact multiline Unicode Markdown source for its current
focusId/revision. Source ACPs include hidden syntax and original CRLF. Geometry
uses the same prepared source/display mapping, wrapping, scroll, flow and DPI as
painting. Hidden delimiters yield an empty rectangle list, never the viewport.
Composition previews and cancellation preserve both histories; hosts restore the
entry state before one notifying committed transaction. Rejected text/ranges are
atomic. New application edits supersede old previews. Lifetime/focus/rebinding
guards stop stale writes and outgoing notifications after editor retirement.

`RichTextEditor::ApplySourceEdits` commits a snapshot/revision-guarded source plan
through the same editable, invalidation, composition synchronization and callback
path as ReplaceSelection. All replacements publish before one source notification;
source ACPs, backward selection and UIA TextPattern2 caret retain their exact
meaning. Read-only/disabled plans do nothing. Rejected plans preserve both histories
and selection. Unchanged spelling may update selection silently without rebuilding
syntax/geometry. A callback that returns normally may have undone the whole plan, replaced source or destroyed
its editor; no subsequent stale access/notification is allowed. An unexpected callback exception instead follows
the host fatal diagnostic contract.
Native and application-bridged embedded client tests must observe complete source,
selection/caret and TextChanged after owner publication, plus one undo for the plan.

Native and embedded UIA expose the same Document, Text, Text2 and TextEdit
semantics. Source text, selection, active composition/conversion targets and
projected rectangles remain coherent with the published snapshot. Text2 uses the
actual caret end of backward selection. Visible ranges include complete wrapped
lines intersecting the viewport. Rich ranges retain bounded source offsets in
the latest published text, clamped to scalar/CRLF boundaries after replacement;
they do not track shifted text identity. Reacquire DocumentRange for the full
grown source. Endpoint-to-range movement requires a common live owner and
collapses crossing endpoints; bounded GetText preserves valid UTF-16.
Read-only permits selection; disabled actions
fail. IsReadOnly is a text attribute; unsupported attributes return UIA's reserved
unsupported value. Multiline source has no duplicate ValuePattern. Retained
providers disconnect on owner replacement. Rendered-only TextPattern text and
annotations remain future scope; semantic structure/style is specified below. Synthetic OS protocol,
real in-process UIA client and WARP tests do not close real IME/Narrator/NVDA,
physical/focus-taking or native ARM64 qualification. See the
[guide](../../docs/rich-text.md) and [plan](../Plans/Done/RichTextEditor_2026-10-17.md).

Rich caret/visible/composition/conversion ranges retain bounded metadata rather
than another full source string. The warm caret plus visible-range C++ allocation
budget is at most 4 KiB at both 32 and 65,536 source units; prepared snapshot/layout
costs and Windows/driver allocations are measured separately.

Rich source ranges implement ScrollIntoView with top/bottom painted-edge alignment
clamped to document extent, including caret and oversized ranges. Hidden-only
markers do not scroll to an offscreen anchor. Scrolling preserves selection,
source/history and focus and uses existing host invalidation/preparation. Native
foreign-thread mutations use bounded owner dispatch; embedded mutations require
the owner thread. Both disconnect after hide/root replacement and reject disabled
controls; read-only selection/scroll remains available.
Native scrolling marks the accessibility publication dirty. The next owner-thread
visible-range query MUST expose the scrolled source interval under the existing
snapshot-flush contract, without an application-forced refresh or preparation.
Live bounding rectangles alone do not establish that the published interval is
current. Foreign-thread clients retain the normal bounded owner/publication timing.
Text controls without these range actions return UIA_E_NOTSUPPORTED rather than
success without an action.

Single-selection AddToSelection unions touching/overlapping spans, or selects
from an insertion point. A degenerate add moves the insertion point. Removal
trims an edge, collapses a fully removed selection at its active caret, and ignores
degenerate/nonoverlapping spans. Existing backward direction survives. Disjoint
union or interior subtraction returns UIA_E_INVALIDOPERATION without mutation.
These operations publish TextSelectionChanged, never source/history changes.

FindText searches bounded exact source, including hidden syntax, with ordinal
Unicode comparison and forward/backward/case options. Matches respect scalar/CRLF
boundaries. RichText needles retain counted U+0000 in Source, v0 and semantic
views, independently of whether semantic geometry is available. Empty/malformed
needles and invalid unit/endpoint/length arguments
return E_INVALIDARG. Outside acknowledged semantic rendering, FindAttribute supports the uniform IsReadOnly VT_BOOL value;
unknown attributes return UIA_E_NOTSUPPORTED. No match returns S_OK with null.
Line commands use prepared wrapped source ranges rather than logical-line guesses.
Outside acknowledged semantic rendering, unsupported Format promotes to Word;
Paragraph/Page promote to Document in both modes. Character
commands use the shared Unicode 17.0.0 default extended grapheme rules, including
Hangul, Indic conjuncts, pictographic ZWJ context and regional-indicator parity.
Keyboard deletion/movement and rich mouse hit stops use the same logical
boundaries. Explicit source selections and text-service ACP geometry preserve
valid scalar/CRLF offsets inside a grapheme; this is separate from character
navigation. Full visual bidi/word navigation and physical assistive-technology
acceptance remain separate gates. Source-only presentation has no semantic children.

## Semantic rich-text accessibility

Explicit semantic Rich presentation MUST publish structure/style only with its
current source, native geometry, host binding, typography and device generation.
UIA/TSF queries never drain preparation. Pending/failing or source-mode
presentation keeps the source text interface and publishes no rich metadata.
The immutable `SemanticDocument::SourceRuns()` partitions exact raw source:
hidden syntax is Regular, decoded values keep their whole source spelling and
generated/repeated output creates no duplicate source interval. This index is
prepared once with semantic publication, including failure-atomic staging.

Text ranges support FontWeight (VT_I4), IsItalic (VT_BOOL), UnderlineStyle and
StrikethroughStyle (VT_I4), StyleId (VT_I4), FontName (VT_BSTR), FontSize (VT_R8
points), and IsReadOnly (VT_BOOL). Heading sizes/weights follow native text
styles; font names are the requested body/monospace faces, including nominal
source style for object-owned tokens rather than a generated glyph fallback.
Nonuniform attributes return UIA's reserved mixed value; unknown attributes
return its reserved unsupported value. FindAttribute requires the exact type,
searches forward/backward for the maximal matching source interval and returns
null for no match. Format expansion/movement uses the complete prepared source
partition, including hidden delimiters; counts are bounded even for INT_MIN/MAX.
Other source text/range/selection/scroll semantics remain unchanged.

Semantic elements form the actual native/application-bridged fragment tree:
headings expose Text plus HeadingLevel; quotes use Group; lists/ListItems retain
their containers; links use inert Hyperlink with destination/title help; images
use Image with a Unicode alternative; tasks use CheckBox plus Toggle. Tables
expose Table and Grid, row DataItems, and cell GridItem/TableItem providers with
column headers, dimensions and row/column coordinates, including padded cells.
Links advertise no Invoke/navigation action. Child bounds use prepared native
rectangles clipped to the text/ancestor viewport; offscreen children remain
navigable with empty bounds. Hit testing returns the innermost semantic fragment.
Keyboard focus remains on the document, with no OS focus acquisition by queries.

RangeFromChild accepts only a current descendant of the same editor and returns
its exact source interval. GetEnclosingElement returns the innermost source
owner; DocumentRange itself encloses the editor. GetChildren returns only the
intersecting immediate children, ordered by source start. Explicit child ranges
and clones retain distinct cell identity when padded cells share an empty ACP.
They add no virtual source characters. Child creation rechecks publication after
outgoing/reentrant boundaries. Child providers hold weak document identity and
the owner binding epoch, so edits, source/profile/rendering changes, root
replacement and detach/rebind cannot alias a successor. Geometry-only reflow may
retain the same logical publication and refresh its bounds. Source-identity
ranges retain the existing bounded latest-source behavior.

Toggle edits only the raw task-state character through one source transaction,
preserves directional selection, and produces one undo and committed source
notification. Live effective-disabled state rejects with ELEMENTNOTENABLED;
read-only/active composition rejects with INVALIDOPERATION. Pending or retired
semantic owners cannot commit. Native foreign-thread actions use existing
bounded owner dispatch; embedded mutations use COM owner-apartment routing and
reject direct foreign-thread execution. A returned checked native failure HRESULT
preserves the documented state; an unexpected C++ allocation exception enters
host fatal diagnostics. A committed callback may destroy/rebind the owner; no subsequent
control dereference is permitted. Semantic epoch/binding changes invalidate the
reachable structure so clients can reacquire current parts. These protocols do
not establish physical IME, Narrator/NVDA or native ARM64 acceptance.

Successful semantic Toggle and Expand/Collapse transitions MUST publish their
ToggleState or ExpandCollapseState property change from a current successor peer.
The acted peer remains retired. Native delivery uses the new publication;
embedded delivery uses the existing marshalled notification worker, never a raw
owner-apartment provider on that worker. A queued semantic property includes its
exact source revision, publication, source range and role, so unrelated children
cannot coalesce and later publications prune retired senders.

Reserve one of at most 128 scalar/weak action hints per host before mutation;
exhaustion returns ERROR_BUSY with source, selection and history unchanged. A hint
waits for bounded preparation, matches exact control lifetime and source revision,
and for disclosures also matches the surviving block identity. Refused actions,
idempotent requests, source supersession, detach/replacement or an absent successor
raise no stale state change. Hints retain no document, prepared graph or provider.
Delivery consumes the hint before outgoing callbacks and stops after reentrant
publication or disconnect. Embedded property batches retain the existing bounded
per-control budget and structure-invalidation fallback.

Collapsed Backspace/Delete at an interior ACP remove the complete containing
grapheme. An exact boundary still removes its preceding/following neighbor.
TextField (single/multiline), editable ComboBox and RichTextEditor share this
policy, including a legacy ACP between surrogate halves. Undo retains the entry
source and ACP. Explicit noncollapsed source intervals keep their original
meaning; rich ranges still require valid scalar/CRLF endpoints. Text-service
geometry and explicit selection setters do not silently snap to navigation stops.

The native host resolves the I-beam cursor over enabled TextField text content
and the RichTextEditor text viewport, including read-only text. TextField clear
and password-reveal buttons and the editor's surrounding chrome keep their
normal cursor. Embedded consumers can query the same cursor kind and supply the
appropriate platform cursor. A `ScrollPanel` answers the cursor query (`ResolveCursorKind`) with what the child its
pointer events go to answers (the captured child, else an overlay child, else the child under the pointer), asked at
that child's own position, so a `TextField`, a `Splitter` divider or a `Grid` column edge inside it shows its own
cursor, nested panels and transformed children included; its own scroll bar and empty content keep the default cursor
(`TestNativeCursorInsideScrollPanel`).

Three successive primary-button presses within the host's double-click time and
distance on the same control dispatch a triple-click. A RichTextEditor selects
the hit semantic paragraph in rich mode, or the physical source line in source
mode, without changing source or history. Native and embedded hosts apply the
same sequencing, and ScrollPanel forwards the event in content coordinates.
Controls without a triple-click override receive an ordinary third press.

A middle press in a vertically scrollable RichTextEditor begins pointer-driven
auto-scroll only when no other pointer gesture owns capture; an active primary
selection or scrollbar gesture is never overlaid or displaced. Displacement below or above the origin
controls the direction and
speed, with an eight-DIP dead zone and an 800 DIP/s maximum. A second middle
press, a primary press, Escape, loss of capture or focus, disabling, hiding or
detaching the editor ends the gesture. Ticks use the host animation clock and
bounded elapsed time; there is no control-owned timer. Embedded applications
forward middle-button events, retain native capture while requested, and drive
`AdvanceAnimation` when the view's animation request asks for it.

`BeginSourceMove` creates a source/selection/binding-guarded token for a
nonempty editable selection. `MoveSelectedSource` accepts a source-coordinate
destination outside that selection and performs one source-exact undoable
transaction, selecting the moved text. Intervening source or selection changes,
including selection changes later restored, and active composition refuse the
move. Starting another gesture, explicit cancellation, focus/capture loss and a
read-only policy change retire the token. This primitive alone does not initiate
or route an OLE drag gesture.
With `SetOnSourceDragRequested` registered, a primary press strictly inside an
editable source selection preserves it until the pointer crosses the system
drag threshold. At that point capture is released and the application receives
a live move token plus borrowed exact source text. A release before the
threshold collapses the selection normally. The application owns transport,
drop effect and cancellation, and must cancel the token if no move commits.

The application-owned `RichFileDropAdapter` also offers its receiver an
optional Unicode-text MOVE route; a file list wins when both formats are
offered. The default receiver declines text. Applications must associate the
offered data object's identity with their live gesture token before invoking
the guarded same-document move. `CreateRichTextDragData` owns at most the
document limit of valid UTF-16 with no embedded NUL, and provides
`CF_UNICODETEXT`; `CreateRichTextDragSource` reports Escape and primary-button
release to OLE. A target reporting an external MOVE may be followed by
`CompleteExternalSourceMove`, which deletes only while that token is current;
otherwise the original source is retained. The supplied embedded sample owns
registration, capture, OLE lifetime and routing, and does not infer identity
from a foreign payload.

Bulk Character movement snaps once using the existing nearest/forward-tie
policy, then walks established boundaries. Negative movement counts the bounded
prefix and visits its target ordinal. INT_MIN/INT_MAX requests return actual
signed movement without negation overflow or repeated prefix scans. Zero-count
pure helper calls preserve the clamped input offset. The command adds no index,
cache, retained text or C++ allocation; prepared layout supplies its existing
boundary index for collapsed deletion.
The [source-command qualification](../../Measurements/RichText/README.md)
records functional tests separately from the open performance and real AT gates.

Shared text-element segmentation uses a pure allocation-free forward walker,
with pinned generated property data and all original Unicode 17 GraphemeBreakTest
vectors, without exclusions. Arbitrary-caret wrappers (next, previous and nearest
snapping) recover context from an anchor rather than from the beginning: they search
backward from the caret's code point to the nearest pair that UAX #29 breaks under
every possible preceding context, then walk forward. Such a pair breaks by GB4/GB5
(Control, CR or LF on either side, except CR LF under GB3), or by GB999 when the pair
alone excludes GB6-GB8 (Hangul L/V/T/LV/LVT joins), GB9/GB9a/GB9b (right Extend, ZWJ
or SpacingMark; left Prepend), GB9c (right InCB=Consonant after InCB Extend or
Linker), GB11 (ZWJ before Extended_Pictographic) and GB12/GB13 (two regional
indicators). Offset 0 and the end are boundaries (GB1/GB2). A caret between
surrogate halves starts from the lead; unpaired halves remain single code points.
The result equals the walk from 0, so a step costs its element span; only
regional-indicator runs, pictographic ZWJ chains and Indic linker chains, whose
pairs depend on earlier context, extend the backward search across several
elements. ASCII neighbours keep their direct boundary. On 65,536 units of CJK and
emoji, a step, a snap, a `TextField` arrow key and a UIA character expansion or
single move each read at most 64 code units. Callers already walking
established boundaries use the forward service
instead of rescanning each prefix. Password masking and source/display mapping
follow these same elements. Legacy malformed UTF-16 still makes bounded progress;
the rich model rejects malformed source. See the [data provenance and generator](../../ThirdParty/Unicode/README.md).

UTF-16 character halves are
buffered outside the document and retired on selection, source, focus, host,
visibility, disabled and read-only transitions. In editable `ComboBox`, pending UTF-16 lead surrogates remain isolated from non-editable typeahead buffering and are retired on variant switches, programmatic text updates, focus loss, and history resets. AltGr text remains accepted.

Native focus transfer can synchronously re-enter activation through `WM_SETFOCUS`. A failed or superseded outer
request may retire only its own session generation, including when the newer session uses the same retained editor.
For a changed non-text logical target, native focus transfer requires a visible attached HWND and positive host
client width and height. A hidden or zero-size host retains logical focus and its notifications without moving
keyboard focus, foreground ownership or the active window. Explicit logical-only requests retain their existing
behavior. This guard does not change the same-logical-target early-return path.
Each accepted explicit logical focus request supersedes an older request. A rejected request for an unrelated
ineligible target MUST NOT advance the focus-request revision or disturb healthy current focus; a rejected request
for the current owner MUST still prune stale retained focus and native text-input state before returning.
After application or TSF callbacks, an older
setter stops before assigning, clearing or publishing focus belonging to the newer request. Unexpected exceptions
from focus callbacks enter the host fatal diagnostic path. For callbacks that return normally, the host ensures
the base focus-state acknowledgement unless a newer request has superseded the transition. An old blur still
clears the old control's acknowledged focus when a different control wins. Reset snapshots
and clears interaction observers before invoking callbacks, preserves explicit callback-selected focus, and suppresses
automatic focus restoration during the reset. Root replacement retires any focus chosen in the old tree while that
tree remains owned; callback-selected focus in the installed new tree survives. A root replacement cannot borrow a
rootless focus target from the tree it is retiring.
Retiring a native text-input cache never transfers keyboard focus. Reset and root replacement on an inactive
host preserve the other window's keyboard focus; text-service retirement has no focus-restoration option.
If a host focus notification removes its newly focused editor, the setter retires its native session, TSF document
and cached text before returning normally. An unexpected notification exception is fatal; the API must not promise
repair followed by continuation from that throw. A returned live child acknowledges lost focus.
Restoring a retiring TSF document's HWND association preserves a different document that already owns TSF focus.
If a nested activation captures an outer staged document as its previous association, unwinding the outer activation
removes that staged link so retiring the successor restores the earlier association rather than the popped document.
After the association callback, a newer host transition or a different callback-selected document takes precedence.
Nested or inner mutation failures during an active client text-store writable edit lock mark the lock aborted so `EndEdit` discards uncommitted staged state cleanly.

Implemented capabilities are listed in [capabilities.json](../../capabilities.json); requirements for pending
targets are acceptance contracts, not claims of current support.

Keyboard traversal and UI Automation use the same indexed logical-child tree, including PageHost's current page.
Outgoing transition pages are visual-only. Hidden/disabled ancestors exclude their focus subtree; UIA paths,
navigation, point hits, label lookup and action resolution retain the same logical indices, including empty slots.
Retained providers disconnect when their page/control identity leaves that tree rather than binding to a successor.
Native key-down and system-key-down messages remain unhandled when neither a control nor a host action consumes
them, so the application's window procedure and DefWindowProc retain their normal fallback behavior.

Native retained-host pumps MUST call `DispatchKeyboardMessage` after application
accelerators/TSF pretranslation and before ordinary Windows translation. For an
exact attached-HWND Return/Space key-down, it dispatches the real window procedure
once before deciding whether to produce a character. A handled command MUST NOT
produce a character for a successor editor. Unhandled text-input keys and a
handler's explicit `AllowTranslatedCharacter` permission may translate only while
the original weak owner, root and logical-focus epoch remain current. Idempotent
focus refreshes preserve ownership; focus round trips, root retirement, detach
and failed callbacks revoke it. Nested dispatch MUST NOT leak permission into an
outer route. Multiline TextField/RichTextEditor Return reserves exactly one later
character; preview/submission/default/button commands do not. Printable editor-key
suppression MUST preserve the guarded same-owner Space character permission. Unmodified Return
and Space during active native IME composition remain IME-owned: the command pump
returns false without dispatch or character translation, and retained key-down/
key-up handlers and host default/cancel actions MUST NOT receive those keys.
This applies equally to TextField and RichTextEditor. After composition ends,
ordinary Space translates and inserts exactly once into its original editor;
Return resumes its ordinary single-line/default or multiline text ownership.
Modified-key routing retains its existing policy. Foreign/child HWND messages,
system keys and IME-owned keys retain the existing path. Standalone
committed character input is unchanged. There is no queue scan, text removal,
timer, sticky suppression flag or character reinterpretation in this boundary.
`HandleMessage` without the pretranslation hook cannot establish this guarantee.

Form editors expose `LabeledBy`, `IsRequiredForForm`, `IsDataValidForForm`, textual error `ItemStatus`, description
`HelpText` and the stable field identity as `AutomationId`. A `NumericStepper` attaches these semantics to its
inner editable text provider. The visual label remains a real element with its own full name and mnemonic target;
form layout never inserts a duplicate hidden announcement. A label relationship borrows a weak lifetime identity
and resolves only to the same live, visible element in the current host snapshot. Hidden, detached, expired or
same-path replacement labels leave `LabeledBy` empty until a valid relationship is explicitly established.
Snapshot publication raises property changes for effective relationships and metadata, including removal through
visibility or ownership changes; unchanged republishing raises none. Native and embedded providers read immutable
published relationships, never a mutable raw label pointer from a client thread. Retained providers disconnect
when their element retires, and publication stops after a reentrant property notification retires its owner.
Property and text notifications recheck the semantic editor lifetime between outgoing calls; embedded publication
also checks its attached root lifetime and preparation's interaction revision. A detached retained editor or hidden
field stops the old event batch too, even while a snapshot and provider keep their own storage alive. Read-only
embedded properties still use the last published snapshot until the application's next coherent publication;
actions already return `UIA_E_ELEMENTNOTAVAILABLE` for an unavailable editor and never change its retained draft.

An editable control's `Name` comes from its explicit accessible name or its associated label, or stays empty. A
`TextField` (masked or not) or a `ComboBox` without either has an empty `Name`; its content is exposed only as
`Value` and `Text`, so typing changes `Value` and raises no `Name` change. A `Button` with a toggle state exposes
Toggle and not Invoke, since a button supports one of them but not both
([Button control type](https://learn.microsoft.com/en-us/windows/win32/winauto/uiauto-supportbuttoncontroltype));
clearing the state restores Invoke. Text-edit events follow
[UiaRaiseTextEditTextChangedEvent](https://learn.microsoft.com/en-us/windows/win32/api/uiautomationcoreapi/nf-uiautomationcoreapi-uiaraisetextedittextchangedevent):
while a composition is active, a published change of its string raises `TextEditChangeType_Composition` with only the
part that changed, and no event when only its offsets moved; the publication in which composition ends raises one
`TextEditChangeType_CompositionFinalized` with the committed string, empty when the composition was cancelled. A
window host compares `WM_GETOBJECT`'s object id as a `DWORD`, as
[WM_GETOBJECT](https://learn.microsoft.com/en-us/windows/win32/winauto/wm-getobject) requires on 64-bit Windows, so a
zero-extended `UiaRootObjectId` returns the root provider. A window host's accessibility target is found through its
window property and, when that property is gone (the window was destroyed before its host detached), through the
targets the process registered, so `Detach` still releases the target and disconnects its root provider. The empty
snapshot published after a detach or a root swap is made once, when the window registers, so those `noexcept` paths
allocate nothing.

Opt-in layout prepares matching visible, hit and provider bounds before publishing. Reflow preserves editor
identity, focus, draft, selection and composition; it does not take HWND focus. A captured press whose control
geometry moved is cancelled before a later button-up can commit through the old rectangle. An unchanged layout
retains capture. Removal, hiding or disabling uses the existing interaction retirement rules.

Localized adaptive layout must preserve the focused control's stable identity through wrapping,
disclosure and DPI changes, and publish matching visible/hit/UIA rectangles. If a focused child is
collapsed, return focus to the disclosure header; if an application removes an action, the caller
chooses its safe focus successor. Layout never chooses a destructive default. ExpandCollapse,
Toggle, full text and selection semantics must match the confirmed displayed state. Color, focus
chrome and checked state are distinct; status meaning also has text and an icon. Qualify pointer,
Tab/Shift+Tab, Space, Enter/Escape dispatch and UIA bounds in both hosting modes under the
[localized adaptive layout plan](../Plans/Done/LocalizedAdaptiveLayout_2026-09-19.md).

Qualification exercises complete transitions: initial state, input, callback effect, acknowledged
state, removal/failure, focus recovery and teardown. A screenshot of hover or a successful Invoke
return does not prove the requested state change. Semantic headings/labels follow visual reading
order; full-value access must not require duplicate hidden announcements. Repeated unchanged status
does not produce repeated notifications. Application navigation supplies its own stable target and
stale-completion policy; the library does not choose the destination or steal focus on completion.

A persistent full-value inspection is a non-modal overlay and does not move logical or native focus.
An outside pointer press dismisses it while consuming that press's complete gesture through its matching
button-up or cancellation, so the same gesture cannot activate the control underneath. Native hosts
retain HWND capture only for that dismissal gesture; embedded hosts consume its delivered move, up, or
cancel events. A later independent gesture returns to normal control dispatch.

Every entry of a native menu is a UI Automation element, whether or not any entry has a description.
Its concise `Name` is `accessibleName` or the decoded label; `secondaryText` is exposed as `HelpText`.
Entries retain MenuItem roles, exact command invocation and acknowledged checked state. Menu
accessibility records are prepared when a provider is requested or a client is listening. State and
bounds changes mark the popup dirty and coalesce into a posted publication; an owner-thread provider
query first flushes that dirty snapshot. Worker-thread queries read the last complete immutable
snapshot. A real focus transition is published synchronously on the owner thread so the first
worker-thread `GetFocus` sees the focused element and focus-event attribution uses the publication
time; ordinary menu state and scrolling remain coalesced. This avoids rebuilding all popup records
for each intermediate input while retaining complete per-entry semantics
([measurement](../../Measurements/PlainMenuUia/2026-10-02/README.md)).

Tree and Grid model getters may reenter application code. Snapshot construction revalidates the control lifetime,
its path and borrowed model after each getter and aborts the entire unpublished snapshot if they change. Navigation,
point geometry and focused-item lookup follow the same rule. Native publication permits two attempts per flush;
a later query or queued flush handles any further mutation. A flush that cannot finish because of an explicit
checked allocation refusal or state changes during both attempts keeps the last complete snapshot published, and
`WM_GETOBJECT` and root acquisition still return the canonical root, which answers from that snapshot. Before the
first complete publication the root has no snapshot and answers `UIA_E_ELEMENTNOTAVAILABLE`, as a retired element
does, until a later query or flush publishes one. Clients reacquire a collapsed semantic root after its
control is replaced; retained elements never bind to a replacement at the same path. Grid row, header and cell
properties return `UIA_E_ELEMENTNOTAVAILABLE` when their record is no longer materialized in the current snapshot.
Rich semantic child creation reports `UIA_E_ELEMENTNOTAVAILABLE` when its source publication retires during creation;
an explicit nonthrowing peer allocation refusal reports `E_OUTOFMEMORY`. An unexpected getter/allocation
exception instead enters host fatal diagnostics; it must not be swallowed to keep serving the old snapshot.
These rules do not extend borrowed model lifetime or qualify destruction of the entire host from a callback.

Modal and asynchronous menu tracking both activate the root popup
for native keyboard dispatch; submenus never activate. Dismissal restores the previously focused
owner control while the menu still owns focus. Logical entry navigation does not change that
session's native focus target. It scrolls a popup only as far as the chosen row needs, except that reaching the
first or last navigable row (Home, End or a wrapping arrow) also shows the menu's edge: its padding and any header or
separator before or after that row, when they fit with it. Native activation of a popup never selects an entry: it restores only a row
that keyboard or UIA navigation already chose, so a pointer-opened menu has no keyboard target and
publishes no transient focus. Explicit UIA focus of any focusable row in a native menu popup,
including non-command rows such as sliders, follows the session rule for both root menus and
submenus, independently of their activation style. The rule belongs to the popup host, not to the
MenuItem role: other controls with that role keep ordinary UIA focus transfer, and embedded host
focus stays with its bridge. Bounds follow the visible scrolled row geometry and DPI reflow; a row
whose bounds change republishes the provider snapshot even without a focus change, so hit testing
and BoundingRectangle match the scrolled rows. A row the viewport scrolls away stays an element,
reports `IsOffscreen` and no rectangle, and its UIA focus scrolls it into view. Posted UIA
actions carry popup-instance identity so HWND reuse cannot dispatch an old action into a new menu;
retained providers disconnect on teardown. Implementation and validation are tracked in the
[menu description plan](../Plans/Done/MenuDescriptions_2026-09-21.md).

The modal menu loop prioritizes registered menu-bar hover handoffs with mouse and keyboard input, before
draining popup paints or unrelated owner traffic. A continuously dirty popup must not starve a queued root
switch. Existing hover sequence validation, popup lifetime checks and keyboard/pointer ordering remain required.

Context-menu mnemonics consume the Unicode character produced by the active keyboard layout
(`WM_CHAR`/`WM_SYSCHAR`), rather than deriving a letter from a virtual key. An explicit ampersand
mnemonic wins over an inferred label mnemonic; when multiple enabled rows match, successive
characters move keyboard selection through those rows and do not invoke one until the match is
unique. A slider row's mnemonic moves the keyboard selection to the slider, whose stop the arrows choose and Enter
commits. AltGr (a right Alt with Ctrl down) keeps the menu open, so its characters can be mnemonics; any other Alt
dismisses it. Right-to-left sessions map horizontal arrows to the reading direction for submenu opening,
closing, root switching, and slider values: the key that closes a submenu does only that, and the forward key on a
row without a submenu moves to the next root, as Right does left-to-right. A menu that another thread's message
dismisses ends its loop at once. High-contrast selected rows use the system selection
foreground/background pair, and disabled row text uses opaque system GrayText.

While a popup holds mouse capture Windows sends no `WM_SETCURSOR`, so the menu chooses the cursor on every delivered
pointer move: the standard arrow over its popups (and while one drags a slider or scrollbar), and outside them the
cursor the window under the pointer chooses when that window belongs to the menu's thread (it receives
`WM_NCHITTEST` then `WM_SETCURSOR` as without capture); another thread's window is never messaged and shows the
arrow. That window is messaged from a posted message, outside the menu's own handlers, so its `WM_SETCURSOR`
handling may close the menu. The cursor is chosen once more when the menu takes or moves capture, and the window under
the pointer chooses again as soon as the menu closes. These are one-shot reads of the pointer; an idle menu never polls
it. If no delivered move has established pointer history, the capture-time read also
initializes that history. A stationary capture message must preserve a keyboard-opened
popup's first-item selection; a genuinely moved pointer must still select its hovered
row. Capture changes must not overwrite existing delivered movement history.
When a popup initializes hover from a stationary pointer over an enabled submenu
row, it starts the ordinary 400 ms cascade delay after showing the popup; another
pointer move is unnecessary. Keyboard-initialized selection, disabled rows and
rows without children do not start this pointer timer. Existing child ownership
and same-row movement preserve an already pending timer.
Keyboard navigation that takes a row or changes the popup chain, and UIA row focus,
cancel pending pointer cascade timers throughout the popup chain synchronously.
Unmatched characters, Backspace character echoes and inert keys preserve pointer
timers. A previously queued timer must not replace or close a newly focused child.
A later genuine pointer or wheel hover may schedule a timer under the new ownership
generation. AltGr's modifier event preserves the existing pointer timer behavior.
A stationary pointer message on an ancestor must not clear a child's keyboard
focus or arm a new cascade timer.
A menu's row layouts and accessibility proxies exist only while it is open: closing it returns them, even
while a client still holds its row elements. `DebugGetContextMenuResources` counts them exactly (popups, row text
layouts and the accessibility records of menu-popup snapshots, wherever held), so a test asserts that a closed menu
holds none, whatever the renderer and allocator keep.

Custom controls overriding `OnFocusChanged` MUST invoke their base implementation so `HasFocus`,
focus chrome and UIA keyboard-focus properties acknowledge the host transition. A stored host
focus pointer alone is insufficient. Consumers qualify both visible focus and raw provider state.

`SetFocusControl(control, false)` changes logical focus without taking HWND keyboard focus, including for editors
and repeated calls on the already focused editor. A visible, sized native host may maintain its editor cache while
inactive; it activates TSF and its system caret only while that HWND actually owns keyboard focus. Hidden or zero-sized
native hosts have no active text-input session. Embedded hosts retain application-owned focus and scheduling.

Win32 focus stays on a window host's HWND while focus moves between its controls (Tab, arrows, pointer,
`SetFocusControl`), so the host raises the UIA focus-changed event itself, from the difference between two published
snapshots, for the element GetFocus reports: a tree's focused item, a grid's focused row, a control, or the window
itself once no control has focus. It raises it only while its window holds the foreground's keyboard focus and a client
listens: a window that has just lost the foreground (a queued message moving focus after the user switched away)
announces nothing. When the window itself gains focus, Windows raises the focus event and UI Automation answers it. The
first focus event of a window it has not reported before is answered with a call of the fragment root's GetFocus, on
whatever thread, which reads the published snapshot when it runs (window-host providers are not marshaled to the
window's thread). Its later focus events for the window are answered without GetFocus: it asks the window's root element
whether it has the keyboard focus, and reports that element when it does and nothing when the focus is inside a control
(observed with an in-process client on Windows 11 build 26200: the activation of a seen window whose focus is in a
control was reported by nothing, and a click in that turn by nothing but the host). Whatever the activation itself
focuses or restores is published but not announced on the way, so a window's first activation is reported by that call.
A later one, which UI Automation answers without asking, the host reports itself: when the turn of the gain ends (see
below) it announces the focused element, unless it announced a move of that turn already or the root element itself
has the keyboard focus (a root that stands for its single focused control, which UI Automation reports). Which of the two
a gain is, the host reads from the count of GetFocus calls as the gain begins, before it publishes anything: UI
Automation asks only for the first focus event of a window it answers, so a call counted by then answered an earlier
event, and this gain's comes later and reads what the gain published. A click that activates the
window sets its control after the window's WM_SETFOCUS, in the same turn of the loop and before UI Automation has acted
on the event, so the host decides who reports that move. In a window no GetFocus call has ever begun on, the call that
answers the first focus event comes after the move and reports the clicked control, so the host leaves the move to it
and a client hears the control once, as it hears the control an activation focuses. Each call counts itself in the
window's provider target before it loads the snapshot, and the host reads the count right after it stores the snapshot
of the move, all four operations sequentially consistent, so a call the count does not include loads the snapshot after
the store, and one it does include may have answered the event with the control the activation focused, which the host
follows with its own announcement (at worst a duplicate). In a window UI Automation has asked before nothing else
reports the clicked control, so the host announces it itself and a client hears it once, and the end of the turn adds
nothing. The turn ends when the registered message the host posts to its window at the gain is dispatched (the message
of an earlier gain, which the window lost before the loop turned, ends nothing), or when the window loses focus; should a
window procedure never hand the host that message, it ends after 500 ms, so a move is never left to the system's event
for long, but the activation of a window UI Automation answers without asking is then not announced. A move in a
later turn, such as a click in the window that is already active, is announced by the host. An element's SetFocus moves
the host's logical focus before it takes Win32 focus, so the activation never first focuses (and reports) the window's
first control; a UIA client's SetFocus first has UI Automation focus the hosting window, which reports the window's
current focus the way a dialog's activation does, and the requested element is the last one reported. Native menu popups
raise theirs once a keyboard transition completes, and embedded hosts raise theirs from the snapshot diff. A
native HWND host coalesces ordinary dirty state into a posted snapshot publication. Owner-thread UIA
queries flush dirty state before reading; worker-thread queries read the last complete immutable
snapshot. The event-diff baseline advances separately when the queued publication drains, so an
owner-thread query does not consume pending events. An interested host publishes an actual focus
transition synchronously before returning, which keeps the first worker `GetFocus` answer current
and captures focus-event attribution at that publication. Detaching retires the snapshot and
attachment identity so an old queued flush cannot publish into a later host on the same HWND. Without
a requested provider or UIA listener, mutations remain dirty without loading a snapshot, resolving focus paths
or posting a new flush. Existing queued publication is preserved; a later owner query resolves the latest revision.
The client gate, one rule for window hosts and embedded views: a host builds its accessibility snapshot on a mutation (or
an embedded update) if and only if a client requested its provider during this attachment, or the system reports a
listening client (`UiaClientsAreListening`). A window host is requested by any `WM_GETOBJECT` it answers or root acquisition;
an embedded view by the first provider call that reaches it. Once requested, a host stays so for the attachment, whether
that client still exists or not; a client that only queries, in this process or another, therefore keeps the host building
from then on (`TestAccessibilityClientGateOutOfProcessQueryOnlyClientLatchesTheWindow`). The cost is stated plainly: a host
any client has ever asked keeps building for that attachment, and on a desktop where some process listens every host
builds at every mutation, as before the gate. The saving is for hosts nobody has asked while nobody listens: a window host
then marks its state dirty, as described above, and an embedded view records its update (see Embedded accessibility).
The gate does not count UI Automation's advise calls (`IRawElementProviderAdviseEvents`), because UI Automation does not
advise every subscription. Measured with an in-process client on Windows 11 build 26300 (window host; an embedded root,
which hangs below the application's window element, was advised of nothing):

| Subscription | Advised to the window's root |
|---|---|
| Automation, property-changed, structure-changed, TextEdit, notification, active-text-position events and event-handler groups scoped to the window or one of its elements (element, children, descendants or subtree) | Yes, with the event id and property ids; removal advised too, also when the client process is terminated |
| Any subscription scoped to the desktop root (how a screen reader subscribes), also for a window discovered later | No |
| `AddFocusChangedEventHandler` | No |

Two diagnostics overrides exist; `DXUI_ENABLE_DIAGNOSTICS` is set in every configuration, Release included, so both are
compiled into shipping builds and reached only through the internal `Debug...ForTest` functions. The mutation-interest
override is scoped to the owning thread, HWND and attachment cookie and changes only that host's mutation-interest decision,
never provider-query freshness or other hosts. The system-listener override is process-wide: it stands for the answer of
`UiaClientsAreListening` in the build gate of every host of the process (events are still raised on the system's own
answer); nothing else sets it. These
native scheduling rules do not change embedded hosting: the application still calls
`UpdateAccessibility` after coherent preparation, placement or focus changes. A
focus-changed callback that removes the control it was told about leaves no control focused. A control disabled, hidden
or removed while it has focus loses it at the host's next message, which publishes the change, so a client hears the
window. Replacing the whole tree (`SetRoot`) is compared with the tree before it, not with the empty snapshot standing
in during the swap.

A window-host element keeps the identity of the control it was created for, as an embedded element does. Once that
control is removed, or another control takes its tree path (a rebuilt list or tree), state, navigation and actions on the old element,
including a tree item's or grid row's and an action already queued for the window's thread, return
`UIA_E_ELEMENTNOTAVAILABLE` and never reach the new control. Immutable runtime identity remains readable for UIA retirement;
a non-root or windowless provider's HWND-host query still returns `S_OK` with null. Neither query reads current control state.
The new control's non-root elements (its items and rows too)
have different runtime ids: they carry a per-process serial the control receives when first published, which no later
control reuses. The window's element is bound the same way while a collapsed semantic root (below) makes it a
control's element: once that control is replaced, or stops being the only one, a client's window element is gone like
any other, except that its focus and point queries answer that nothing is there, and the window gives a newly
acquiring client a fresh element for what it now shows. A window's element acquired while no control collapsed into
it stands for the window, and is gone in the same way once a control collapses into it. An element's focus or
invocation that runs a focus-changed callback which rebuilds the controls ends there and reports the element gone:
`Button::Invoke` does not touch the button the callback destroyed, and the callback's own focus choice stands. So does
a selection action (Select, AddToSelection, or the focus of a grid row or a grid cell, which selects it)
whose selection delegate rebuilds the controls: the destroyed grid or tree is never focused. Every control that focuses
itself from an input handler (a press, a double click, a context menu, a mnemonic, a key or tab press that selects a
tab, removing the tab that held the focus) stops there when the focus callbacks destroyed it, and touches nothing of
its own. A grid input that changes the selection (a click, a key, Ctrl+A, or collapsing the group of a selected row by
a key or a press on its header) likewise touches nothing of a grid its selection delegate destroyed, and neither do a
checkbox toggle whose model change moves the selection and the application's own model changes (`NotifyDataChanged`,
`SetModel`, `SetSelectionMode`); a tree's `NotifyDataChanged` calls its delegate last. A republish that adds, removes
or replaces a semantic control raises StructureChanged (ChildrenInvalidated) on the window's element, so a client
navigates again.
Structural changes alone (`AddChild`, `ClearChildren`) republish the tree at the next focus, size, pointer or state
change, or through `RefreshAccessibilitySnapshot`. An event about a control comes from that control's element; only
the control a collapsed semantic root stands for reports through the window's element.

Library event tests use a client thread subscribed to the actual window subtree. Bounded quiet waits fail explicitly
on timeout, while diagnostic provider-attempt/client-arrival timelines remain separate from event semantics.
Observed silence cannot rule out later delivery. Unchanged Grid republishing must emit no selection changes and
the client assertion remains empty; an unexplained late event remains an investigation rather than a waived assertion.

A window whose only semantic control is a Tree, a Grid, a Button, a Checkbox or Toggle, a TextField, a ComboBox, a Slider or a
ColorSwatch, or whose root has the Status role, has a collapsed semantic root: the window's element stands for that control, with
its control type, name, value and patterns, and the control has no element of its own. What the control exposes of its own is
that element's children: a tree's items, a grid's headers and then its rows (a row's children are its cells, and a cell's parent
is its row), a masked field's reveal button. The window's element is their parent and their fragment root. It is also the
selection container of a tree item or grid row, the containing grid of a grid cell, the enclosing element of a text range of the
field, and the element every event about the control comes from, so a client walks from the window's element to the parts and
back, and sees the control as it sees the same control in a window with a second control, apart from which element stands for
it. That includes its events: UI Automation drops an event raised on an element it cannot reach from the window through the
parents, so an item whose parent chain ended at a second element for its tree (as a collapsed root's items once did, with the
tree's element parentless) never reached a client subscribed to the window. The [selection events](#selection-events) of a tree or a
grid reach it the same way (the invalidation of a selection is raised on the window's element). A status root keeps its other semantic controls as
children of its own. An embedded view is never collapsed: its root element is the child of the application's element (the site's
`Navigate`), the control's element is the root's child and the control's items are the control's children, the same chain from
the application's element to an item, so the application's element is where an embedded client subscribes.

An element resolves its control without scanning the tree. Each published snapshot carries lookup tables built with
it: a control's record by its path (which also gives its place among its siblings), a fragment's hit rectangle by kind,
path and item, and a control's record by its address. A provider call examines a few table slots, however many
controls the window holds, where a scan of the records examined half of them for every call and a client walking every
element paid that for each one; an event finds the path of its control by a search of the sorted addresses, about log2
of the records, and a walk down that path to confirm it. The tables describe the tree as published, so an event about a
control they do not hold (added since the publish, hidden, or no element) searches the live tree, as it always did, and
a control they do hold is confirmed against the live tree before it is used. What lives inside one control still scans
that control's own items (a tree's items by id, a grid's rows and cells), and a hit test by point scans the hit
rectangles in paint order. A diagnostics counter of what resolutions examine, and a check of the tables against a scan
of the records, back the tests.

#### Incremental publication

A published snapshot never changes: UI Automation threads read it through a `shared_ptr<const>` without a lock, and every
later publication is a new generation. A generation may share with the one before it everything its changes did not touch
(performance plan `W8.2`). Its records are reached through a chunked spine: a vector of pointers to chunks of 32 pointers to
records. A whole build moves its record vector into one shared block and points the spine into it; a successor copies the
spine (one pointer per 32 records), clones the chunk of each record it replaces, allocates only the replaced records and
shares the structure tables (paths, addresses, the path index) and, when no geometry moved, the bounding rectangles and their
index. Nothing reachable from a published generation is written again. A provider that holds an old generation reads that
generation exactly as it was published, whatever the owner publishes after it; a record, chunk or table lives as long as any
generation holding it does: the published one, the event baseline, a root-swap stand-in, a queued notification or a client's
provider or text range. A block of records from a whole build stays alive while any of its records is still shared, so
replacing records one by one holds at most one older copy of each until the next whole build; a record that owns heavy
storage (a text, grid, tree or tab part, a shared text buffer, a string of more than 256 units) is therefore allocated on
its own at the whole build and is not part of the block, so a replaced field record goes, with the text it owns, with the
last generation that reads it (performance plan `W9.7`).

What the library holds, and until when (performance plan `W9.7`). Beside the published generation, which UI Automation
threads read through the atomic pointer, the library holds the event baseline (the generation the next raise diffs against),
a root-swap stand-in until the publication after the swap, and a window host's queued notification until it is delivered; a
client holds a generation through each embedded provider and text range it keeps (they pin the generation they were created
from; a window host's providers pin none). In steady state the event baseline is the published generation itself: an embedded
view makes it so at every `UpdateAccessibility`, a window host when its queued publication drains. UI Automation announces no
listener leaving, so an embedded view reads it where it next acts, at a provider call or at `UpdateAccessibility`: when no
client of the desktop listens (the client gate's answer), the owed delta from the baseline to the published generation, which
belonged to a listener that is gone, is dropped, and the baseline becomes the published generation, so the older generation
is held by no more than the clients that kept a provider or range of it. A listener that returns reads the state through its
queries and hears what changes after it, once; what changed while nobody listened, and what was owed to the listener that
left, is not raised. This runs on the owner thread, which owns the baseline; it never touches the published pointer, so a
read on another thread keeps the generation it loaded, and a provider or text range handed out earlier keeps answering
from the generation it pinned or from the current one, as before. A window host does not collapse its baseline this way:
its drain raises from it and advances it (`W8.1`'s older case, a lost event after another process listened and stopped, is
unchanged). With one client, after one value change on `FX12`'s 10,000-control form, all generations held together are
1.001 times one generation (6,588,281 B; the generation before adds 6,055 B if a client holds it), and a 64 Ki-unit text
field whose text is in the whole build and then changes leaves no copy of the old text in the published generation.

What a change marks for the next publication of its host (owner thread):

| Mark | Raised by | Next publication |
|---|---|---|
| Name | `Control::Assign` with `SemanticName` (accessible name, help text, automation id, a label's text, a button's text) | Re-reads that control's record, and a label's mnemonic target's |
| Value | `SemanticValue` (a slider's, progress bar's or splitter's value and range, a field's text) and the library's own value paths (`Slider` steps, a `Splitter` preview, `TextField::SetText`) | Re-reads that control's record |
| Focus | `ControlHost::SetFocusControl` moving the keyboard focus | Re-reads the records that lost and gained focus, and the focused element |
| Geometry | `Control::SetBounds`, every library hit-test change of a control (`Affects::Hit`, a splitter's separator) and a painted assignment that declares no semantic aspect | Re-reads the records in the control's subtree whose content follows bounds through the library's geometry (text-capable controls, rich text, grids, trees and a field's reveal button: selection rectangles, visible ranges and rows), the marked tab control's own record (its header offset follows its width), and rebuilds every bounding rectangle and scroll scope once |
| Scroll | A `ScrollPanel`'s scroll offset, a `Grid`'s or `Tree`'s wheel scroll, and the scrollbar gestures of all three: a page step, a thumb drag, their press and release (`W8.3`) | For a `ScrollPanel` that is a scroll scope of the published generation: recomputes the scroll scopes' translations and clips, re-reads no record and shares every rectangle. On any other control, or together with a geometry mark, it is that control's geometry (a `Grid`'s or `Tree`'s record, whose rows follow its scroll, and every rectangle). Counted in `geometryMarks` and coalesced with geometry bursts through `DeferGeometryOnlyPublication` (while a listening client still receives `UIA_BoundingRectanglePropertyId` and `UIA_IsOffscreenPropertyId` diffs for scrolled controls and `TextField` password reveal buttons when published, and client queries flush immediately; zero extra event work runs when no client listens). A scrollbar's own hot, pressed and dragging state is not published: its repaint declares nothing, and a press on the control that already has the focus marks that record's focus. Left out: a `Grid`'s or `Tree`'s keyboard navigation, which moves the focus or the selection and scrolls it into view, publishes as that focus and selection change |

What a resize changes in a library control reaches the snapshot through a re-read record of that list, through the
children the control lays out with `SetBounds`, or through a mark the control makes itself: a `Splitter`'s range follows its
extent and its `OnBoundsChanged` clamps its position, so it marks its value there. A slider's or progress bar's record does
not follow its bounds, so a moved pane of sliders re-reads none (`TestAccessibilityIncrementalPaneOfSliders`: 8, 40 and 200
sliders, every move incremental). The repaint a model owner makes for its own geometry (a `Grid` or `Tree` clamping its
scroll to new bounds) is a marked geometry move of that owner, a layout request (`FlexPanel`, `FormField`, `FormPanel`)
reaches the snapshot through its children's `SetBounds`, and a `TabControl`'s resize changes no tab, title or selection: all
are declared, so a resize of any of them is incremental. Every `OnBoundsChanged` override of the library, and a `Grid` and
a `Tree` with rows, is resized narrower and wider with a client interested: two incremental publications each, no whole
build, each equal to a whole build (`TestAccessibilityIncrementalResizeOfEveryBoundsOverride`). A control of an application
whose `OnBoundsChanged` changes what its record publishes (a name, a value, a state) declares it through `Control::Assign`
with the semantic aspect, as any other change of its record.

A control that lays out elements of its own inside its bounds (a `TabControl`'s headers, a `Grid`'s cells, a `Tree`'s rows,
a `ComboBox`'s popup, a masked field's reveal button) moves them when its name or value changes: a retitled tab moves the
headers after it. A name, value or focus mark on such a control also rebuilds every bounding rectangle
(`TestAccessibilityIncrementalTabTitleMovesHeaderRectangles`). Composites of child controls (`StatusStrip`, `RadioButtons`,
`ColorPicker`, `NumericStepper`) position their children with `SetBounds`, which marks each child's geometry, and a
`PageIndicator` publishes one record with its own bounds; a `Menu` is its own popup host.

A host keeps at most 32 marks. A geometry mark that finds them full collapses every geometry mark into one on the deepest
common ancestor of the marked controls (a layout that moves a pane of 40 controls marks their parent once), counted in
`accessibility.geometryMarksCollapsed`; the publication then re-reads the follow-bounds records of that ancestor's subtree and
rebuilds every rectangle. Only marks that still overflow after collapsing (more than 32 controls marked for name, value or
focus) make the publication whole.

A native window that no client is interested in is dirtied once: the first mark refreshes it, finds nobody, and later marks
are recorded without taking the window's target again until a client listens or queries (`accessibility.marksWhileDormant`).
A client that arrives then reads the current values and bounds, built from the recorded marks or whole
(`TestAccessibilityIncrementalMarksWithoutClientStayCurrent`). Marks belong to one attachment: registering or unregistering
a window host's target, attaching or disconnecting an embedded view's accessibility and dropping the retained snapshot (a
hidden host, a device loss that retires it) clear them and owe the next publication a whole build, so a flush requested
before a detach never silences the next attachment (`TestAccessibilityIncrementalFlushRequestAcrossReattach`).

Geometry-only publications are coalesced in time. A publication that follows from marks (a window host's posted flush, an
embedded `UpdateAccessibility`), would be incremental, and whose marks are all geometry is published at most once per 100 ms
of the host's clock (the dispatcher's on a window host, the application's on an embedded view), plus once when the layout
settles; the others are deferred (`accessibility.geometryPublicationsDeferred`). A name, value, focus, state or structure
change publishes at once and carries the deferred geometry with it, as does a client's request (a root provider request, a
query on the owner thread, a query from another thread that asked the owner to publish): it is answered from current state, never deferred, and counted apart
(`accessibility.queryPublications`). One that carried a geometry change counts as the host's last geometry publication (the
100 ms run from it) and spends the deferral it published
(`TestAccessibilityIncrementalClientRequestAnchorsTheInterval`). No timer is added: a deferral asks the host's existing
frame schedule for a wake.

A provider query that publishes only geometry preserves the semantic event state of its predecessor. When a publication
has already exposed a semantic change or queued text notifications are pending, the host drains those events before it
defers later geometry. A geometry publication made during that drain still starts the coalescing interval.

- A window host defers only while it presents frames, by the frame schedule's own predicate (`HostPresentsNoFrame`: no
  window, presentation turned off with `SetNativePresentationVisible`, the window hidden or minimized, hidden through an
  ancestor, no dispatcher). A host that presents no frame publishes every move at once, and one that stops presenting with
  a deferral pending publishes it then: every way of holding the schedule ends in its dispatcher subscription, which
  publishes a pending deferral whenever the schedule is held, and the hide, minimize and presentation-off paths publish it
  explicitly; no wake is held for it (`TestAccessibilityIncrementalNoFrameHoldsNoDeferral`,
  `TestAccessibilityIncrementalNativeGeometryCoalescing`). A presenting host wakes at the earlier of 32 ms after its last
  deferral (its flushes follow every frame of marks, so 32 ms without one is a settled layout) and 100 ms after its last
  geometry publication, and posts its flush then. A deferral is dated by the host's clock when it is made, except that a
  clock still reading the time of the host's last wake or of the dispatcher's last periodic tick (between periodic ticks every
  reading is the earlier tick's) dates it at the host's next wake with a later clock: the deferral happened after that
  reading, so a tick gap of 32 ms or more never settles a layout that moved in it. Such a settle comes up to one wake
  interval later than 32 ms after the deferral (a frame on a paced host, a periodic tick on an unpaced one), never later than
  the 100 ms interval's wake (`TestAccessibilityIncrementalPacedAnimationCoalescesGeometry`). A hidden window with a listening
  client therefore pays a publication for every move the application makes (about 11 ms each at 2,000 controls with one
  client): it presents no frame to coalesce
  against and its schedule does not wake, and a deferral it held would leave a client reading stale bounds for as long as
  it stays hidden, which can be indefinitely. Moves an application makes while its window is hidden are rare (a layout
  before the first show, a restore), so correctness wins there.
- A client's query on the owner thread (a provider call the window's own thread answers) publishes a pending deferral
  first and reads the current bounds. A UI Automation client's calls to a native window run off the owner thread and read
  the published snapshot: during a deferral a query reads the bounds of the last publication, and it posts the window's
  flush to the owner thread (once for a burst of queries, dropped after a detach by the flush's attachment cookie), which
  publishes the deferred geometry at the owner's next message turn. A client therefore reads bounds at most 100 ms behind a
  moving layout, and current once the owner has run one message turn after its query
  (`TestAccessibilityIncrementalClientQueryDuringDeferral`).
- An embedded view reports an animation request due at once while a deferral waits: the published deadline of the
  embedding contract. Its next `UpdateAccessibility` with no geometry mark since the deferral publishes, as does one 100 ms
  after the last geometry publication. Every other outcome of an update ends the wait: an update that publishes, or that
  returns without publishing for any reason (nobody listens and no client asked, accessibility disconnected, the view hidden
  or detached, input not yet coherent, a failure), leaves the request as the rest of the schedule makes it, so no state
  keeps a request due with nothing to publish (`TestDeferredRequestEnds`). The marks stay, and the next update that
  publishes carries them; until an application calls `UpdateAccessibility` again, the view keeps the bounds of its last
  publication, as for any change it has not updated.

So bounds a client reads while a layout moves are at most 100 ms old, and current once the layout settles: on a presenting
window host at its next wake, on one that presents no frame at once, and on an embedded view at the application's next
`UpdateAccessibility` while a client listens or has asked (with no client, a view publishes nothing until one asks, which
then reads the current tree) (`TestGeometryPublicationsCoalesce`). On FX12's form shape
with one client, a frame moving every control publishes in about 11 ms at 2,000 controls and 280 to 540 ms at 10,000
(Release, WARP; a whole build costs about three times as much), and a deferred frame in under 0.01 ms with no allocation,
which is why only a settled or 100 ms-old layout is published
([W8.2 receipt](../../Measurements/PerformanceAndMotion_2026-11-13/W8.2/README.md)).

Geometry is published through the host's geometry path, not through `Control::Affects`: what moves a bounding rectangle
the snapshot reads is either a bounds change or a move of the host's interaction or hit revision, and each library site
that moves them for one control marks that control's geometry. A state (`SemanticState`: a role, focusability, a toggle,
masking), every whole-window mutation (`RefreshWindowHostAccessibilitySnapshot` without a mark, `RefreshAccessibilitySnapshot`,
visibility, enabled state, the tree's structure, a model change) and a mnemonic target change build the whole window. So
does a publication whose marks cannot be followed: more than 32 marks or than a quarter of the records, a marked control no
longer at its path, a grid that carries rows a client requested, a changed scale or embedded placement, and any change the
host cannot account for. The host accounts for a change when every move of its interaction and hit revisions since the last
publication was a marked one, it can see every attached control's hit testing (no control outside the library that does not
report its hit changes), and every invalidation since was a declared one: an assignment's paint or layout route, a bounds
change, a focus-ring change, or the repaint of a control that reports all of its own record changes (exact `Slider`,
`Splitter` and `ProgressBar`; a class derived from them is not one). A handled key or pointer release on such a control
raises no whole-window republish on a window host, since the control marked what it changed; on any other control it still
does. Any other invalidation, for example a hover or an animation of another control, makes the next publication whole, as
every embedded preparation made it before. A whole build is what an incremental publication must equal: every incremental
publication of the parity scripts, of FX6 and of the item's tests is compared field by field with a whole build of the same
tree at the same moment (`DebugSetAccessibilityIncrementalVerificationForTest`), with no difference allowed. In Debug the
Accessibility, Control and Embedded test programs turn that verification on for every test they run and fail on any
difference, printing the publications verified per suite (`[W8.2-VERIFY]`).

Events compare generations. Two generations that share their structure hold the same controls at the same ordinals, so the
event diff, the structure check and the selection diff skip every record and every chunk both hold, and compare the others
in the order a whole build's diff compares them: a successor raises exactly the events a whole build of the same frame
raises, in the same order, for the same clients, with the same senders and old and new values, focus and structure events
included (`TestAccessibilityIncrementalEventsEqualWholeBuilds`).

A `Splitter` drag previews without a whole build: each preview marks the splitter's value and geometry, so a client reading
mid-drag reads the separator's current position and rectangle, and the frame raises at most the RangeValue change. This holds
when the application lays a pane out from the splitter's change: the pane's moved controls collapse into one geometry mark. The
coalescing is the host's own: an embedded view publishes once per `UpdateAccessibility`, a window host once per posted flush,
whatever number of moves came between. The release (the commit), a keyboard step and a cancellation build the whole window once,
after the application laid its panes out for the final position.

The event baseline of a window host: a publication made by a query (not by the queued drain) that only unheard changes led
to, changes made while no client was requested and none listened, becomes the event baseline itself. Nobody is owed their
events, and a client that starts and queries reads them; left in place, the baseline would hold a state no client saw last,
and a change back to it would raise nothing (`TestAccessibilityIncrementalLostEventAfterListenerLeft`). A batch that mixes
heard and unheard changes keeps the baseline, and the drain raises both, the unheard ones redundantly.

A composition previewed in a field publishes the previewed text: the composition string is part of the field's document
and value while it is composed, as in a Windows edit control, and the active composition range reads its span of that
text; the commit publishes the committed text (`TestCompositionPreviewPublishesThePreviewText`).

#### Record build cost

What a build reads per control is bounded by that control (performance plan `W8.3`):

- Labels. The walk that counts a build's records also indexes every `Label` with a mnemonic target among the controls it
  enters, by target, in tree order. It does not enter a hidden control, nor a child whose path is too wide for a record: such
  a subtree less than 16 levels below the root is kept with its place in tree order, and its labels join the index the first
  time a record's name looks a label up in that build. A whole build therefore reads below a hidden control only when some
  record's name lookup would have searched there, and then each such subtree once (`accessibility.hiddenLabelReads`); a build
  whose names need no label reads nothing below one. The name a lookup finds is the one the label walk found: the first label
  with text, in tree order, from the root to 16 levels below it, hidden labels included; no build walks the tree per control.
  A successor uses the index of the generation it shares its structure with, and builds whole when a name it reads looks a
  label up in an index without the hidden labels. A label's new target is a whole-window change, and a label's text change
  re-reads its target's record, which reads the label's current text.
- Control types. Each library control class records its kind when it is constructed (a class derived outside the library
  carries the kind of the library class it derives from), and UI Automation tests that kind where it used `dynamic_cast`.
- Text. A record publishes a text control's own immutable buffer (the shared text of the IME copies item, `W8.5`): a
  `TextField`'s and an editable `ComboBox`'s value and TextPattern text, and the focused control's native text-input cache,
  are borrowed, never copied. Only a `RichTextEditor`'s source, which lives in its piece tree, is flattened into a copy.
- Record parts. A record is a hot core (identity, path, names, states and flags) plus a part for each kind of content its
  control has: text and selection, range values, a grid's rows and cells, a tree's rows, a tab control's tabs. A label, a
  button or a check box carries no part. Parts are written only while their record is built and shared with it afterwards.
  A record without a part reads an empty part made when the program starts, so a read, on any thread, allocates nothing.
- Memory. `accessibility.snapshotBytes` (per whole build) and the retained-cache row `Accessibility.snapshot` (per published
  generation) count everything a generation holds on the heap, each block once: the snapshot, its records (the whole build's
  block, each record a successor allocated on its own, the chunks and their spine) with the strings and parts each owns and
  the parts' own storage, the rectangles, the scope table, the label index, the paths and the address and ordinal tables. A
  text buffer counts where the generation alone holds it (one its control still shows is the control's), a buffer two fields
  of a record share once; a rich editor's semantic document and a tree's prepared rows are their controls'. In x64 and ARM64
  Release, the count equals the bytes freed when the generation goes, including alignment overhead charged by the target's
  allocator. Debug container proxies are excluded.
  Two figures per control, never one: a non-text record's own bytes, its hot core and the parts it holds (none), are 376 B
  (gate `W9.7`: at most 512 B); what a non-text control costs in a generation all-in is 574 B on `FX12`'s form (658 B averaged
  over the whole form, whose text fields add about 994 B each): the record 376 B and the rest of its share of the record
  block, spine and chunks, the name strings, the bounding rectangles and scroll scopes, the path index and the address,
  ordinal and fragment tables, which the receipt lists per control. The 376 B is not what a control costs.
- Container-relative bounds. A fragment's rectangle is kept in the content coordinates of its scroll scope, the content of
  the nearest `ScrollPanel` around it (scope 0 is the window), as its control reports it. Each scope holds the translation from
  its content to the window and the clip of every viewport it is drawn through, as the build met them. A `PopupLayer`'s
  content is overlay content: the overlay pass draws it with the offsets of the `ScrollPanel`s around it but through none of
  their viewports, so its scope translates by those offsets, clips by none and shows while the layer is drawn. An open
  `ComboBox`'s popup is not such a scope: it is part of the combo box's own rectangle, which the viewport around the box
  clips with it, so the part of an open popup past that viewport is published clipped (open). A control with render
  effects (W5.3, [UI_ControlsAndLayout.md](UI_ControlsAndLayout.md#render-effects)) is a scope too: its transform (its
  matrix composed with the scope around it) and the box of its transformed clip cut by that scope's clip; a rectangle in a
  scope with more than a translation resolves to the box of its transformed corners. A non-invertible transform or an
  empty or inverted clip shows nothing (the clip is tested before it is transformed, whose box would make an inverted
  rectangle a normal one); an opacity hides nothing. The effects are those of the frame on screen, as the paint samples
  them. A frame of a moving transform or clip marks the control's geometry, so the next
  publication rebuilds the rectangles. A client's bounding rectangle,
  hit test and offscreen state resolve the rectangle through its scope when they are read; a scope scrolled or clipped out of
  view resolves to none, exactly as the build left such a rectangle out before. A scroll marks its panel's scroll (see the
  table above): the next publication recomputes the scopes from the panels' current offsets and viewports and shares every
  record and rectangle. A scroll is published at once, never held by the coalescing of geometry-only publications: it costs
  the scope table alone, and a `Grid`'s or `Tree`'s wheel scroll one record and the rectangles.
- Paths. A successor reaches each control it re-reads down that record's path by child index, as a whole build reaches
  it, and finds a marked control that holds a record by its address in the previous generation, then down its path; only a
  marked control without a record (a plain panel) is found by searching upward. It reads the depth of each control it
  resolves, not its siblings, so an incremental publication never reads more of the tree than a whole build of it
  (`accessibility.pathChildReads`): on `FX12`'s form shape a layout moving every control reads 831 children at 2,000
  controls and 4,031 at 10,000, where the upward search before it read 430,911 and 10,154,911.

The verification of every incremental publication compares the record parts, the label index, the scopes and every
rectangle both as stored and as resolved. On `FX12`'s 10,000-control form with one client a build makes no label walk, no
`dynamic_cast` and no text copy (work counters `accessibility.labelLookupWalks`, `dynamicCasts`, `textCopies`), where the reads
before `W8.3` (`DebugSetAccessibilityLegacyRecordReadsForTest`) make 6,000 walks of the 10,000 controls, about 6 x 10^7 casts
and 4,000 copies; a wheel notch over the form publishes with no whole build and re-reads no record
(`accessibility.scrollScopeUpdates`). `FX3`'s 100 wheel notches over its `Grid` publish incrementally, re-reading the grid's
record alone (`TestFx3WheelBuildCost`, `TestFx12FormBuildCost`, `TestLayoutSuccessorPathReads`, `TestHiddenSubtreeReadOnlyForALabel`,
`TestScrollbarGesturesPublishAsScrolls`, `TestOverlayContentInsideAScrollPanel`, `TestSnapshotBytesMatchTheHeap`,
`TestEmptyPartReadAllocatesNothing`, `TestAccessibilityRecordSweepEveryControl`;
[receipt](../../Measurements/PerformanceAndMotion_2026-11-13/W8.3/README.md)). A window host still builds the whole window
after a handled wheel message.

Buttons with acknowledged disclosure state expose ExpandCollapse, consistent state properties and
state-change notifications. Expand/Collapse requests are idempotent against current acknowledged state,
reject disabled controls and invoke caller behavior only when a change is requested. Caller callbacks
run outside the accessibility snapshot mutex and may replace the tree. They own content visibility
and focus recovery; the provider does not invent a body subtree or directly change application state.
Clearing disclosure removes the pattern; removed/hidden controls cannot be activated through old
providers. Native and embedded lifetime/acknowledgement tests qualify this implementation, with
[final native receipts](../../Measurements/LocalizedAdaptiveLayout/2026-09-20/native-ci-main-78b3/README.md)
for all six x64/ARM64 configurations. ARM64 Menu foreground capability skips remain explicit.

The `Expander` (W5.15) header is a Group element named from its title that exposes ExpandCollapse only (no Invoke).
Expand and Collapse go through the same request path as a click: idempotent against the current state, refused with
`UIA_E_ELEMENTNOTENABLED` while disabled (or when the request is not accepted), and in the caller-acknowledged mode they
report the request and change nothing until the application sets the state. A state change raises the
ExpandCollapseState property change once (a toggle made from inside another, from the focus move, included); a refused
request raises none. The library's tree is flat below the window: the content's elements follow the
header's element while expanded and leave the tree at the toggle (a whole publication follows, as for a structure change);
focus inside a content that collapses moves to the header first, or, when the application made the header not focusable,
leaves the content at the toggle (no element keeps it). Enter and Space toggle at the key press and at each repeat, as a
`Toggle`; a key pressed with Alt is left unhandled for the system (Alt+Space opens the window menu).

A RadioButton is a RadioButton element with SelectionItem, selected while it is checked, and no Invoke. Select chooses
it as its mnemonic does, focus included. RemoveFromSelection of the chosen one, and AddToSelection while its group holds
another choice, return `UIA_E_INVALIDOPERATION`. A RadioButtons group is a Group element with single,
optional Selection; each grouped choice returns it as SelectionContainer and reports its position and size.
The Group Name prefers an explicit accessible name, then its nonempty visible header,
then the ordinary associated mnemonic label. Header changes refresh native accessibility
and raise Name changes when the effective name changes; an unchanged header emits none.
Embedded hosts publish the same name and change through their next Prepare/UpdateAccessibility.
Header changes preserve choices, selection and the retained Group provider identity.
The group owns its choices as UI Automation fragment children; unrelated controls retain their flat navigation order. A standalone radio
without a logical group has no SelectionContainer. A
change of choice raises ElementSelected from the chosen radio button and IsSelected changes from both, whether a click,
a key, UI Automation or the application made it. A Tree item that expands or collapses raises its ExpandCollapseState
change, and the rows that appear or leave invalidate the structure. A tree with prepared accessibility rows raises that
change for its focused item before or after the change, read from both sources without traversing them. An explicit
UI Automation Expand or Collapse action on an unfocused item also reports that known item's changed state. For an
application-driven source replacement that supplies no changed item IDs, an unfocused item's expansion raises the
structure change only; finding arbitrary changes would require a separate model-delta contract.
Embedded actions retain at most 128 known-item hints until the requested state is published or its model or owner
retires. A full hint buffer or a conflicting outstanding action is refused with `ERROR_BUSY` before model mutation;
repeated no-op actions do not cancel an earlier accepted request.

A TabControl is a Tab element whose children are its visible tabs, TabItem elements named by their titles and
identified by stable tab ids through reordering. Its page follows it as a sibling in the flat tree of semantic controls,
as a property sheet's tab strip and page do. The selected tab is its Selection, single and required, and each tab item
has SelectionItem. Select chooses the tab as a click does, without moving the focus; AddToSelection of another tab and
RemoveFromSelection of the selected one return `UIA_E_INVALIDOPERATION`; SetFocus chooses the tab and focuses the tab
control. A focused tab control's focus element is its selected tab, and each tab reports its place among the visible
tabs as PositionInSet and SizeOfSet. A header scrolled out of the strip is offscreen,
and a closed or hidden tab's element is gone. A change of tab raises ElementSelected and the IsSelected changes, and a
tab added, closed, hidden, moved or renamed invalidates the structure. A tab dragged to a new place (W5.9) moves once,
at the drop: during the drag nothing is published (the order, the selection and the records are unchanged, and a
query of a tab's rectangle reads where the strip shows it), except a geometry change when the strip auto-scrolls; the
drop publishes the move through the tab control's layout. Escape cancels a drag while the tab control has the focus, and a
touch or pen contact drags a tab through the same handlers as the mouse. A page indicator with at least
two pages is a Slider element whose RangeValue is the page, from 1 to the page count; SetValue chooses the nearest
whole page as an arrow key does and refuses a value outside the pages. Its name is the application's: it no longer
replaces it with an English "Page 2 of 5".

Enabled state includes visible ancestors: a disabled container disables its retained descendants for UIA
properties, actions and focus, including Tree items, Grid fragments and text-range selection. Owner-thread
execution rechecks that state and reports `UIA_E_ELEMENTNOTENABLED` before invoking consumer behavior.
Queries remain available, and enabling the ancestor again permits actions on the same live identities.
Native text-service locks use the same effective-interaction rule.
This is not a claim of consumer screen-reader acceptance.



RedXe's adapter supplies widget-local physical coordinates; EmbeddedHost converts them to DIPs exactly once. It extends the generic input
contract to distinguish capture by a control from page-pan arbitration, and forwards Move/Up/Cancel for the captured
pointer. One accepted slider Down owns the gesture; edge navigation retains its reserved region. Cancel on hide,
capture loss, detach and invalidating geometry changes; no volume setter on cancellation.

Keyboard, focus, text and UIA are implementation gates, not optional polish. DxUi.lib supplies embedded text
snapshots, application-side TSF/clipboard services and lazy embedded UIA attach; those library APIs are supported
in `capabilities.json`. The host still owns OS focus, message routing and HWND association. Bounded COM/POD
transport to a plugin tree is a consumer adapter. No top-level HWND, `DxUi::Control*`, `std::function` or
STL string crosses the RedXe ABI. Clipboard and text-service behavior use explicit host requests.

An optional accessibility mechanism exposes virtual-child providers to the application's UIA root through
`EmbeddedAccessibilitySite`. Record interfaces, ownership, UI-thread marshalling, generation invalidation,
screen-coordinate transforms, and provider behavior after detach. A surviving assistive-technology reference must
never dereference a destroyed control or unloaded owner. Hidden controls and background modal contents leave
navigation; labels, Toggle, RangeValue, selection, text/value and live-state patterns must agree with visible
confirmed state. Library synthetic tests cover the attach API. End-to-end RedXe routing, real IME/touch/screen-reader
acceptance and matched text/UIA performance remain RedXe AV release gates (`embedded-host-text-uia-bridge`).

DxUi must support preview-versus-commit slider events, keyboard steps, cancellation, and externally acknowledged
values. The old `SetOnValueChanged` alone does not establish AV's commit-on-release behavior. AV commands remain in
the plugin; visual changes do not themselves mutate Windows devices. At least one real touch/IME/screen-reader
verification supplements synthetic tests.

### Current library input surface

Editors take the characters a keyboard types and leave the system its own. AltGr arrives as Ctrl+Alt: it runs no Ctrl
editing shortcut and types its character. Alt alone types nothing in an editor; a window host offers a `WM_SYSCHAR` to the
mnemonics and leaves one that names none to `DefWindowProc`, so Alt+Space opens the window menu and a menu bar takes its
access keys, as over a Win32 edit control.

A control that a key press invokes leaves a press with Alt held to the system and the application. Button, Toggle,
Checkbox, RadioButton and ColorSwatch act on Space and Enter (Checkbox on Space only; Toggle and Checkbox also on Left
and Right) only while Alt is not held, and report the press not handled otherwise: Alt+Space opens the window menu
without invoking the focused control, and Alt+Enter and Alt+Left reach the application. A ComboBox that is not
editable opens and closes its list at Space and Enter the same way, only while Alt is not held. AltGr is Ctrl+Alt and is
left alone the same way. Ctrl and Shift change nothing: the press acts as without them. The drop-down keys pressed with
Alt held stay the control's: Alt+Down on a Button with a drop-down, Alt+Down and Alt+Up on a ComboBox. F4 opens a
Button's drop-down, and opens and closes a ComboBox's list (editable or not), only while Alt is not held: Alt+F4 is
reported not handled, so the window closes.

Wheel scrolling honours the user's lines per notch, `WHEEL_PAGESCROLL` included, in Grid, Tree and a multiline
TextField through one shared reading. A window host refreshes it on `WM_SETTINGCHANGE`, which it leaves to the
application's window procedure as well; an embedded host refreshes it before each wheel event it dispatches. Grid sums fractional precision-touchpad deltas without losing or rounding them up (see
[controls and layout](UI_ControlsAndLayout.md)). Tests replace the setting through `DebugSetWheelScrollLinesForTest`,
never by changing the user's setting.

EmbeddedHost dispatches pointer Down/Move/Up/Wheel/Leave/Cancel, keyboard down/up and character events to its retained
tree, with stale-focus/capture pruning. A `Move` reaches a control once, as a window host's `WM_MOUSEMOVE` does: with no
captured control, the hover update delivers it to the hovered control and the dispatch does not deliver it again, and
`DispatchPointer` returns that control's `OnMouseMove` result, false when no control received the move (none under the
pointer, one not enabled, or a hover callback that changed the tree first); a captured control receives it through the
dispatch alone. A move on a control a contact's capture slot holds is consumed and returns true. A second Down on the same control within the system double-click interval and a
16 DIP slop calls `OnMouseDoubleClick` (word selection, row activation) instead of `OnMouseDown`. Pointer Down/Move/Up/Wheel switch the host to pointer modality so keyboard-only
focus chrome does not appear on a touch. They also record the event's `PointerEvent::pointer` (the mouse when the
application names none), which `ControlHost::GetPointerDetails` reports to the control that handles it (see
[touch and pen contacts](#touch-and-pen-contacts)). A window host
records the device of each mouse message it handles from the thread's extra message information: Windows marks a message
it promoted from a touch or pen contact with 0xFF515700 in the upper 24 of its low 32 bits and sets 0x80 for touch
(`PointerDeviceFromMessageExtraInfo`), and anything else is the mouse. Hit-testing stays valid while the cached surface is paint-dirty. A changed interaction revision makes a new hit
incoherent until the next preparation. Keys, characters and text-service calls hit-test nothing and reach the focused
control, which interaction pruning keeps current, so a changed revision does not refuse them: only a hidden, suspended
or never-prepared view, or one whose input a failed callback suspended until its next preparation, does. Refusing them
lost typing, such as the character after one that showed a validation message or the second half of a surrogate pair. A drag already captured continues when some other control's bounds change and
the captured control stays in the tree and unmoved, with it and every ancestor enabled and visible. Moving, hiding,
disabling or removing the captured control, hiding or disabling an ancestor, or resizing the view, cancels that drag.
The next preparation applies that rule; input dispatched while the bounds revision is still unprepared cancels the
drag, so a consumer applies pane layout on its next preparation rather than inside the change callback.
WindowHost applies the same rule at message entry: a captured control that is still in the tree but no longer
interactive receives `OnCaptureLost` (its drag reports Cancel) instead of losing the capture silently.
For capture forwarded through one or more ScrollPanels, availability MUST be checked on the innermost live
gesture owner and every ancestor, rather than only the panel holding host capture. Cancellation MUST reach that
owner exactly once, restore its draft and prevent a later move/release from committing it. The forwarded gesture
record remains resolvable while the child is hidden or disabled so `OnCaptureLost` can reach it; lifetime and
tree-membership checks still reject retired pointers before dereferencing them.
Embedded preparation and coherent pointer-input admission MUST apply this same gesture-owner availability rule.
A press during a captured gesture goes to the captured control, and the release of that second button keeps the
capture: only a release that leaves neither the primary nor the secondary button down ends it, so a right-click while a
slider's thumb is held neither ends the drag nor strands it. EmbeddedHost, which has no secondary-button action, applies
the same rule to a middle press the captured control accepts; the
[embedded contract](../Rendering/Rendering_EmbeddedD3D11.md) states its button mask. Both hosts deliver the middle
button's release to the captured control, or else to the control under the pointer, through `Control::OnMouseMiddleUp`
(the default declines); a held capture consumes that release either way. A ScrollPanel forwards it to its child as it
forwards the press ([controls and layout](UI_ControlsAndLayout.md)). A ScrollPanel retains the forwarded gesture owner through its own-button release callback; after that callback it clears only the unchanged forwarded gesture. A release handler MUST NOT release a newer capture selected by a callback. An unhandled press clears the focus only when it continued
no captured gesture and moved no focus itself, so a container that forwards presses (ScrollPanel) does not blur a child
that focused itself on a press it then declined. A control with no meaning of its own for a double-click treats it as a
press: a second right-click within the double-click time opens a Grid's, Tree's or ComboBox's context menu again, and a
second click on a Tree's or ScrollPanel's scrollbar pages or grabs again.
Native capture acquisition is synchronous and reentrant: `SetCapture` can deliver `WM_CAPTURECHANGED` to the
previous HWND before the initiating input handler returns. The previous owner's `OnCaptureLost` callback may replace
the initiating host's root and retire the control that requested capture. Controls MUST publish pending capture
state before transfer, retain a weak lifetime across it, and revalidate both lifetime and current host ownership
before later member access or callbacks. A retired requester consumes the original input without continuing against
the replacement tree. This does not extend to destroying the owning host during its own callback: a host that is
dispatching an input still reads itself after the control returns, also when the control has moved to another host
meanwhile. The application MUST keep that host alive until its dispatch has returned.
An embedded invalidation may synchronously request preparation and retire or rebind the Tree. A Tree input handler
that continues to a reorder or invoke delegate MUST revalidate its lifetime and model/host binding after that wake.
Native mouse-leave contains ordinary hover and leave callback failures before clearing the old tooltip; if a callback
replaces the interaction tree, the old leave MUST not clear the replacement's tooltip.
ControlHost retains native Win32 TSF/IME and UIA behavior, exercised by the
ported suites. EmbeddedHost owns no OS-focus HWND. Application-side `TextInputServices` borrows the caller's HWND;
`AttachAccessibility` publishes providers without creating one. Cross-plugin COM/POD transport, composition/IME
routing through a consumer host, and real assistive-technology attachment remain RedXe AV release gates
(`embedded-host-text-uia-bridge`). Native popup windows are a Win32-host capability; embedded consumers use
ComboBox/PopupLayer overlays or host-owned menu services.

Slider::SetOnChange reports Preview while dragging and exactly one Commit on accepted release, including an
unchanged final value. Capture loss, Escape, hiding or detach reports Cancel and restores the initial value. Keyboard
steps report Commit. Hover and press ease painted chrome only: a 6 DIP track, inner thumb 14→20 DIP hover and 20→16 DIP
pressed, inside a fixed 24 DIP gray chrome disc. A drag that a touch contact began (`ControlHost::GetPointerDetails` at the
press) also eases in a 48 DIP touch halo and eases it out after the release; Cancel removes it at once. Touch has no hover:
a touch press and its release move the inner thumb between its rest and pressed looks directly, and a slider a touch left
hovered shows the hover look only once a mouse or pen moves over it. The 48 DIP hit
band and 24 DIP grab radius do not change with hover, press or the halo. Keyboard steps and
RequestValue ease the painted thumb to the committed value, then stop requesting ticks; so does a press on the track that
jumps the thumb. From the first pointer move of a drag, and on a SetValue that changes the value, the painted position snaps
so neither the pointer nor live acknowledgement can lag. Under the `Remove` form of reduced motion every visual snaps and
no slider tick is requested; under `Reduce` the inner thumb's and the chrome disc's colors and the focus ring's
opacity still fade, the touch halo fades in at its full size at a touch press and is gone at once at the release, and the
thumb's size and place snap.
The halo's 48 DIP target is clipped to the Slider bounds and any active ancestor viewport and host clips; hit testing stays
within the declared control bounds, and popup/menu overlay layers paint above it. Give the Slider 48 DIP of cross-axis room
to show the full halo while keeping neighboring content outside its bounds.
SetValue updates from externally acknowledged state without firing an input callback; an acknowledged value equal to the
accepted target changes nothing, so a pending animation toward it continues (two-way binding). Existing
SetOnValueChanged remains the legacy live-value observer; AV uses SetOnChange and calls the OS setter only on Commit.
Callback-driven root replacement is supported and covered by a regression test.

### Touch and pen contacts

A host tells a control which pointer it is handling through one shape in both hosts, `PointerDetails`
(`ControlHost::GetPointerDetails`, plan item W5.8): the device (mouse, touch or pen), the contact's pointer id (0 for the
mouse), the pen's pressure (0 to 1, the digitizer's 0..1024 divided by 1024, so exact) and tilt in degrees, whether
Windows judged a touch contact intentional (`confident`), and the pen's barrel button and inverted (eraser) end. A control
reads it during the callback of the event; `GetPointerDevice` is its `device`. An embedded application passes it in
`PointerEvent::pointer` (API revision 6); a mouse event leaves it at its default.

A window host handles `WM_POINTERDOWN`, `WM_POINTERUPDATE`, `WM_POINTERUP`, `WM_POINTERENTER`, `WM_POINTERLEAVE` and
`WM_POINTERCAPTURECHANGED` for touch and pen pointers of its client area, and marks them handled, so `DefWindowProc` never
sees them and Windows promotes none of them to mouse messages. The mouse stays on mouse messages (the host never calls
`EnableMouseInPointer`), and so do a touchpad and any pointer Windows no longer knows; non-client pointer messages,
`WM_POINTERWHEEL`, `WM_POINTERHWHEEL`, `WM_POINTERACTIVATE` and `WM_TOUCHHITTESTING` stay with `DefWindowProc`. Menu popup
windows keep Windows' promoted mouse messages; `ComboBox` lists and tooltips are overlays in the host's window and follow
these rules. A mouse message that Windows did promote (from another window's contact) still names its device as before.
While a DxUi menu runs its modal loop, a touch or pen contact on any window of the thread but a menu popup goes through
the menu's router as the mouse would and is eaten, never reaching the controls behind the open menu: its press as the
button press (outside every popup it dismisses the menu), its moves in contact as moves, and its lift as the release of
the button its press decided. Only the lift of the contact whose press opened the menu (the contact a host of the thread,
native or embedded and whatever its window, was delivering when the menu opened; none when the menu opened at a
contact's own end, as a long press or a release-opened menu does), or of a contact whose press the loop routed, is such a
release and may be the ignored initial release; another contact that was already down when the menu opened only ends its
own gesture at its lift. The contact whose press opened the menu is held as a mouse button would be: its lift is the
initial release, recognised by its id, so the menu stays open at that lift (it invokes no row and dismisses nothing, even
while another press that began in a popup is held), and that lift is not delivered to the application (no window
procedure and no control receives it; the contact's host learns that it lifted, silently, or as a capture loss for a
contact that already held a gesture), as the application never sees the release of a mouse press that opened a menu. It
uses up the ignored initial release of the button its press decided, which the menu keeps from the loop's start, so a
host that no longer knows the contact (a capture change or a cancel ended it) or a barrel released before the lift
changes nothing. That contact's `WM_POINTERLEAVE` on a window no DxUi host serves is still delivered, so an embedding
application sees its Leave without its Up. The opening contact is the one a host was delivering when the menu opened;
code that runs inside a contact's handler outside any host's delivery (a timer procedure, a COM or UI Automation call, a
message to a window no host serves) still counts as that contact, so a menu it opens names that contact as its opening
contact. The
lift of a contact the window's host tracks as pressed (a pen's barrel press whose handler opened the menu) is handed to
that host silently, so the press takes no capture after the loop; a contact that
already held a gesture ends it as a capture loss. A hovering pen's messages during the loop are eaten (no hover, no
tooltip behind the menu). The rest of a contact whose press the loop ate reaches the host as a contact whose press it
never saw. On a window of the thread that no DxUi host serves (an embedding application's window, a foreign child
window), a contact's lift and leave still reach the window's procedure after the loop has used them, so a gesture that
began there before the menu opened ends there too; a press there still dismisses the menu and is eaten.

- **Contacts.** A host tracks each contact from its press (a pen also from its first hover move) until it lifts, leaves
  or is canceled; at most 10 at once in either host. A contact the host does not track (one beyond the 10, one whose
  press the host never saw, one a cancellation or reset ended while it is still down) is consumed: it reaches no control
  and never acts as the mouse (an embedded host's `DispatchPointer` returns false for it; there a pen move carrying
  pressure or a held button is in contact, so a pen whose `Down` never arrived never starts hovering). Pointer id 0 names no
  contact (the mouse, or a pointer the application cannot name): it is never tracked and acts as the mouse. A press for
  an id the host still
  holds as pressed (an end that never reached the host, or an id Windows reused) first ends the old contact as a capture
  loss and then starts a fresh one. Before a press's role depends on another contact, and before it consumes a mouse
  message because a contact is pressed as primary, a window host asks Windows whether that contact still exists, and
  ends one Windows no longer reports as a capture loss (the mouse message is then handled as usual).
- **Roles, decided at each press.** A contact that presses while no other contact is pressed as primary, no mouse
  press holds the host's capture and no mouse press a control handled is still held (a middle press takes no capture)
  is the primary contact: its messages become the mouse messages promotion would have made (press, move, release at its
  point), with its details, and use the host's own capture, hover, focus, overlay dismissal, click counting and the
  mouse's control callbacks. Any other press is secondary, so a held mouse press's release still reaches its control. Only
  a mouse press a control handled is held: one on empty space, a refused press and a consumed press hold nothing. The
  press is marked held before its control's handler runs, so a clear inside the handler (a deactivation, the end of a
  menu loop it ran) sticks; a press its control did not handle, whose control is gone, or (window host, left and right
  press) that no longer owns the pointer after its handler puts back what was held before it, so an earlier held button
  stays held. It is held until a mouse release leaves no button down (a window host: also a client `WM_MOUSEMOVE` with no
  button down, except a move during tooltip inspection), a mouse `Cancel` (embedded) or a reset; a window host also
  forgets it at its deactivation (`WM_ACTIVATE` inactive, `WM_ACTIVATEAPP`), at its own loss of capture
  (`WM_CAPTURECHANGED` with no window gaining it) and at `WM_MOUSELEAVE` while it holds no capture, including the leave the
  host sends itself at a non-client move. A DxUi menu loop that ends clears it in the host that was delivering when the
  loop began (whatever it delivered), otherwise in the owner window's host, since the popup's capture took the release. The host keeps that state itself, so a host that never sees a contact allocates no contact table. A pen that lifts keeps
  hovering, as any hovering pen, even when its press was refused; its next press is decided afresh. A hovering pen gives
  the host's hover only while no primary contact is pressed and no capture is held. A contact does not move the cursor, so the host arms no mouse-leave tracking for it.
- **Button and keys.** A contact's button is decided at its press: the pen's barrel button makes it the secondary
  button, in both hosts and both roles, and the contact keeps that button for its moves and its release whatever the
  barrel does meanwhile. The keys a control reads are the keyboard's modifier keys (a window host: Windows' key states;
  an embedded host: `PointerEvent::modifiers`) with the contact's button while it is in contact, built the same way for
  a primary and a secondary contact.
- **Separate capture.** A secondary contact hit-tests its own target and holds that control as its own capture, which
  the host revalidates through the control's lifetime token at each event. One control serves one pointer at a time: a
  control the host's capture or a contact holds takes no second gesture. Another pointer's press on it (the mouse with
  any button, the primary contact or a secondary contact) is consumed, and that pointer stays refused until it ends: a
  contact's later moves, release and long press, and the mouse's moves and releases until all its buttons are up, reach
  no control, even after the holder let go; another pointer's hover over it never drives its gesture. The mouse and the
  primary contact share the host's capture, so while a contact is pressed as primary every mouse move, press (left,
  right, middle, double click) and release is consumed in both hosts (the wheel is not), and the rest of a mouse press
  consumed that way stays consumed after the contact lifts until its buttons are up; while the mouse holds the capture
  a new contact is secondary. A consumed press forgets only its own pointer's pending double click. A `ScrollPanel` is
  one control: while one pointer's gesture goes through it to a child, another pointer's press on any of its children is
  consumed. A press whose contact lifted inside the press handler's own nested loop (a context menu) leaves no capture
  and no slot, in both hosts, for a primary and for a secondary contact. While the
  host calls a secondary contact's control (and only then), `GetCapturedControl`, `CaptureMouse` and
  `ReleaseMouseCapture` act on that contact's capture slot, never on the primary gesture or the window's mouse capture;
  a message dispatched re-entrantly inside that call (a nested message loop) resolves to its own contact or to the
  host's capture. Outside a pointer event, controls ask the host whether any pointer (the host's capture or a contact)
  holds them, and release their own slot (Escape, a hidden tab, a model change). A secondary contact does not take
  focus, dismiss an open overlay, count double clicks or give the hover.
- **Hover and leave.** The contact whose events last gave the host's hover (the primary contact, or a hovering pen)
  owns it; only its `WM_POINTERLEAVE` (embedded: `Leave` with its id) becomes the mouse's leave. Another contact's leave
  changes nothing for the others. Windows sends no `WM_POINTERLEAVE` while a contact is maintained, so a leave never
  ends a pressed contact. A contact that owns the hover and ends without a leave (canceled, or its capture moved) ends
  that hover with it.
- **Ending.** A contact Windows cancels (`POINTER_FLAG_CANCELED`: a palm or a lost contact), or whose capture Windows
  moves (`WM_POINTERCAPTURECHANGED`), or that Windows no longer knows, ends as a capture loss: its control receives
  `OnCaptureLost`, never a release or click. A move a paced host still holds for the contact is delivered first. A
  control a contact holds that leaves the tree (`Panel::TakeChild`, a removed tab page) is told it lost its capture
  while still in the tree, and the contact never reaches it again; one that becomes disabled or hidden is canceled at
  that contact's next event. Every capture ends, each control told once and none installed again, when another window
  takes the window's mouse capture (`WM_CAPTURECHANGED` naming another window; the host's own `ReleaseCapture` ends only
  the mouse and primary gesture), at `WM_CANCELMODE`, when the window is deactivated, and when the host's interaction
  state is reset (detach, a new root).
- **Palm rejection.** While a pen is in range, a new touch contact is a resting hand: the host consumes it and no
  control sees it. Windows' `POINTER_FLAG_CONFIDENCE` is reported as `confident`.
- **Long press.** Handling `WM_POINTER` ends Windows' press-and-hold right click, so a window host makes its own, decided
  when the contact lifts, from the pointer samples' times (no timer): a primary touch contact that stayed within 8 DIP of
  its press, lifts at least 800 ms after it, kept its capture, and saw no other press meanwhile first cancels its press
  (`OnCaptureLost`), then presses the secondary button at the press point and releases it unless the right press's
  handler ended the contact meanwhile (a capture change or a cancel inside its loop), so a context menu opens as for a
  right click. The long press is
  refused, and the lift is the press's ordinary release, when the pressed control (the one holding the capture, or the
  child a `ScrollPanel` forwards the press to) declares its press a held gesture: a `Slider` set or dragged at the press
  (track or thumb), a `Splitter` drag, a `ColorPicker` drag, a scrollbar thumb drag (`ScrollPanel`, `Grid`, `Tree`,
  `RichTextEditor`, a `ComboBox` list), a `Grid` column resize or reorder drag, a started touch or pen pan of a
  `ScrollPanel`, `Grid` or `Tree` ([scrolling feel](#scrolling-feel)), and a `TextField`'s password reveal
  button held by a pointer (a key holding it refuses nothing). Text content (`TextField`, `RichTextEditor`), buttons and other presses keep the long press; an application's
  own control cannot declare a held gesture, so it keeps it too. Nothing happens while the contact is held, so holding a
  thumb still and then dragging is an ordinary drag.
  The 800 ms and 8 DIP are DxUi's values (Windows documents neither its hold time nor its tolerance). A pen has no long
  press: its barrel button is the secondary button. An embedded host has no long press: a touch held still and lifted is
  an ordinary click there.
- **Double tap.** A primary contact's taps count as the mouse's clicks, with the system's double-click time and
  rectangle; Windows documents no separate tolerance for touch.

An embedded host routes `PointerEvent`s whose `pointer.device` is touch or pen and whose `pointer.id` is not 0 by that
id, with the same roles; it cannot ask Windows whether a contact still exists, so it trusts the application's events.
`Cancel` or `Leave` with an id ends that contact only, and a touch while the application's pen is in range is not
handled (`DispatchPointer` returns false). A `Cancel` that names no contact (the mouse's, or an application releasing
its capture) is the mouse's: while a contact is pressed as primary it is consumed like the mouse's other input and the
contact's gesture goes on; otherwise it ends the mouse's gesture. A live secondary contact's gesture goes on either way.
Such a `Cancel`, and every reset of the host's contacts (detach, hiding, a surface or interaction change), also ends a
mouse press that was consumed, whose release may never come: the mouse hovers and presses again. A mouse event the
application dispatches inside a contact's handler names no contact: a press there that a control handles takes the
host's capture, as in a window host. A DxUi menu opened inside a contact's `Down` handler has that contact as its
opening contact, as in a window host: the menu stays open at its lift, and that lift is not delivered to the application
(the menu loop takes it from the application's window); the host learns that the contact lifted (silently, or as a
capture loss for a contact that already held a gesture, for example a menu opened from a `Move` handler), so it tracks
no contact and holds no capture after the loop, and an `Up` for that id afterwards reaches no control. The contact's
`Leave` on the application's window still reaches it during the loop, so the application sees a Leave without its Up.
The application ends a contact's gesture with that contact's own `Cancel`. It must end every contact it routes with that
contact's `Up` or `Cancel`: a contact whose end never arrives stays tracked, and pressed as primary it keeps the mouse
consumed and makes every later press secondary. What recovers the host is a `Down` for the same id (the old contact ends
as a capture loss and the press starts anew), that id's `Cancel`, `Detach`, and every reset of the host's
pointer state (hiding the view, a new size, DPI or surface, a tree or interaction change that a preparation must
acknowledge). A mouse `Down` (or `MiddleDown`) a control handled must likewise be ended by its `Up` (`MiddleUp`) or a
`Cancel`: the embedded host sees no button state in a move, so until then a touch or pen pressed meanwhile is secondary.
Counters: `promotedMouseMessages` counts mouse messages a window host handled that Windows promoted from a contact, and
`pointerContactMessages` the pointer messages it handled as contacts.

### Scrolling feel

How a scroller moves under the wheel, a touchpad, a finger and a pen (plan item W5.7). One private helper
(`src/Controls/DxUi.ScrollMotion.h`) holds it for `ScrollPanel`, `Grid`, `Tree` and the wheel of `RichTextEditor`; the
scroller keeps its own content arithmetic and reads the helper's offset at each frame. Offsets are DIP in `double` inside
the helper, `Grid` and `Tree` (content beyond 2^24 DIP keeps every pixel; only the on-screen difference between a row's
offset and the scroll is narrowed to `float`); the public `float` accessors stay, and `GridVisibleWorkMetrics::verticalScrollOffsetDip`
reports the `double` offset.

- **Wheel notch.** A whole multiple of `WHEEL_DELTA` is a notch: it moves the scroller's target by the user's wheel lines
  (`SPI_GETWHEELSCROLLLINES`, W1.2; one screen at a time scrolls the rows the viewport shows) times the line (a `Grid` or
  `Tree` row, 1/3 of a `ScrollPanel`'s scroll step, 16 DIP in a `RichTextEditor`), and a `SpringSpatial` motion
  (response 0.45 s, damping 0.78) carries the offset there. Notches in flight accumulate on the target; the spring keeps its
  value and velocity continuous when retargeted, and the target is the exact sum of the notches however long the wheel is
  held (each retarget re-anchors the spring at its current value; the target is kept in double), and a notch during a fling or a bounce continues from that motion's value
  and velocity. The wheel never overscrolls: the target is clamped to `[0, maximum]`, and at an edge the wheel is not
  handled, so an enclosing scroller may take it. A notch during a bounce starts its spring where the content is drawn,
  overscroll included: the picture moves continuously from there to the target (no jump to the edge), never further
  outside the range than where that spring started and never past the other bound. A notch whose target is already at the bound chains so even while the
  spring still moves toward it.
- **Fraction of a notch.** Any other delta (a precision touchpad, a high-resolution wheel) moves the offset at once by
  exactly `-delta / WHEEL_DELTA * lines * line`, so a run of fractions sums to the distance of their total to within float
  rounding; during a notch's spring it shifts the whole motion (drawn value and target) by that distance. A fraction that
  arrives during a bounce and points into the range lands the content at the bound at once and applies its distance
  from there; one that points outward (past the bound the content bounces back to) moves nothing: the bounce runs on and
  the wheel goes to an enclosing scroller.
- **Grid by pixel.** `Grid` scrolls by pixel under the wheel and a pan; an offset they placed is kept as it is through a
  resize, a refresh or a fling. Keys, the scroll bar's track and the application still land on a row boundary, and a key
  that moves the focus brings the focused row fully into view. A key or a thumb drag moves at once and stops any motion.
- **Touch and pen pan.** A primary touch contact, or a pen without its barrel button and not inverted, pressed in a
  scroller that can scroll is a pending pan. `ScrollPanel` dispatches the press to its child as before; `Grid` and `Tree`
  defer the press of a contact on a row to its release (a tap replays it there, a double tap as a double-click), so a pan
  selects nothing; the deferral covers a `Grid` group header and a `Tree` expander as well. A model replaced (`SetModel`)
while such a press waits replays no tap at its release (the contact may still pan). Once the contact has moved more than 8 DIP (the long press's tolerance) along an axis the scroller can
  scroll, the scroller takes the gesture: the child that was pressed is told it lost its capture (`OnCaptureLost`, no
  click), the scroller captures the pointer (unless an enclosing scroller that forwards the gesture already holds it), and
  the content follows the contact exactly from that point (no jump). `Grid` drops its hovered row and its tooltip then. A pan
  keeps to the axis it started on. Once a pan has started there is no long press: the moved contact is never a hold, and
  the scroller declares its started pan a held gesture besides. A pan still within its slop is not one. A
  still contact on scrollable content with no held-gesture child still gets the long press. A second contact during a pan
  is ignored (no pinch). The mouse never pans; a wheel during a pan moves the offset at once.
- **A press on moving content.** A contact pressed while the content moves (a fling or a bounce) catches it where it is
  drawn, overscroll included (no snap to the edge), and activates nothing: `Grid` and `Tree` replay no tap at its
  release, and `ScrollPanel` does not dispatch the press to its child. A pan from there continues from that position. A
  mouse press of any button (left, right or middle; each press of a double or triple click), and a press on a scroll bar
  (its thumb included), stops the motion where it is and then acts as usual. In a `RichTextEditor` a press of any button
  stops the wheel spring where the text is drawn before it hits that text, so the caret goes where the user pressed on
  what was shown.
- **A pan ends inside the range.** Any key delivered to a `Grid` or a `Tree` during its pan or pending pan (one the
  control does not handle included) ends it: the content lands inside its range at once (no spring, no fling), and the
  key then acts as usual. A wheel spring or a fling stops only for a key the control handles (one that moves the
  selection or the view): the content then moves from where it is drawn. A modifier alone (Ctrl or Shift held, and
  their repeats) or any other key the control does not handle leaves a spring or a fling running to its end. A
  `ScrollPanel` receives no keys: a key does not end its pan. A pan whose pointer capture went away without a
  capture-loss callback (another window or the application took it) is dropped at the scroller's next press, which the
  scroller then handles as a fresh press: the content rests inside its range. A `Grid`, `Tree` or `ScrollPanel` that
  leaves its host, is hidden or is disabled (itself or through an ancestor) while a pan is pending or started, or while
  it is drawn overscrolled (a pan's or a bounce's rubber band), ends that pan at the change, at once and without
  animation: its content lands inside its range, it asks for no frame, its pan is no held gesture, a later move of a
  pointer with the same id pans nothing, and a later wheel notch runs the spring. A pending pan whose press no longer
  owns the pointer when the press returns (a child's handler let the contact go) takes no capture.
- **Vertical only.** A touch or pen pan moves the vertical axis only. A contact that leaves the slop sideways (more
  horizontally than vertically) on a `Grid` or `Tree` row is neither a pan nor a tap: the deferred press is dropped and
  nothing is selected. A `RichTextEditor` is not panned by touch; inside a `ScrollPanel`, a vertical touch drag on a text
  control pans the panel.
- **Tree rows are not reordered by touch.** A touch drag on a `Tree` pans and never reorders rows; reordering stays with
  the mouse. A pen without its barrel button and not inverted pans the same way and never reorders; a pen with its barrel
  button pressed, or inverted, takes the mouse's path, where a reorder drag can start. The reorder drop indicator follows
  the rows a wheel spring moves under a still pointer at every frame.
- **Children that keep their drag.** The scroller asks one private query (`Detail::ControlKeepsDragAlong`) before it takes
  a gesture; a child that answers yes keeps the drag: a `Slider` along its own orientation, a `Splitter` along its axis
  (a horizontal splitter drags vertically), a `Grid`, `Tree`, `ScrollPanel` or `RichTextEditor` that can scroll along that
  axis itself, and for a pen any `TextField`, `RichTextEditor` or `ComboBox` (a pen drag selects text). Subclasses of
  these classes answer as their base does. A scroll bar thumb drag in progress (`ScrollPanel`) is never taken.
- **Chaining at the bound.** A pan chains as the wheel does. When the slop is crossed, a nested scroller that cannot move
  in the drag's direction (it rests at that bound) does not keep the drag: the nearest enclosing scroller that can move
  that way takes it. When none can, the nested scroller keeps it and rubber-bands.
- **Fling.** At the contact's release the velocity is the least-squares slope of the pan's samples within the last 100 ms
  (at most 8, the release instant included), on the pointer's own sample times (`PointerDetails::timeUs`). A contact held
  still for 45 ms or more before it lifts does not fling. A release slower than 50 DIP/s does not fling; a faster one is limited to 8000 DIP/s and decays exponentially:
  `x(t) = x0 + v0 * tau * (1 - e^(-t / tau))`, `tau = 0.325 s`, until the speed falls to 10 DIP/s
  (`t_end = tau * ln(|v0| / 10)`). A fling that reaches an edge ends there; when the scroller shows a rubber band it bounces:
  a `SpringSpatial` motion from the edge, launched with the speed the fling had there, back to the edge.
- **Rubber band.** Only along an axis that can scroll, and only under a pan or a fling's bounce, the overscroll `o` past an
  edge is drawn as `b(o) = o * c * D / (|o| * c + D)` with `c = 0.55` and `D` the viewport's dimension. It is invertible
  (`o = b * D / (c * (D - |b|))`), so the pan keeps its raw position: a reversal moves the content at once with no dead
  travel, and a pan that starts during a bounce continues from it. At the release an overscroll springs back to the edge
  with `SpringSpatial`. An overscroll is a displacement of the picture only: what the application reads is always inside
  the range (`ScrollPanel::GetScrollOffset` and its scroll-changed callback, which is called only when the offset it
  reports changes: not while only the overscroll changes, nor when a content height or a viewport resize only clamps an
  overscroll; `Grid::GetVisibleWorkMetrics`). Painting, hit testing, popup placement and accessibility bounds follow the
  drawn content, and so does every anchor mapped out of a ScrollPanel (context menus, tooltips, caret, IME and
  text-service rectangles: `RenderEffectsAccess::ToHost` reads the drawn offset).
- **Reduced motion.** A notch moves at once, a release stops where it is (no fling), a pan never overscrolls, and any motion
  in flight lands at its next frame.
- **Frames.** Only a wheel spring, a fling or a bounce asks for frames; at rest a scroller asks for none. `Grid` and `Tree`
  ask through their tagged motion (held while unseen, W3.4); `ScrollPanel` and `RichTextEditor` through
  `RequestAnimation`. A `ScrollPanel`'s motion advances in `Panel::Tick`: a subclass that overrides `Tick` must call its
  base class's `Tick` (`ScrollPanel::Tick` or `Panel::Tick`); one that calls neither stops the panel's scroll motion (a
  notch, a fling or a bounce never moves the content and never lands). The same holds, as before W5.7, for `Grid` and
  `Tree`, whose `Tick` runs their motion. A control removed, hidden or moved to another host mid-motion is not ticked there again; its motion
  lands when it is next ticked or touched. A motion ticked on a clock behind its start (another host's) lands at once: a
  wheel spring on its target, a bounce on its edge, a fling where it was last drawn (inside the range).
- **Edge fades.** `Grid` and `Tree` (with its own background) paint a fade of `ThemePalette::scrollEdgeFadeDip` (16 DIP;
  none in High Contrast, whatever the palette's value) at the viewport's top and bottom over content scrolled past them, in their background colour, in 8
  solid bands from 0.85 opacity at the edge. A fade grows with the distance scrolled past its edge, full past its depth.
  It is a wash toward the surface background painted over the content, not an alpha mask: content of another colour
  behind a transparent scroller does not show through it.
- **Popups.** `ComboBox` lists and menu popups keep their position models (a whole item; a menu's offset). A `ComboBox`
  list's rows, hit test, pages, revealed row, scroll clamp and scroll bar thumb come from the private list extents (W10.1):
  its position is an item boundary, and a paint, a hit test or a key reads only the rows it shows and finds a row's place
  in the filtered list by a binary search, whatever the item count. A `ComboBox` list scrolls the user's wheel lines of items per notch, and a touchpad's fractions move an item as soon as they add up
  to one item's share of a notch (`WHEEL_DELTA / lines`); a turn the other way starts over. A menu popup scrolls one item
  per notch and a fraction of a notch its share of an item, at once. A menu popup's row rectangles, row at a point, scroll
  range, clamp, first painted row and revealed row also come from the private list extents, over its rows of different
  heights (separators, headers, sliders, described rows) with its padding at both ends; its offset is computed in double
  and kept rounded once to a float. Its paint, hit test, reveal and clamp read a number of rows that does not grow with the
  item count; building its rows once per open, measuring its rows and its accessibility children stay proportional to it.
  `TextField`'s multiline wheel already accumulates notches with the user's lines.

`PointerDetails::timeUs` is the event's sample time in microseconds on the pointer clock (`QueryPerformanceCounter`): a
window host reads it from `POINTER_INFO::PerformanceCount`, else `dwTime`, and stamps a mouse message or an event without one
at dispatch; an embedded application may pass its own (`0` lets the host stamp it). The embedded host stamps such an
event from the application's clock (the time of its last `Tick`, in microseconds), never from `QueryPerformanceCounter`,
so samples with equal stamps give no fling. Only the release velocity reads it.

### Pointer hit result

A host finds the control under a pointer once per pointer event and answers the event's cursor query, hover and dispatch
from that one hit result (plan item W2.9). The result is the control the host hit test returns (an overlay, else the
deepest interactive control); a control's own sub-hit (a `Grid` column edge, a `ComboBox` popup row, a `ScrollPanel`
child) stays inside that control and is not cached.

- **One event.** A window host opens the event at a client-area `WM_SETCURSOR` for its own window (not one a child window
  forwards), which Windows sends while it delivers a mouse message. Its point is the screen point of the `WM_NCHITTEST`
  of the same delivery (`GetMessagePos` describes the last message retrieved, which may be the previous one), converted
  exactly as the mouse message's client point is. The event ends when the next message the host handles returns: the
  client mouse message (move, left, right and middle press and release, double-click) reuses the cursor query's result;
  any other message the host handles drops it. Work that reaches the host without a message of its own (a `TIMERPROC`
  such as the recovery retry, a message to another window of the thread, a non-client `WM_SETCURSOR`, which returns
  before touching the event) does not end it; that is safe only because every change a hit test reads moves the
  interaction or hit revision, which the key compares. A mouse message without a cursor query before it (a captured
  pointer, a synthesized move) is an event of its own. A move that a paced window host holds for the next presented frame
  ([pointer-move pacing](../Rendering/Rendering_Win32Host.md#pointer-move-pacing), W3.7) keeps its event's result until it
  is dispatched: the owed frame the move renders first, and the paced frame or flush message that dispatches it, do not
  drop it; merged moves keep the latest move's result. The key decides as for any reuse, so a change in between costs one
  more walk. `WM_MOUSEWHEEL` and the file-drop and diagnostic hit tests always
  walk the tree. An `EmbeddedHost::DispatchPointer` call is one event: the hover update and the dispatch share its result.
  No result survives its event.
- **One key.** The result is reused only for the same client point (in DIPs, exactly), the same root, the same interaction
  revision and the same hit revision, and only while its control is alive and attached to the host. The interaction
  revision moves on bounds, visibility, enabled state, attach and detach (adding, removing and re-parenting a control,
  page and root replacement), model geometry and density. The hit revision moves on everything else a library hit test
  reads: a `ComboBox` popup opening, closing, refiltering its rows or changing its layout inputs (maximum visible items,
  minimum row height, no-matches text, bounds; `ComboBox::UpdatePopupLayout` moves it wherever a recomputed placement differs from the previous one, whatever input changed it); a `ScrollPanel` offset change; a `PageHost`
  transition starting or ending; `PageIndicator` page count; `Slider` orientation; `Splitter` orientation, thickness,
  minimum panes and position (setters, drag, keys and cancel); an overlay dismissed by a press; a native size or DPI
  change; any theme change (theme typography and metrics size popups and headers); device loss, detach, root replacement
  and an embedded view hidden or its surface lost. Hover, focus, capture and tooltips do not change which control a point
  hits, and capture bypasses the hit test. Each site is named (`HitRevisionSite`), and a test suppresses each one alone
  and shows a press then reaches a stale control.
- **Controls outside the library.** A control class the library defines reports every change its hit testing reads. A
  class defined elsewhere (a subclass of a library control included) may override `HitTest`, `HitTestOverlay` or
  `GetHitBounds` with state the host cannot see, so while such a control is attached the host reuses no hit result:
  every hit test walks the tree as before. A class opts in by calling `Control::DeclareHitTestReported()` from its
  constructor, which promises that its answers depend only on its bounds, visibility, enabled state, children and state
  whose every change it reports with `Control::InvalidateHitTest()`. The declaration covers exactly the class whose
  constructor makes it (its `typeid`), so a subclass declares for itself. A destroyed control leaves the count. A host
  says why it reuses nothing: `ControlHost::DebugGetUnreportedHitControlCount` and
  `DebugGetFirstUnreportedHitControlType`, and one `HitReuseOff` trace event when it stops reusing. The check uses RTTI
  (`typeid`), which the library already requires (`dynamic_cast`). `InvalidateHitTest` is the one way to move the hit
  revision; library setters that change hit-testing state call it, and it reaches the one internal entry,
  `ControlHost::AdvanceHitRevision`.
- **Unchanged semantics.** Hover enter and leave order, capture, cursor shape, tooltip targeting (the supplemental tooltip
  walk is separate and unchanged), wheel, click, middle-button and recovery targets are what a fresh hit test gives. A
  seeded differential replays pointer scripts (moves, clicks, middle presses, wheel, tree edits, popups, scrolls, page
  switches, hides, edits between a cursor query and its move and edits from inside hover callbacks) on a host that reuses
  results and one that walks for every hit test (`ControlHost::DebugSetPointerHitResultEnabled(false)`), on both hosts,
  and requires equal callbacks and state.

`frame.hitTests` counts host hit tests that walked the tree and `frame.hitTestReuses` the ones answered from the event's
result. On `FX14` (both hosts) and `FX2` each pointer move walks the tree once.

### Embedded text-state transport

`ReadTextInput` returns an owned snapshot of the available focused control, a view revision and caret/viewport
bounds in view-local DIPs. It clears its output on failure. No snapshot is available while hidden, suspended,
detached or incoherently prepared. A cooperative `Prepare` that returns `S_FALSE` while `NeedsPreparation()` is true
indicates yielded work, not ready text geometry; ordinary `TextField` input remains unavailable until preparation
completes on a later owner turn. `ApplyTextInput` accepts only that view's current revision; any intervening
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

This API does not by itself attach an OS text store. `TextInputServices` is the application-side TSF/clipboard
adapter in the same archive. Real IME/touch/screen-reader acceptance and RedXe plugin transport remain consumer
gates. Native and embedded controls share the existing text model and rendering.

Application code that DxUi calls (control overrides, callbacks, delegates and model getters) reports expected
refusal through its documented nonthrowing result. Any escaping C++ exception, including bad_alloc and standard
or application-specific exception types, is unexpected. A mandatory ABI containment boundary routes it to host
fatal diagnostics and termination; it does not keep the host usable by marking the dispatch taken or converting
the throw to `E_OUTOFMEMORY`. Preserve original failure-site context. The implementation plan must prove the
containment route rather than add a broad catch-and-continue wrapper.

Native text-store notification callbacks may destroy or replace their control, change focus, or replace text.
The store revalidates control lifetime, focus and text before applying selection or notifying TSF. Callback
exceptions never unwind through COM and must enter host fatal diagnostics. An explicit checked failed continuation
preserves the callback's newer state and balances the sink edit transaction. Editable ComboBox callbacks receive an owned
text snapshot so their argument and callable survive destruction of the control.

The native WindowHost text store stages edits for each TSF lock. One TSF edit inserts at most 65,536 UTF-16 units, while the
document is as long as its field allows. The shared ACP store separately honors the target's document ceiling:
application-side snapshots remain limited to 65,536 units. `QueryInsert`, query-only insertion and mutation MUST
use the same prospective replacement length, reject overflow before mutation with cleared outputs, and permit
same-length replacements at capacity. The advised sink may advise again to change its mask, and another sink is
refused with `CONNECT_E_ADVISELIMIT`. An active composition previews text without a
model notification; `OnEndComposition` restores the captured base and applies the final state once, so the whole
composition is one undo step even when the last preview already equals the committed text. Sequential completed
compositions in one TSF lock have separate undo units. Disconnect cancels the preview and restores the base only
while the live document still matches the preview owned by that composition; a newer application replacement wins.
The native IMM path follows the same history rule: preview and cancellation
preserve history, while the result string is one committed edit. Synchronizing newer application text retires the
old preview and its metadata immediately. Late composition/result payloads remain rejected until a fresh
`WM_IME_STARTCOMPOSITION`. Result notifications may synchronize, replace text, move focus or begin a newer
composition; the old message cannot overwrite that state or clear its successor's metadata, and focus transfer
preserves the already committed result. Cancellation revalidates the live control, session, composition and owned
preview after extensible state reads; replacement or throwing callbacks cannot restore an old base into a successor.
A failed owned state read leaves composition retired and permits a later ordinary synchronization.
A composition message with no GCS flags cancels the owned inline preview;
IME read-string updates do not cancel it. Composition range, caret, conversion-target and
clause metadata are cleared when composition ends; range and caret geometry follows the control's current text
viewport, including single-line horizontal scroll and multiline scrolling. A masked TextField does not activate
TSF, rejects native text-store locks and discards IMM composition. Masked logical focus on a native HWND also
disassociates its legacy IMM context before accepting input. The bounded attachment record borrows the previous
context; unmasking that same field, moving logical focus to a plain field, deactivation and detach restore the exact
borrowed association. A newer application-installed association wins, and another HWND's association is unchanged.
Native IMM calls run outside the attachment registry lock, with transition/revision checks after reentrant calls.
Neither a thread-default context reset nor a thread-wide keyboard-disabled setting may replace this per-window policy.
The defensive text-store adapter returns `S_OK` with `TS_SD_READONLY` for a masked field and exposes `IS_PASSWORD`
through `ITfInputScope`, without granting a read/write lock or exporting secret text. Plain controls report their
actual read-only policy; an unavailable target remains disconnected. Application-bridged stores use the same metadata
contract and securely clear temporary masked snapshots. Logical policy changes never transfer native keyboard focus.

The shared ACP store follows the documented TSF query semantics. `GetACPFromPoint` ([ITextStoreACP::GetACPFromPoint](https://learn.microsoft.com/en-us/windows/win32/api/textstor/nf-textstor-itextstoreacp-getacpfrompoint))
returns, by default, the start of the character whose bounding box contains the point and `TS_E_INVALIDPOINT` for a
point outside every visible character box, including any point outside the text view. `GXFPF_ROUND_NEAREST` returns
the nearer edge of the containing box; `GXFPF_NEAREST` returns the closest position for a point outside every box;
the flags combine. That page's prose and its per-point list disagree on `GXFPF_ROUND_NEAREST` outside a box; the
store follows the flag table and the per-point list, so rounding alone never resolves such a point. Without a layout
every flag returns `TS_E_NOLAYOUT`, and a refused query clears its output. A surrogate pair and a CRLF pair are one
character box; no result falls between their units. The store supports one attribute, `GUID_PROP_INPUTSCOPE`:
`RequestSupportedAttrs`, `RequestAttrsAtPosition` and `RetrieveRequestedAttrs` return the store's own `ITfInputScope`
as `VT_UNKNOWN` (`VT_EMPTY` for a support query without `TS_ATTR_FIND_WANT_VALUE`), and it never transitions inside the
document. `TextField::SetInputScope` selects `Default`, `Number` (`IS_NUMBER`) or `Url` (`IS_URL`); a NumericStepper
field reports `Number`, and a masked field always reports `IS_PASSWORD`. An external text change notifies
`TS_TEXTCHANGE` with the common prefix and suffix excluded, so only the changed middle re-anchors text-service ranges;
neither edge splits a surrogate pair or a CRLF pair in the old or new text. After each TSF edit session the native
store reads the composition's `GUID_PROP_ATTRIBUTE` ranges and their `TF_DISPLAYATTRIBUTE::bAttr`; a pure mapping
publishes the first contiguous run of `TF_ATTR_TARGET_CONVERTED`/`TF_ATTR_TARGET_NOTCONVERTED` ranges as the conversion
target and the range edges, clipped to the composition, as clause boundaries in the IMM convention (composition start,
interior edges, composition end; at most 256). A later range update keeps that metadata while it lies inside the new
range. Masked fields keep TSF deactivated, so they publish no attributes. Application-bridged stores report the same
point and input-scope semantics; they do not yet read display attributes. A real Japanese IME composition remains the
acceptance check for the attribute path; the automated suites cover the mapping and the store queries.
Its UI Automation Text pattern is unavailable,
and its accessible name/value/text never contains the password. Host `WM_GETTEXT`, `WM_GETTEXTLENGTH` and
`WM_SETTEXT` remain window-caption messages while an editor has focus; editor state is exposed by the supported
control and UI Automation APIs.

Shared input text. A `TextField` and an editable `ComboBox` keep their document in one immutable shared buffer, which the
native host's text-input cache, the TSF store (its lock-entry base, staged edit, composition base, expected preview and
observed state) and the control's undo history hold without copying. A TSF read, selection change, extent or end query,
bounds check, synchronization and caret move share it; only an edit makes a new buffer, built once at its final size and
adopted by the control on import. One TSF lock in a `TextField` therefore makes at most one document-sized allocation
(the counted gate of `Embedded.Tests.ImeCopies.h`, a ten-syllable composition at about 64 Ki units). A buffer is never
written while another holder shares it; a view into it stays valid only while a holder pins it, so code that can
re-enter user callbacks, TSF or `SetText` keeps its own reference while it reads. The last holder's release zeroes the
buffer's whole allocation, up to its capacity, before freeing it, and an edit never lets a shared-text buffer reallocate
in place: a growing edit copies to a large enough buffer first and the old one is released the same way. Text that
shrinks in place keeps stale units beyond its end only until that release. This covers the shared buffers only; copies a
caller takes into its own string (the public `TextInputState` and snapshots, layout caches) keep their own wiping rules.
A control without text holds a shared empty buffer, so it reads empty text even while it is being destroyed. The
shared path applies only to a control that keeps the default `ExportTextInputState` and `ImportTextInputState`
(`KeepsDefaultTextInputState`, a protected virtual that is true for exactly `TextField` and `ComboBox`): a derived class
that overrides either virtual is always called through it, under TSF as under IMM and the embedded path, at the cost of a
copy per call; a derived class that keeps both may return true to share. The library derives no class from either. An
editable `ComboBox` filters and selects its popup items by its committed text: a composition preview (a non-notifying
import that changes the text) neither rebuilds the open popup's items nor changes the selection, and the commit filters by
the result. When a composition ends without its preview being restored or committed (focus loss, store teardown, a
refused restore), the shown text becomes the committed text and the popup and selection follow it.

Rich text-input snapshots. A `RichTextEditor` exports its document to text input as its immutable source revision (the
piece-tree `SourceSnapshot`), not as a flattened string. The native host's cache keeps that revision as its previous
state; synchronization, the UI Automation text-changed check and the TSF store's change notification compare two
revisions by identity, or only across their tracked changed range, and the store computes the `TS_TEXTCHANGE` common
prefix and suffix in place, with the same result as on the whole texts. With no UI Automation client listening, the input event itself (its handler and both synchronizations, not the preparation that follows) for a one-character insert, an arrow key, Backspace,
Ctrl+arrow, Ctrl+Backspace, Enter and a double-click copies no whole document and at most 1 KiB of it (word boundaries read
a window around the caret that grows only when a word reaches its edge; the first line ending comes from the line
summaries). With a client listening, the text-input automation event and the window's accessibility snapshot still copy the whole document per change or caret move; removing those copies belongs to the accessibility text provider (performance plan `W8.3`, `W8.4`). Contiguous text is materialized only for a reader that needs it (a TSF lock, IMM, a public
`TextInputState`/`NativeTextInputState`) and at most once per revision: the host cache and the editor keep that copy,
keyed by the revision's identity, and the editor updates it in place by the changed range while nothing else holds it. A
TSF import reads the store's buffer in place, applies only its changed range and keeps the buffer as the copy of the
revision it produced, so a TSF lock in a `RichTextEditor` makes at most one document-sized allocation, as in a
`TextField`; a commit stays one undo step. The editor keeps its copy only while it has focus: it releases it on focus
loss, and a read or import while it is unfocused (a store restoring a composition after focus left) gets a one-off copy
that the editor does not keep. The copy is wiped when released, like the shared buffers; the rich document's own storage
(its piece-tree buffers) and the bounded slices read out of it are not. A native host synchronizes once per input event:
after a key or character, the host skips its own synchronization when the control already synchronized during dispatch
and the cache already holds exactly what a synchronization would store (the same buffer or revision, and every other
cached field re-derived from the control and compared, password reveal state included), outside any composition. The
skip still refreshes what depends on more than the cache: the caret geometry and system caret (which follow scrolling)
and the text store's change comparison. Overrides follow the shared-text rule: the snapshot path applies to exactly `RichTextEditor`, or to a derived
class that keeps both state virtuals and returns true from the protected `KeepsDefaultTextInputState`; any other derived
class is called through `ExportTextInputState` and `ImportTextInputState` on the TSF, IMM and embedded paths, at the cost
of a copy per call.

Text-range reads. A UI Automation text range reads its control's text in the published accessibility snapshot through a
view, never a copy: each call holds the snapshot it resolved for as long as it reads, on whichever thread UI Automation
calls it, so the owner thread may publish newer snapshots, and the window may detach, while a worker still reads the one it
resolved. A line request dispatched to the window's thread carries that pinned snapshot in the request itself, which lives
as long as the window's thread may run it, also after the waiting worker has timed out. A composition or conversion-target
range (`GetActiveComposition`, `GetConversionTarget`) reads the field's text as it was when the range was created: it
copies that one text once at creation and its clones share the copy, so a held range retains one field's text, never a
snapshot (every record and every other control's text), however long a client holds it, and reads it without a copy per
call. On a window host no range pins a snapshot beyond the call that reads it; an embedded range keeps its existing
creation-snapshot ownership. The rule is stated at
`PinnedRangeText` in `DxUi.Accessibility.cpp` and proved under ASan by a range that reads after the owner published two
newer snapshots (`Embedded.Tests.UiaTextProvider.h`). `ExpandToEnclosingUnit(Word)` finds the unit around the
position locally: it walks back to the nearest unit start (offset 0, or a code point that is not whitespace and whose
class, path separator, word character or other, differs from the code point before it, unless only whitespace precedes
it) and takes one `FindNextWordBoundary` for its end. It returns the same span as the scan from offset 0 it replaced at
every offset; the cost is the enclosing unit and the whitespace before it, never the offset (at most about twice the
unit for one long run of a single class), and the `FX6` word walk over 64 Ki units
copies no document and visits at most twice the document's units. Character expansion walks forward once from the
nearest established grapheme boundary instead of snapping, stepping back and stepping forward over the same units. A
native caret event (`ActiveTextPositionChanged`) records the caret from the host's text-input cache alone, without
copying the document; which events are queued and raised is unchanged. Window-thread line requests still compare the live
control text, which they copy (performance plan `W8.3`).

Native TSF activation stages its document, context and store before publishing the session. It revalidates the
focused control and transition generation after each callback-capable TSF operation, including context push and
focus association. Deactivation detaches the old session before calling TSF and cleans up only its own retained
objects; a reentrant replacement session remains active when the old context is popped. Each production text store
is bound to the host's dispatch cookie, so callbacks from a retired same-control session cannot edit text or clear
composition metadata owned by its replacement. Once activation commits, one bounded posted reconciliation reports
text, selection and layout changes made by synchronous TSF callbacks; a combined text/layout change emits one layout
notification. Deactivation and activation-failure cleanup clear thread-manager focus only when it still names the
document being retired. Restoring the HWND association may leave thread-manager focus empty even when the previous
association is non-null. While the same transition remains current, restore the independently focused document
retained before that operation if focus is now empty or names the restored association. Never overwrite a different
non-null document or a newer transition, and never infer restoration after a failed focus read or association change.
Process-exit detach abandons borrowed observers before native teardown; a synchronous TSF
pop callback cannot restore focus or reactivate the editor, and the retained root and native text cache are cleared.

Changing a field to read-only or masked cancels its pending native preview while preserving the current policy.
Hiding or suspending a zero-size native host cancels its native session. Late IME messages cannot reactivate a
hidden, suspended or unfocused HWND. Showing or resizing a host resumes an eligible editor only while that HWND
retains keyboard focus; resumption does not activate another window. Native text-store locks also require the
current logical editor to remain visible through its ancestors. `EM_REPLACESEL` rejects read-only and masked
editors before inspecting the replacement pointer.

### Application-side text services

TextInputServices in the same DxUi.lib attaches to an application-owned HWND on its COM STA. It creates no
renderer, swap chain, worker or timer. SetClient lazily creates a TSF document and associates focus; clear the
client on focus loss/view removal and detach before destroying the HWND. One client represents one immutable
focusId. The embedded snapshot exposes that identity separately from its frequently changing revision;
leaving and returning to a field changes focus identity even when no intermediate snapshot was read.

SetClient and ClearClient publish retirement before calling the old client or TSF. A client or TSF callback may
install a successor; the older operation stops and releases only its own staged or retired resources. Deferred
lock requests retain an immutable store generation and cannot dispatch into a successor. Retirement preserves
an independently focused TSF document when restoring the HWND association. Detach clears the HWND identity before
callbacks and rejects reentrant Attach/SetClient until teardown finishes; a later explicit Attach remains valid.

The application implements TextInputClient in its own module. Its Read/Apply/Cancel and physical-screen geometry
operations adapt application-defined transport; neither the HWND nor a DxUi C++ object crosses a plugin ABI.
Read returns no state after its focus identity is replaced. Apply validates the original revision; Cancel verifies
the focus identity and cancels preview only. Geometry is transformed once by the application using the actual
displayed viewport. Retained TSF objects become disconnected before their client or control lifetime ends.

The COM text store shares native control adaptation with the application client adapter. Application edits are
staged for one TSF lock because initial insertion may precede composition-start notification. Preview changes
displayed text without committing; completion commits once, including unchanged preview text. Failed/stale/focus-
replaced transactions do not retry against a new revision. An owned callback argument survives disconnection.
`ITextStoreACP::SetText`, `InsertTextAtSelection` and `SetSelection` do not echo their own text or selection edits
through `OnTextChange` or `OnSelectionChange`, including while `RequestLock` is active. The store reports an actual
prepared layout change separately. External client changes are reported outside an active lock; a change observed
from a callback during a lock is coalesced onto the existing posted owner-thread work message and reported after the
lock unwinds. A nested message loop that consumes that message early does not repost until lock release. Notification
callbacks retain the advised sink and stop the remaining notification sequence if the sink connection, target or
reported state changes reentrantly. Native-host synchronization follows the same no-echo rule for TSF-originated
edits while reporting separately observed control changes.

Forward PreTranslate before TranslateMessage/DispatchMessage and HandleMessage from the application window
procedure. Nested synchronous locks fail; asynchronous requests coalesce into one pending lock with the strongest
requested access. A generation-tagged posted message, registered like DxUi's other private messages (see the
[window hosting contract](../Rendering/Rendering_Win32Host.md)), grants it after the active lock, without recursion or
a timer.
Clear/detach invalidates queued messages. NotifyChanged publishes external edits outside an active TSF lock; if a
callback reports a replacement while the lock is active, the store coalesces it onto the deferred message and emits
it after the transaction ends. A failed stale continuation therefore cannot hide the callback's newer document or
announce a partial TSF edit as an application change.
Escape clears a composition before ordinary editor handling; the application refreshes its focused client afterward.

The shared clipboard backend opens the clipboard once, without retry sleeps. Reads honor the allocation extent,
require a terminator and reject malformed UTF-16. Native transport has no embedded-editor size ceiling: valid
selections of 100,000 UTF-16 units and larger are supported subject to representable allocation size and available
memory. Writes check terminator/byte arithmetic before allocation and reject embedded NUL; allocation and ownership
failures are explicit. The application-side embedded edit/snapshot ceiling remains 65,536 units: an oversized paste
fails without truncation or document mutation. Copy requires a selection; masked copy/cut
and read-only cut/paste fail before clipboard access. A failed copy cannot delete selected text. Paste normalizes
line endings in the generic fallback and commits once against the captured revision. For a successful RichText plain Unicode
source paste, the transform preserves the clipboard text's CRLF, CR and LF spelling; generic fallback retains
normalization and single-line conversion. Embedded controls have no clipboard HWND: commands
go through the application service. Automated control suites inject a private clipboard, including their setup/read
helpers, and never use a desktop clipboard as a test data channel.

Bitmap paste is opt-in through the separate bitmap-aware structured transport
and client interfaces; the existing clipboard virtual signatures remain intact.
File lists take priority. `TextClipboardPreference::TextFirst` is the default:
an available valid Unicode offer wins over either bitmap, without reading or
copying the bitmap payload. HTML conversion remains an independent opt-in for
that text offer. A missing Unicode offer permits a valid CF_DIBV5/CF_DIB.
Applications may select `ImageFirst`; a valid bitmap then wins before Unicode,
and absent or malformed bitmap offers fall through within that same ownership
attempt. Invalid Unicode encountered by text-first reading is an explicit
failure, not permission to paste a different format. Empty Unicode without an
admitted HTML transformation preserves selected source and does not fall back
to the bitmap.
`ControlHost::SetClipboardPreference` configures native rich controls;
`TextInputServices::SetClipboardPreference` configures the application's
embedded clipboard service. Both start with `TextFirst`. Invalid enum values
are ignored by those setters and rejected by the preference-aware transport
before ownership. An ordinary/forced plain paste still reads Unicode directly.
The additive `PrioritizedStructuredTextClipboard` interface selects formats in
one ownership attempt without changing existing clipboard virtual signatures.
A legacy bitmap transport has already selected its offered content; when it
supplies both nonempty text and a bitmap, text-first discards the bitmap.
It is never reread to discover another format. Applications providing custom
transports implement the additive interface to select among the actual offers.
Declining an admitted image is final for that paste: preserve source, selection
and history rather than starting a second Unicode paste. Reentrant source,
focus/binding or composition changes continue to refuse stale commits.
A bitmap is copied before clipboard release
and before the application callback, with at most 32 MiB and 8192 pixels per
dimension. Admitted packed DIBs use 24/32-bit BI_RGB or 32-bit BI_BITFIELDS,
valid nonoverlapping masks, and no embedded or linked color profile; malformed
offers fall through to the next format. The callback receives borrowed owned
bytes synchronously and owns asset persistence. A stale focus, binding, revision,
selection epoch or composition MUST prevent the resulting source transaction.
The application callback may make its own copy; library validation can hold at
most two independent admitted 32 MiB payload copies during the synchronous call.
An accepted supported local image path inserts one Markdown image in one undo
transaction. The library does not save a file or retain a clipboard handle.

Explicit `CopyExportToClipboard` stages rendered Unicode and UTF-8 CF_HTML
before one nonblocking ownership attempt; ordinary copy remains source-exact.
The optional HTML writer preserves the original TextClipboard virtual surface,
and legacy implementations receive rendered Unicode. A failure after the
Unicode format is transferred can leave that format on the clipboard and MUST
be reported as failure. This operation never mutates the document.

Rich file-reference paste optionally uses StructuredTextClipboard with bounded wide
CF_HDROP and Unicode fallback under one nonblocking clipboard ownership attempt.
ANSI file lists and malformed/unterminated buffers MUST fail without publishing
partial content. Limits are 16 files, 32767 UTF-16 units per file and 65536 total
file units. Existing TextClipboard Read/Write and ordinary text clients remain
Unicode-only. The application implements optional TextClipboardPasteTransform on the same object passed to SetClient as TextInputClient; discovery cross-casts that client. The transform prepares source without mutation; EmbeddedHost validates focus/revision before transformation and the
normal ApplyTextInput commit validates again. A changed document path MUST
invalidate that transport revision. Read-only/composition checks precede reads;
stale source, selection, base or ownership MUST NOT commit old clipboard work.
Prepared canonical Rich contexts MUST transform individual paths into images or
full-filename links through the same native/embedded source replacement contract.
Mixed lists MUST remain ordered and commit once. Source/code contexts retain
literal text; the transport MUST NOT open, move or copy referenced files.

File drag-and-drop accepts a bounded Unicode external file list through
application-owned OLE registration and COPY-only
reference insertion at a prepared source caret. Preview MUST preserve source,
selection and focus; a successful drop MUST commit once and preserve the prior
directional selection in undo. Native and embedded routes MUST reject stale
ownership/geometry/source/base, composition, unavailable targets and malformed
data before mutation. The adapter MUST reuse the paste image/link policy
without clipboard access or synchronous file I/O. The
[file-drop plan](../Plans/Done/RichTextFileDrop_2026-10-20.md) retains
current-source testing and consumer qualification obligations.

This implements a TSF/clipboard service, not a real IME/AT product pass. The generic consumer connection, full
display-attribute/IME acceptance, real touch/IME/screen-reader checks and matched text/UIA performance remain open
on RedXe AV (`embedded-host-text-uia-bridge`). Library `AttachAccessibility` is a separate supported API; it does
not close those gates.
Reference: Microsoft [text stores](https://learn.microsoft.com/en-us/windows/win32/tsf/text-stores) and
[composition ordering](https://learn.microsoft.com/en-us/windows/win32/tsf/compositions).

### Prepared text geometry and public consumer

EmbeddedHost exposes revision-checked HitTestTextInput and GetTextInputRangeBounds in view-local DIPs.
Dirty/unprepared geometry returns S_FALSE with cleared outputs; state remains editable when its tree is coherent.
ReadTextInput omits optional bounds until preparation completes. A successful fully clipped range has empty bounds
and clipped=true. The app performs the one DIP-to-physical-screen conversion. Geometry for staged TSF text returns
TS_E_NOLAYOUT, and the app calls TextInputServices::NotifyLayoutChanged after preparation. Notifications retain
the store through callbacks that release the application's last reference. Clear/disconnect prevents stale focus
sessions from receiving edits, cancellation, or geometry.
An asynchronously requested lock consumed while another lock is active retains its pending flags without reposting
into a nested message loop. Releasing the active lock schedules one coalesced notification. If that post fails, the
flags remain pending and the next real lock request retries; there is no timer, busy poll or unbounded immediate retry.

Native host caption messages (`WM_GETTEXT`, `WM_GETTEXTLENGTH`, `WM_SETTEXT`) keep their HWND meaning while an
editor has logical focus. Editor text is available through control APIs and the supported text/value providers.
The edit-message shim preserves `EM_SETSEL` anchor/active endpoint order even for a reversed range; `EM_GETSEL`
returns the ordered bounds. End -1 means the text end and start -1 collapses the selection at the requested end,
including the native CRLF-to-logical LF mapping. See the [Windows selection contract](https://learn.microsoft.com/en-us/windows/win32/controls/em-setsel).

The shared text store supports the documented InsertTextAtSelection flags: NOQUERY permits absent ACP outputs,
QUERYONLY makes no edit and obeys the same capacity limit, and their combination is invalid. These rules follow
the [Windows insertion contract](https://learn.microsoft.com/en-us/windows/win32/api/textstor/nf-textstor-itextstoreacp-inserttextatselection).
An oversized rich-text insertion returns `HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW)` before staging,
without changing source, selection or history. A subsequent exact-boundary
insertion in the same write lock remains valid. A retained store disconnects when
its owner is replaced; a late composition completion cannot edit the new control.
Prepared-layout notification follows the [Windows layout contract](https://learn.microsoft.com/en-us/windows/win32/api/textstor/nf-textstor-itextstoreacpsink-onlayoutchange).

Samples/EmbeddedControls --text-input consumes only public headers and the one archive. It demonstrates a
profile-name text field, application-owned TSF attachment, physical geometry, private-clipboard output checks,
focus cancellation and Unicode rendering alongside the supplied-device toggle and slider. Live mode uses
per-monitor DPI and resizes the caller-owned target/swap chain outside composition. Real IME/touch/UIA acceptance
remains a separate gate; no UIA bridge is claimed by this text-service sample.


### Shared embedded UI Automation providers

#### Optional prepared Tree row source

`ITreeModel::CapturePreparedAccessibilityRows()` may return an immutable shared source for the complete current
visible-row semantics, including offscreen rows. The default implementation returns null; null keeps the existing
row-by-row capture through `GetVisibleItemCount()` and `GetVisibleItem()`. The source count must equal the model's
visible item count or it is discarded in favor of that same fallback. `GetItem(visibleIndex)` and
`FindItem(itemId)` are bounded, allocation-free reads returning an empty optional for a missing row. A row view
contains visible index, ID, borrowed text, depth, `hasChildren`, `expanded`, and optional borrowed `badgeText`.
DxUi exposes `badgeText` as that TreeItem's UI Automation `ItemStatus`; an omitted or empty value is the empty
status and does not change the stable row `Name`. Badge text storage follows the same retained source lifetime as
row text. The source is the only origin of an item's Name and ItemStatus, also when the model is an
`ITreeRowAvailability`: DxUi adds no pending-state or failed-state text to a prepared row (see the Tree's row
availability below).

The source's shared identity is the semantic epoch used by accessibility snapshot comparison. Preserve identity only
while the ordered visible-row sequence and each row's ID, text, depth, child presence, expanded state, and badge
status are all unchanged. Any change to those fields, including reordering or replacement with the same count and IDs,
requires a new shared identity. Selection is independent of row semantics and does not require replacing the source.
On an identity change, the snapshot treats the Tree children as changed; it does not walk the source to diff rows.

Text and badge-status storage are borrowed from the source and must stay valid through every read for as long as a
shared source reference remains readable. Consumers own bounded, allocation-free source queries and capture, preparation and
admission, and arranging final source destruction on the appropriate lane, including releases by foreign retained
readers. Capture only retains an already prepared source; it does not construct, copy, or traverse rows. DxUi does
not create a row-preparation worker or define the consumer's preparation lane. These requirements define source ownership and
semantics; they do not establish a performance qualification or change the supported-capabilities record.

EmbeddedHost exposes lazy AttachAccessibility, UpdateAccessibility, GetAccessibilityProvider and
DisconnectAccessibility methods. The low-level bridge reuses the native provider/pattern implementation. The
application supplies a module-local EmbeddedAccessibilitySite for parent/sibling navigation, fragment-root identity,
OS-focus requests and posted/coalesced completion work. A consumer plugin adapts its own COM site to this C++
interface; no application HWND or C++ library ownership crosses its ABI. This component alone does not attach
RedXe's window or establish its release gate.

Attach after coherent preparation on the application's COM STA, with a nonzero process-unique attachment runtime ID.
The application provides the displayed physical-screen viewport; its dimensions must match prepared pixels. DIP
bounds convert once and clip to that viewport, including negative monitor origins. The same root provider identity
is reused during attachment. Child runtime IDs also distinguish the retained control's lifetime, so replacement at
the same tree path cannot reuse a surviving old provider. Providers advertise UseComThreading; standard UIA COM
proxies marshal actions to the owning STA. Raw foreign-thread actions fail instead of touching controls. See the
Windows [provider threading contract](https://learn.microsoft.com/en-us/windows/win32/api/uiautomationcore/ne-uiautomationcore-provideroptions).

Call UpdateAccessibility after changed preparation, placement or OS focus. Unchanged updates reuse the snapshot
without allocation. A nested update on the same target during a snapshot build returns `S_FALSE`. If a model callback supersedes a build,
the previous snapshot keeps its placement and preparation. The update raises no events for the incomplete build and
returns `S_FALSE` unless it has a failure to report. Cleanup from a disconnected target leaves a replacement attachment's state intact.
Until a provider call first reaches the view during this attachment, and while the system reports no
listening client, a changed update after the first (attaching) one only records its preparation and placement and returns
`S_OK`: it builds nothing, however often the application calls it. Handing out the root (GetAccessibilityProvider) is not a
request, since an application's bridge does that at attachment; a call of one of its methods is. The first request builds
the recorded update when the view's geometry is still that of its last preparation at the recorded size (a paint-only
change since is read as it is now, as Grid row materialization reads it). That snapshot becomes the event baseline: with no
listener silently, since nobody had asked or listened. With a listener the request leaves the baseline in place and the next
UpdateAccessibility, even an otherwise unchanged one, first raises once the delta from the baseline to the snapshot the
request published (a change recorded unheard is raised too, redundantly), then, from that snapshot, its own changes, so a
client that read a state and then sees it changed back hears both: an embedded view raises events only from UpdateAccessibility, never on the stack of a provider call. Elements
the view creates for its own events while UpdateAccessibility raises them are not a request. A first request that finds the
tree or bounds changed since, or the view resized and not yet updated, cannot build the recorded update, because there is no
prepared geometry at the recorded placement: it serves the snapshot last built, which can be the one built at attachment and
so much older than the previous frame that an update built before the gate, until the next accepted update builds the
current tree and raises the delta. GetItem materialization refuses meanwhile. Detaching and attaching again starts
unrequested; dropping the retained snapshot (memory pressure) does not reset the request, so a client that asked keeps the
view building, and the next update builds a tree again. From the first request on, every changed update builds and raises exactly
as before the gate. No query path cancels a pointer gesture: the first-request build, GetItem materialization (which
refuses while an update is still recorded) and GetAccessibilityProvider use a check without side effects; only the
application's own UpdateAccessibility, Prepare and input calls apply the cancelling one. No snapshot work occurs in Composite, and consumers that never attach accessibility pay no
snapshot allocation or UIA wake-up cost. Prepared snapshots expose confirmed Toggle, RangeValue, text/value and
focus state. Changed active snapshots raise applicable property, text, focus, structure and (for a Tree or a Grid)
[selection](#selection-events) events only while UIA clients listen. Hidden controls leave navigation; background modal views must be disconnected by the application.
ActionCompleted allows the application to post one coalesced refresh/focus/navigation operation, without reentering
the tree inside an accessibility callback.
Embedded focus events name the focused tree item or grid row returned by `GetFocus`, including moves within an
already-focused control. No focus event is raised while placement reports no application keyboard focus.
Native Slider, Splitter and ProgressBar value changes republish their accessible range values; Slider limit and step
changes also publish immediately and request preparation. A listening client receives changed RangeValue value,
minimum, maximum, small-change and large-change properties outside the snapshot mutex. Callbacks that retire the target stop stale
notifications. Embedded publication remains the application's prepared-frame responsibility.

Tree item and Grid header/row/cell `IsOffscreen` queries agree with the published bounds after ancestor clipping:
a nonempty partially visible rectangle is onscreen, and a fully clipped fragment is offscreen. Navigable retained
selection providers need not have visible geometry. A control's own element follows the same rule in a window host and
in an embedded host: a control that the viewport of an ancestor `ScrollPanel` shows nothing of stays in the tree and
reports `IsOffscreen` with an empty `BoundingRectangle`, and one that the viewport cuts is onscreen with the rectangle
of its visible part.

Native WindowHost structure invalidation uses one lazily created thread-pool work object per accessibility target.
The owner retains its canonical root and published snapshot in a single replaceable pending slot; one delivery and
one pending generation may be retained. A later publication replaces that pending generation instead of growing a
queue. Delivery runs in an MTA without borrowing controls or dereferencing the host, so a real UIA callback can
read the current snapshot and synchronously invoke an owner action while the owner pumps messages. A successor
is submitted only for a new explicit publication received during delivery. Work creation/COM initialization
failure is logged; no retry timer or polling is introduced. Disconnected targets are checked before delivery, and
surviving providers still enforce their ordinary stale-target guards. Teardown does not wait for a UIA client:
each submitted callback retains its target until return, and closing the work object defers its reclamation until
outstanding callbacks finish.
When linked into a DLL, delivery also acquires a physical module reference at entry and transfers it to
`FreeLibraryWhenCallbackReturns`. Object/failure-scope release alone cannot protect the callback epilogue after
the admission count reaches zero. The executable case needs no unload pin. Application-initiated provider calls
still require the application's module-lifetime/quiet-point contract.

Embedded structure invalidation uses the same bounded, coalesced delivery protocol. The canonical provider stays
in its supplied STA/site apartment. The owner registers that provider in the COM Global Interface Table once;
delivery resolves a marshalled proxy in its MTA before calling UIA. No raw embedded provider crosses apartments.
This invalidation carries no historical property values, so the slot and held delivery retain no row snapshot;
provider reads resolve the current coherent epoch. Disconnect clears pending work and releases the owner's
registration lease before releasing the canonical provider. An in-flight delivery retains the same lease until
its resolved proxy is released; the final lease revokes the registration in its initialized apartment. The
registration is never copied as an independently owned cookie or revoked while delivery still borrows it.
The apartment that registered a GIT interface MUST stay COM-initialized and pumping until that registration's
final lease has revoked it, including after the view disconnects. Destroying the view or receiving an
invalid-cookie result is not proof that the registering apartment may already have ended. There is no public
per-view GIT-drain notification; an application that cannot otherwise establish completion must retain that
STA through its process-owned provider/failure-host drain. The standalone Controls test runner retains each
embedded case's separate registering STA after its views and clients have gone, then stops and joins those STAs
only after the process-owned UIA and failure-host drain succeeds. A failed drain takes the fatal path while the
STAs remain alive; it must not uninitialize them to conceal outstanding leases.
Already resolved proxies enforce the disconnected target
guards, and teardown never joins client delivery. Registration/work creation failure logs the failed delivery and
allows a later explicit semantic publication to retry; there is no synchronous delivery fallback. Selection, text and
focus events retain their separate event contracts; embedded control-property transport is described below. See the [COM apartment interface contract](https://learn.microsoft.com/en-us/windows/win32/com/accessing-interfaces-across-apartments).

Registration may reenter the owner. Queueing retains its canonical provider across that call and rechecks the live
attachment under the notification lock before publishing the lease or work. Canonical-root acquisition checks
retirement while holding the provider cache lock; an earlier snapshot cannot reopen a cache after detach.
Property queueing revalidates the attachment, original control identity and tree-item membership after each
value capture and sender registration, before coalescing or admission. A reentrant replacement at the same path
cannot reinsert its predecessor's event after pruning. Retired local values and registrations release outside
the notification lock. A deterministic registration hook and held delivery batch exercise all three admission
stages; the real client must see the replacement's current status and no stale predecessor value.
Disconnect also releases event/diff baselines. The sole final registration lease must still own a valid cookie:
any failed revoke, including an invalid-cookie result, takes the host fatal path because a destructor cannot
return an error or conceal a retirement invariant violation. No native call or final registration release runs under a slot lock.

The canonical root resolves the current published snapshot and does not retain its creation snapshot. Retained
non-root providers keep their creation snapshot for control-lifetime validation and borrowed-source ownership;
they never access a replacement control merely because its path or row IDs are unchanged. Keeping only the root
alive must not retain a superseded prepared source after publication.

Embedded control-property events use the same event-driven work item as structure invalidation. The owner captures
the property values and registers a weak-identity sender in the COM Global Interface Table; the delivery MTA resolves
a proxy before calling UIA. Interface-valued properties such as `LabeledBy` also register each non-null old/new
reference on the owner apartment and resolve it on the delivery apartment; scalar and BSTR values remain owned copies.
Relationship event values use weak-identity providers, so retaining either value does not retain a prepared row epoch.
A replaced pending reference is retired outside the notification lock. Failed value marshalling or resolution drops
that event with a diagnostic; it must not manufacture an empty relationship value. No raw STA provider crosses
apartments. There is one active batch and one pending batch,
with at most one pending entry per current control identity/property ID. Tree-item properties additionally key by
item ID and admit at most 20 pending items per control and property; overflow queues a children-invalidated event.
A single legacy-tree publication changing more than 20 item names and statuses in total reports children invalidation rather than one event
per item. Repeated changes preserve the oldest undelivered value and replace the latest value. Each publication removes pending entries for retired controls, so a
held client cannot accumulate retired control epochs. Batches own scalar/BSTR values and registrations, not row
snapshots. Disconnect clears the pending batch; an active delivery checks disconnection before each event. Delivery
does not block the owner, and teardown never joins a client callback. COM registrations are revoked when the last
batch reference releases them, in its initialized apartment, as permitted by the
[GIT revocation contract](https://learn.microsoft.com/en-us/windows/win32/api/objidl/nf-objidl-iglobalinterfacetable-revokeinterfacefromglobal).
Capture/marshalling/work failures are logged without a synchronous fallback or automatic retry loop. Selection,
text and focus events retain their separate contracts.

Coalescing concerns entries still in the library's pending batch, not the number of callbacks delivered by UIA.
Holding a client callback does not by itself prove that the library's active delivery is held. Real-client tests
deduplicate successfully resolved equal payloads, reject unexpected values, and use a bounded internal delivery
gate when proving replacement of the pending batch. The gate runs outside the notification mutex before UIA;
it is diagnostic-only and dormant during ordinary delivery. Client fixtures close admission, unsubscribe and drain
accepted callbacks before retiring references, since UIA can deliver callbacks after unsubscription.

Internal embedded property-event providers retain the target and the published control's weak lifetime/identity,
then resolve properties against the current coherent snapshot. UIA can retain these event providers after delivery;
they must not pin complete creation snapshots or prepared row epochs. Replacing the control invalidates them even
when its path is reused. Public row providers and text ranges keep their existing creation-snapshot ownership.
Runtime IDs use that retained control identity without needing a live snapshot; an event sender need not hold
a creation snapshot to expose the same runtime ID as its public control element. Retired providers retain that
identity for native cleanup while their state and actions remain unavailable. A native top-level root keeps its
HWND-based identity; replacing its collapsed control retires the old COM peer and canonical UIA map rather than
assigning the window a different runtime ID.

Hide, zero-size suspension, device replacement and detach disconnect the target before destroying controls. Old
provider actions return UIA_E_ELEMENTNOTAVAILABLE after disconnect/root replacement, and a reattachment has a new
identity. A surviving reference never accesses a replaced control by path. The application is responsible for
keeping the module containing provider code mapped until surviving references can no longer call it; releasing the
control tree is not permission to unload code still referenced by COM.

At process shutdown, the application owner releases UIA clients, retires views and invokes
[`UiaDisconnectAllProviders`](https://learn.microsoft.com/en-us/windows/win32/api/uiautomationcoreapi/nf-uiautomationcoreapi-uiadisconnectallproviders)
while COM and its failure host remain alive. Library/plugin detachment never performs that process-wide action.
Native cleanup may finish asynchronously. The example host's explicit `UninstallWhenIdle` retries only `BUSY`
while pumping owner messages, with a five-second cooperative deadline and preserved `WM_QUIT`. It is a shutdown
helper after new work and application callbacks have quiesced, not a hard interruption of an arbitrary window
procedure. A timeout remains a failed retirement; it never removes a live module pin or releases an unowned reference.

Slider::RequestValue is the user-action counterpart to silent model SetValue. It validates range, enabled state and
the absence of an active drag, then reports one Commit through the same callback used by keyboard input. UIA uses
this operation, so accessible volume edits reach the consumer model. UIA text setters validate bounded UTF-16 and
revalidate lifetime after callbacks; a callback that destroys its field cannot be followed by stale synchronization.

The component's synthetic tests exercise all three AV control kinds, physical geometry at 144 DPI, real COM
marshaling, text edits, same-path replacement, hidden/detached references and zero allocation in 1,000 clean updates.
End-to-end application tree/event routing, real screen-reader/IME/touch acceptance and matched resource gates
remain required before the RedXe AV text/UIA release gate (`embedded-host-text-uia-bridge`).

A Grid row returned by Selection.GetSelection must provide working SelectionItem IsSelected and
SelectionContainer getters even when it is offscreen or beyond the bounded row-materialization cache.
These queries use immutable selection IDs and must not materialize every selected row. Removing the
model/row invalidates retained providers; stale selection containers cannot survive that removal.

A Grid exposes `IGridProvider` with snapshot-backed `RowCount` and `ColumnCount`, and `GetItem` accepts
every valid model row and displayed column, including rows outside the viewport. Columns count in display order, as
the headers, the pixels and Ctrl+C do after a reorder: `GetItem`'s column, `GridItem.Column`, the order of a row's
cells and of the words of its name, and the column headers all follow it, while the application's delegate calls keep
model indices. Every column has a header element, offscreen while its column is scrolled out, so a cell of any column
names its header. Rows and cells have ScrollItem: `ScrollIntoView` scrolls the row, and a cell's column, into the
viewport. An action on a cell (SetFocus, Toggle) scrolls it in first, so a cell a client reached through `GetItem`, or
one of a scrolled-out column, acts where the user sees it. A request for an uncached row reads
that row's cells in addition to the ordinary visible and selected snapshot on the owning UI thread, then
publishes them in an immutable snapshot. It does not
scroll, select, or focus the row. The host retains at most the 16 most recently materialized offscreen rows;
when a row is evicted, retained cell providers return `UIA_E_ELEMENTNOTAVAILABLE` rather than resolving
through a changed row id. A grid's model-assignment generation is part of that identity, so reassigning a model
at the same address invalidates row and cell providers from the previous assignment. Row and cell factories bind
their returned peers to the snapshot that supplied the lookup, including cached `GetItem`, parent/child navigation,
point hits, focus and selection queries; concurrent reassignment cannot make those peers adopt
the replacement model. Visible and selected rows continue to use
the existing snapshot paths and limits. Out-of-range row or column indices return `E_INVALIDARG`.
Requested-row capture uses the same borrowed-model, geometry and publication revision guards as ordinary snapshots.
A callback that changes the same model can abandon that request with `UIA_E_ELEMENTNOTAVAILABLE`; a fresh request
may materialize the current row. A remembered row that a later refresh deletes, or whose cells the model can no longer
read, drops only that request: the rest of the window still publishes, and its retained cell providers report
`UIA_E_ELEMENTNOTAVAILABLE`. No returned row mixes cell values from superseded and current captures. Native
materialization flushes immediately on its owner, while ordinary mutations retain lazy publication and event coalescing.

A Grid whose model is also an `IGridRowAvailability` (plan W10.3) asks the model whether a row's content is there before it
reads it, once per run of rows that share a state; a model that is not one is read exactly as before. A row the model
reports Pending or Failed is still a row to a screen reader: it keeps its index, its id, its place in the row count and its
selection and focus. Its content is not read, for the rows in view, a selected row out of view, a row a client asks for
through `GetItem`, or a cell's action. The Name of a Pending row is the Grid's pending-state text
(`SetPendingStateText`, by default "Loading"); the Name of a Failed row is its failed-state text
(`SetFailedStateText`, by default "Unavailable"). Each of its cells has an empty Name, its row's text as its
ItemStatus, and no Toggle, Value or RangeValue pattern, since what its column offers is unknown without its content.
When rows change state (`NotifyRowStatesChanged`), in view or not, the next publication reads every row it publishes
again, from the previous generation, so a selected row out of view or a row a client asked for is never left with its
old state. If the focused row's name changed between two publications and the row was not Ready in at least one of
them (it arrived, failed, is pending again after a failure, or a ready row went back to pending or failed: the Name
says what the screen shows), its Name change is raised from the row's element; nothing else is raised: no event for
the other rows, no structure change (the rows existed), no focus or selection change. Rows that become pending because
the list scrolled raise nothing either.

A Tree whose model is also an `ITreeRowAvailability` treats its rows the same way. A Pending or Failed tree item keeps its
id, level, expansion and selection; its Name and its ItemStatus are both the Tree's pending-state text (`Tree::SetPendingStateText`,
"Loading") or failed-state text (`SetFailedStateText`, "Unavailable"), and none of its content is read. A tree item whose
state changed between two publications (not Ready in at least one of them) raises its Name change alone, as the Grid's
focused row, so a screen reader speaks once (its ItemStatus keeps its value for a client that reads it), and only when it
is the focused item of a focused Tree; any other item raises nothing and does not count toward the item-change limit that
turns many changes into a structure change.

A Tree model that is an `ITreeRowAvailability` and also supplies prepared accessibility rows
(`CapturePreparedAccessibilityRows()`, "Optional prepared Tree row source") is published from the prepared source alone.
The snapshot asks the model for no row state and adds neither state text: a Pending or Failed item's Name is the source's
row text and its ItemStatus the source's `badgeText`, as for any prepared row. Saying the state is the model's work. It
writes into the source what a client must hear for a row that is not ready (the state as the row's text, or the row's name
with the state as its `badgeText`), and when a row's state changes it replaces the source, since a row's text or status
changed, before it notifies the Tree (`Tree::NotifyRowStatesChanged`, as for any arrival). The replacement is published
as any replacement of a prepared source, the Tree's children changed; the focused item's Name change above is not raised.
Paint, the tooltip, type-ahead and the other readers follow `ITreeRowAvailability` with or without a prepared source.

For a native HWND host, a foreign-thread `GetItem` that needs an uncached row dispatches a bounded request
to the window thread, which must pump messages. In an embedded host, snapshot-backed requests for rows
already present may be read from any thread; materializing a new offscreen row is owner-thread-only and
returns `RPC_E_WRONG_THREAD` from another thread. The embedded owner-thread request publishes to the live target only
while its attached root, Grid control lifetime, viewport placement, and prepared geometry remain coherent with the request.
Unprepared or superseded geometry rejects uncached materialization with `UIA_E_ELEMENTNOTAVAILABLE` until a
successful preparation; paint-only dirtiness and already cached snapshot reads remain available. Neither path
creates a full-model snapshot.

A Tree with `SetMultiSelectEnabled(true)` reports `CanSelectMultiple`, lists every selected visible item from
Selection.GetSelection in visible order and answers SelectionItem `IsSelected` from that set, while only its focused
item (which may be outside the selection) reports `HasKeyboardFocus` and is what the window's `GetFocus` names.
SelectionItem `Select` replaces the selection, `AddToSelection` adds an item and `RemoveFromSelection` removes it through
the tree's own delegate callbacks, and `SetFocus` moves the focus alone. A change of the set raises the
[selection events](#selection-events), as a single selection's change does. A tree without multi-select reports what it
always did. See [Tree multi-select](UI_ControlsAndLayout.md#tree-multi-select).

Native consumers that know an attached HWND can acquire its canonical root with
`DxUi::CreateWindowHostAccessibilityProvider(hwnd)` from `<DxUi/DxUi.h>`. Adopt the returned owned COM
reference with `wil::com_ptr::attach`; null means the window or attachment is unavailable. Call only for a
window in the same process. A foreign-thread call dispatches to the owner with a five-second bound; the owner must
pump messages. Null also reports a failed or timed-out dispatch, and a late reply never writes into the caller's
stack. Repeated acquisitions share identity during one attachment. Detach invalidates access to the retired
tree; reattachment creates a distinct identity. Keep the owning module loaded while any provider is retained.
This API requires neither private implementation headers nor a consumer diagnostics build define.

### Selection events

A publish that changes the selection of a Tree or a Grid raises UI Automation's selection events, only while a client
listens: a window host after the focus announcement of the same publish (a list reports its focus, then its selection),
an embedded host from `UpdateAccessibility`. A tree's items are its visible items, of which it selects one, or several
with `SetMultiSelectEnabled(true)`; a grid's are its rows, of which it selects one or several (`GridSelectionMode`). Every
change counts, whatever made it: a click, a key, a UI Automation request or the application's own setters (which are silent
to the delegate, not to clients). The rules are WPF's for its selectors:

- A selection that became exactly one item that was not selected raises `ElementSelected` on that item, which says that the
  others left the selection.
- Any other change raises `ElementAddedToSelection` on each item that joined and `ElementRemovedFromSelection` on each that
  left.
- Each item those name, and each that left a selection that became one new item, also raises the SelectionItem `IsSelected`
  property change.
- More than 20 changed items raise one `Selection_Invalidated` on the control instead, so selecting everything in a long list
  raises one event. So does a change that would name an item without an element: a tree's item that left its rows (removed,
  or hidden by a collapsed ancestor), or a grid's row that left the selection out of view or left the model. A grid's rows
  are virtualized: a snapshot holds those on screen and up to 256 selected ones off screen. `Grid.GetItem` can request
  another offscreen row on demand, subject to the separate 16-row recent-materialization cache above. Of a selection that became
  one new item, that item's `ElementSelected` says the others left it,
  so an item without an element (a tree's item that left its rows, a grid's row out of view or gone) needs no event there.
- Items that only moved and a republish that changed no selection raise nothing. Turning a tree's multi-select off removes
  the items it drops; turning it on keeps the selected item, which changes nothing.

Each item's events come from its own element (a tree item, a grid row) and the invalidation from the control's element,
which is the window's element when a collapsed semantic root (above) stands for the control. The
comparison is made in publishing, never in composition. A control whose selection did not change costs a comparison of
its selected ids and no allocation. A change costs at most the ids between the common start and end of the two
selections, sorted once a side when there are more than 16, and names at most 21 items before it is reported as an
invalidation; a difference in size of more than 20 is an invalidation without comparing an id. A multi-select tree raises
what it did before single selections and grids raised these events.

Something can run while the events are raised: an outgoing call of UI Automation's in a single-threaded apartment
dispatches messages, and a message can hide, remove or replace the control, or disconnect its host. The raising then ends:
the events left are dropped once the host is disconnected (or an embedded view's root is gone), or once the control is no
longer the one published at its path, and never reach an element that is gone. The providers that raise them never touch a
control.

### RichMarkdown incomplete metadata

Status: source-envelope diagnostic integration in development under M5a; final
profile/physical qualification remains separate.

A source-bearing `SemanticRole::Metadata` child MUST expose UIA Group and retain
its exact envelope source range through TextPattern `RangeFromChild`, including
BOM and original line endings. An unclosed YAML/TOML envelope MUST provide the
missing-fence explanation through HelpText and a structured syntax diagnostic
naming the opener/source owner. No input focus is required by diagnostic queries.
Closing/editing the source MUST retire old fragments before another prepared
publication; the closed successor MUST have no stale missing-fence explanation.
The unclosed-fence diagnostic does not validate the payload or establish physical IME/AT support. Closed TOML payloads have a separate source-owned validity or capacity diagnostic, exposed as metadata HelpText; a corrected source retires the old explanation. Closed YAML content also exposes distinct invalid, duplicate-key, unresolved-alias and capacity explanations. Metadata corpus and native qualification remain pending.

Semantic snapshot liveness MUST cover source commits/reset, transient input
service previews/restoration, presentation/profile changes, binding retirement
and destruction before a later snapshot publication. Queries MUST use a data-only
shared epoch rather than dereferencing a live control on a foreign UIA thread.
Providers MUST retain their captured semantic revision, preventing resurrection
on mode/binding cycles even when the CPU semantic document is reused. Geometry
reflow alone MAY retain that identity. Immutable historical document pointers
MUST remain stable for diffs and in-flight queries; liveness is an explicit guard,
not a mutable nullable document accessor. Capture source/epoch pairs before
fallible snapshot staging. Lazy activation failure MUST preserve source/mode;
retirement itself MUST allocate no memory or rebuild a snapshot on the input path.

M4e structural commands use the same atomic source transaction and native/
embedded host synchronization. TSF and UIA TextPattern MUST expose complete
committed raw Markdown, hidden syntax and CRLF ACPs, never intermediate edits or
display coordinates. Source and directional selection publish once. Current
composition blocks semantic commands; source imports/preview/cancel/commit keep
their existing exact transaction policy. Pending analysis MUST NOT be drained
from input. If an active text-service session's cached state is unavailable,
structural commands MUST return Unavailable without mutating source/history.
TryReadNativeTextInputState returning false leaves its output unspecified; callers
MUST ignore it. An unexpected allocation exception while copying the cache enters
host fatal diagnostics.
Hardware Enter falls back to the document's first CR, LF or CRLF spelling if no
current structural plan is available; a document without an EOL uses CRLF.
In supported semantic paragraphs Shift+Enter inserts a Markdown hard-break
marker, replaces a supported single-line selection and retains quote/list
continuation prefixes. Source view and unavailable
structural cases use the same document-EOL raw insertion policy.

In semantic Rich view Ctrl+B/I toggle Markdown styles and Ctrl+Enter toggles
tasks. Enter continues/exits lists or inserts table rows. Tab/Shift+Tab first
navigate a current table cell or indent/outdent an eligible list; otherwise they
MUST return control to host focus traversal. Both native WM_KEYDOWN and embedded DispatchKey MUST
offer Tab to the focused control before host traversal. A declined callback that
retires/unbinds that control or changes focus MUST consume the old frame rather
than traversing a successor. Ordinary live-control layout changes do not alone
cancel logical traversal. Padded-cell navigation retains a
revision-local visual site, including multiple cells at one raw ACP. Literal
pipe/backslash typing in empty/padded cells escapes source spelling. Source view
and raw TSF replacements do not acquire this structural policy. The optional
`sourceTabSpaces` appearance setting (1–16; zero by default) captures Tab in
Source view, an active source-edit region and code-block content to insert that
many spaces, or a tab when `sourceTabUsesTabs` is set. A selected set of physical lines is indented in one undo transaction;
Shift+Tab removes up to that many leading spaces or one leading tab per line.
Source-region edits never reach outside their active interval. Ctrl+Tab remains
available for host traversal. Active text composition suppresses this edit.
Source search returns non-overlapping, scalar/CRLF-safe raw ranges using ordinal
Unicode comparison. Optional whole-word boundaries treat letters, digits,
underscore, combining marks and surrogate units as word characters. Consumers
can highlight matches and apply replacements in one revision-checked edit.
`ReplaceAllSourceMatches` supplies that atomic transaction directly, rejecting
active native composition and read-only editing, with one undo for all matches.
`ReplaceSelectedSourceMatch` replaces the current selection only when it is an
exact current match, also as one composition-safe undo transaction.
`SelectSourceMatch` navigates those exact matches in either direction and wraps
at the source boundary; selection and scrolling use the ordinary editor policy.
`SetSearchMatches` revision-checks ordered, non-overlapping source matches and
maps an optional active match into the existing source-highlight presentation.
Optional search shortcuts route Ctrl+F to the consumer's find-request callback
and F3/Shift+F3 to next/previous matches of the configured query; they are
disabled by default. The consumer owns the find interface and query updates.
The find-request delegate is held across dispatch, may retire its editor, and
is delivered once; observer allocation failure follows the fatal observer policy.
Optional Markdown shortcuts use Ctrl+Shift+1–6 for heading levels,
Ctrl+Shift+0 to clear a heading, Ctrl+Shift+X for strikethrough and Ctrl+`
for inline code. Ctrl+K requests a consumer-owned link editor. They are disabled
by default; Ctrl+0 remains available for zoom reset and AltGr remains text input.
Selection, source-highlight and native composition rectangles are staged with
current layout before painting; selection or highlight changes retire their
prepared geometry until the host prepares the replacement.
Visual arrow navigation enters reordered footnote content in display order even
when its source offset precedes main text; generated marker anchors are not
additional logical caret stops.
Revision-guarded source decorations support background, underline, squiggle and
foreground using accent, subdued, warning and error roles; source edits retire
them. At most 256 decorations and 4096 prepared decoration rectangles are
admitted. With current geometry, the setter rejects an oversized replacement
before changing the previous request. Without current geometry, it retains the
request as Pending for admission at the next preparation. If that preparation
or later reflow exceeds the
rectangle ceiling, requested decorations remain available through the getter,
status reports CapacityExceeded, stale annotation geometry is withheld, and
the document continues to prepare and paint. Clients inspect status after
preparation; subsequent admissible geometry restores the retained request.
High contrast uses the theme text color and outlines backgrounds.
Squiggles draw a connected 5 DIP wave with a 1.8 DIP peak-to-peak height
and 1.15 DIP stroke. Anchor the phase to the document and clip to the
visible decoration span, so a change in formatting cannot restart the wave.
Prepare one reusable path on demand outside paint and retire it with the layout.
An editor context-menu callback receives focus first. Keyboard invocation retains
the selection; a pointer invocation outside it moves the caret to the hit source
position. Selection callback reentry that changes the target cancels the menu.
Supplying localized default-menu labels opts into the asynchronous built-in
Undo, Redo, Cut, Copy, Paste, Select All, Bold and Italic menu. A consumer
context-menu callback takes precedence; the menu's deferred command verifies
editor lifetime and binding before dispatch. It requires a host HWND; embedded
hosts without one use the consumer context-menu callback together with the
public default-menu model and command dispatch APIs.
Default-menu item staging uses an atomic output swap, leaving the supplied model
untouched until staging completes. An unexpected C++ allocation exception enters
host fatal diagnostics; this void operation has no allocation-refusal result.
Consumer context-menu observer unexpected exceptions, including bad_alloc, require host fatal diagnostics;
a delivered observer must never trigger a second fallback menu.
Ctrl+Backspace and Ctrl+Delete erase to the preceding or following word boundary;
rich-view deletion maps visible fragments through the structural source planner.
For a Shift keyboard selection inside one single-line Markdown paragraph or heading,
Backspace and Delete remove the visible fragments. Selecting up to the start of
a formatted word preserves its opener. The planner removes both delimiters when
the entire body is erased. A subsequent explicit selection, even at the same
offsets, owns its exact source interval. Ctrl+Shift+Home and Ctrl+Shift+End
also retain source boundary ownership. Undo restores the directional selection.
Native/UIA word navigation classifies supplementary letters/digits as complete
Unicode 17 scalars, sharing semantic word admission. Mixed BMP/supplementary
letters form one word; emoji remain non-alphanumeric. The legacy BMP Windows
classification and path-separator policy remain unchanged.
Word and grapheme deletion may cross the active source-edit interval. Crossing or leaving that interval
retires its source presentation and resumes ordinary rich navigation at the resulting caret.
Adjacent direct letter, digit, underscore, supplementary scalar, joiner and combining-mark typing is one undo group for at most 64 UTF-16
units and one second between input events. A selection move, command, punctuation,
whitespace, or source revision change ends the group. IME transactions retain
their native composition history policy.
Undo and redo each retain at most 128 immutable source/selection snapshots in
bounded rings. Storage needed for a first push is prepared before publishing an
edit or moving history. Checked admission refusals preserve both histories and the
current source and selection; unexpected C++ allocation exceptions enter host fatal
diagnostics. Held source snapshots remain independently valid.
Document copies retain independent histories; moving a document transfers both
rings and leaves the moved-from history empty.
Source-view and source-region Backspace/Delete runs on those same text elements
coalesce in the same bounded way; direction or explicit word deletion ends a run.
The default-off direct-typing auto-pair policy inserts matching parentheses,
brackets, braces, quotes, asterisks or underscores as one undo transaction,
placing the caret between them or preserving the direction of a wrapped source
selection. For a collapsed caret, a following word element suppresses pairing;
symmetric quotes/markers also stay literal after a word element. Neighbor checks
reuse the undo word policy over bounded Unicode scalar/CRLF slices. Typing an
existing matching closer advances the caret without changing source or history.
Selection wrapping remains explicit regardless of neighboring word context.
Native composition is never paired. Empty table-cell scaffolds use
their structural cell-edit transaction and retain the interior caret.
Default-off smart typography converts three periods to an ellipsis, two and
three hyphens to en and em dashes, and direct straight quotes to contextual
curly quotes. Each replacement is a single undo transaction. It declines code,
opaque inline syntax, active source-region editing and native composition;
an admitted pair takes precedence when both policies are enabled. Suppressed
in-word pairing leaves smart apostrophe handling available.
Default-off Markdown auto-format recognizes empty-line heading, bullet,
ordered-list, quote, thematic-rule and triple-backtick/tilde fence triggers at
top level and in parser-proven empty quote/list containers.
A completed marker is one undo transaction; a fence trigger creates
a closed block with the caret on its empty body line. Trigger recognition
precedes auto-pair and smart typography, and declines code, nonempty lines,
source-region editing and native composition. A new trigger requires current
syntax; once started, its revision and selection guard allow completion while
replacement syntax is still pending.
Profile, view, source-presentation and read-only transitions retire pending
typing-policy context even if the raw source revision is unchanged.
Escape and editing/navigation command chords also end a pending trigger group.
Rich-view deletion also groups adjacent single plain-source erasures; structural
wrapper removal, transformed tokens and disjoint fragments remain separate
transactions so their ownership is preserved.
The source-exact SetQuote command toggles or adds/removes one quote level for
supported selected physical text lines as one transaction, including list-owned
lines with representable container prefixes. A mixed toggle quotes the
unquoted lines while preserving existing quotes, including parsed empty-line
trivia with representable prefixes. It declines lazy missing prefixes and
selections containing unsupported blocks rather than partially rewriting them.
An intersected code block, HTML block, table, thematic rule or reference
definition is quoted or unquoted as a whole, preserving its physical lines.
SetCodeBlock wraps supported top-level paragraph lines or a container-owned
paragraph with representable physical prefixes in a tilde fence longer than any
contained run, or unwraps a top-level or representable container fence, whether
closed or unclosed.
When a list marker belongs to the opening fence line, it is transferred to the
first body line, or retained as an empty list item when the fence has no body. SetCodeLanguage
replaces a current fence info string, including one in a list or quote.
Ctrl+Enter in a top-level or representable quote/list-contained fenced block exits to an empty following source line;
an unclosed block receives its matching closing fence first, in one undo step.
InsertMath in the RichMarkdown profile wraps a selected source expression, or
inserts a supplied nonempty expression, using inline or display delimiters.
It selects the expression and rejects conflicting delimiters, inline multiline
payloads, opaque inline interiors and expressions beyond native math source
capacity. Display insertion uses own-line delimiters and selects the expression;
it accepts whole physical paragraph lines, retaining quote/list container
prefixes on both generated continuation lines. A top-level supplied expression
may contain multiple physical lines. Partial physical lines, table cells and
multiline values within containers are unavailable.
An unmatched math opener cannot claim a closing delimiter inside a subsequent
recognized inline code span, HTML token or angle autolink; those tokens retain their Markdown
ownership and the unmatched opener remains literal.
Math ownership lookahead uses a leaf-owned, source-bounded terminator index and
bounded scheme inspection, so multiple openers and repeated invalid angle
prefixes do not repeatedly scan the remaining leaf for the same terminator.
The same index excludes escaped and ineligible closing delimiters before a
failed opener scans; the over-capacity opaque-source fallback is preserved.
InsertHardBreak preserves representable quote and nested-list prefixes, replacing
each list marker on the split line with equal-width continuation indentation.
Unrepresentable lazy prefixes remain unavailable.
The non-mutating command-state query reports current style, heading and list
presentation without constructing an edit; unavailable editor states report
`available = false`. Applicability remains unknown for an enabled rich editor
until its structural planner predicates are available without edit construction.
Code-exit, code-language, math-insertion, literal-insertion and thematic-break applicability share nonallocating source admission predicates
with the planner and reads the cached native composition marker without copying
its text; an active session with no valid cache remains unavailable.
InsertThematicBreak inserts a separated rule at a top-level caret, retaining
the existing text and line-ending convention; unsupported container positions
decline rather than rewriting a prefix.
ClearFormatting removes complete selected strong, emphasis, strikethrough and link
wrappers as one transaction. Single-style partial ranges and inline-code spans
reuse the structural style splitter. A completely selected angle or bare
autolink becomes escaped visible text so reparsing does not recreate the link;
mixed nested partial selections and object intersections remain unavailable pending further splitting.
InsertEscapedText inserts or replaces a plain source selection with bounded,
single-line literal text, escaping ASCII Markdown punctuation.
InsertImage creates an inert Markdown image with escaped alt/title and a
validated remote or local destination. Absolute local paths use the same
document-relative URI builder as file paste. A selected plain source range can
supply the alt text; insertion inside a complete emphasis/strong/strike body
preserves its wrappers, while opaque inline intersections decline the command.

A task press MUST stage an immutable current source plan without editing text.
Only matching release inside its checkbox can apply it. Leaving the rectangle,
capture/focus loss, source/layout/binding retirement or stale selection cancels
the gesture. Capture release is a reentrancy boundary; lifetime, binding and
interaction revision are rechecked before application. Links remain inert.
Structured semantic children/actions/styles follow the contract above; no physical IME/AT or
ARM64 runtime qualification follows from synthetic transport/client tests.

RichTextEditor's explicit M4d semantic rendering preview keeps TSF/UIA document
text, selection, history and composition offsets in exact raw UTF-16 source ACPs.
Range rectangles use actual mapped glyph fragments; hidden-only ranges remain
empty and transformed/image/task tokens are atomic. Source-range scrolling uses
these fragments without taking focus. Source line units remain ordered raw ACP
partitions, with cell-local wrapping and atomic objects coalesced across wrapped
SDK lines. All geometry is unavailable until its current host/source/resource
publication is acknowledged; queries never finish pending preparation. This is
per editor: pending work in a sibling preview MUST NOT revoke current semantic
actions, glyph geometry or vertical navigation. The editor's host binding, exact
source revision, viewport width, typography/resource epochs and semantic document
identity must remain coherent. Its own source/width/resource changes still reject
old geometry immediately, including after undo restores equal source bytes.
During pending semantic preparation, logical commands default to raw source
graphemes. A tracked body erasure at the visible start of a heading or a list
item can retain structural ownership for the next Backspace. At the visible
end of a list item, Delete can likewise join a compatible following sibling.
Use the matching profile and retained syntax to prove the boundary, and apply
only edits that remain outside the prior erasure after rebasing. Preserve the
preceding item's marker and any checkbox. A first nested item outdents one level.
The structural change is independently undoable. Within an inline, a single
literal punctuation grapheme can end an undo group without losing ownership
of the wrapper for the following word deletion. Never reuse stale geometry.
Exact document Home/End includes
trailing raw trivia. A collapsed visual delete from inside a transformed/object
source token removes its complete owned token through one undoable source plan;
programmatic replacement and imported text-service state retain exact ACPs.
Generated separators use the explicit compatible M4e joining policy. Current semantic UIA children and format attributes follow the contract above; physical IME/AT and platform qualification remain separate.

M4d.2 source caret geometry distinguishes empty/trailing/container-only lines and
empty/padded cells without adding source characters. TextPattern2, TSF selections
and RangeFromPoint continue to expose exact raw UTF-16 ACPs. Native visual site
affinity disambiguates equal-ACP cells for painting and text-service caret bounds;
an unchanged source/selection synchronization retains it. Double-clicking a
caret-only semantic site keeps a collapsed raw selection and the clicked cell
affinity instead of selecting a neighboring paragraph/cell word. It inserts no
source and creates no history entry. Explicit source
selection or source/mode/profile replacement clears it. Caret-only boxes do not
give hidden/generated source ranges selection rectangles. Empty physical-line
deletion respects raw Unicode graphemes and CRLF; empty cell scaffolding owns no
deletable token. M4e semantic typing/commands materialize the focused padded
cell without virtual ACPs; raw imports retain exact source replacement. Synthetic
composition transport and in-process UIA clients complement the separate physical
IME/assistive-technology qualification gates.

Soft-wrap caret affinity is visual state beside the source selection. At an offset that ends one visual line and
starts the next without a hard break, `PreparedLayout`/`PreparedDocumentLayout::Caret(position)` and
`CaretAffinity::Downstream` draw the caret at the next line's start; `CaretAffinity::Upstream` draws it at the
preceding line's end. Everywhere else the affinities give identical geometry. In the editor's ordinary (non-semantic)
layout, `End` and `Shift+End`, a pointer hit on a cluster's trailing edge and a vertical move landing on one choose
`Upstream`; `Home`, Left/Right, word and document movement choose `Downstream`. `Home`, `End` and vertical movement start
from the line the caret is drawn on. The choice holds only while the selection epoch, source revision and document binding
it was made for are current, and it survives reflow and preparation; any other selection change (programmatic, text
service, UI Automation, find), an edit, IME commit, undo/redo or rebinding returns to `Downstream`. Painting, caret
reveal and the text-service caret bounds use it; source selection, TSF/UIA ACPs, ranges and undo records never contain
it. Semantic Rich geometry keeps its own source-site affinity.

Double-click word selection in TextField, editable ComboBox and RichTextEditor classes complete Unicode scalars: a
supplementary-plane letter or digit (for example U+20000 U+20001) is one word character and a surrogate pair is never
split or classed as punctuation.

The control that called a native publish treats it as a reentrancy boundary too: before touching itself again or
calling a pending delegate, it checks that its lifetime survived the publish. Tree and Grid selection helpers that
allow their input callers to continue report whether the control survived both its delegate and accessibility
publishing, and so do Tree's selection requests (Select, AddToSelection and RemoveFromSelection), which return false
for a tree that did not survive them. A handled input (including select-all and keyboard group collapse) remains
handled when the control is destroyed, but performs no subsequent focus, capture, activation or invalidation. Tree
model reconciliation does not call its pending selection-set delegate once publishing has destroyed the tree, and a
multi-select mode change does not invalidate after that destruction. A provider's own identity checks and the event
raiser's checks protect their continuations independently; retaining a provider or snapshot does not retain the
control.

Grid SelectionItem AddToSelection and RemoveFromSelection report successful accepted changes when a delegate updates or arranges sibling detail controls. Such geometry changes alone do not retire the row. Destroying/detaching the owner, replacing its model, or reassigning even the same model still invalidates the retained action/provider. Row identity is revalidated after callbacks and accessibility publication.

Native text-store layout notifications include focused text-control bounds and typography changes, window moves, DPI changes, and publication of changed prepared content. Locked TSF notifications use the existing coalesced deferred path; callbacks are lifetime and session guarded.

Read-only text mutation through `SetText` and `InsertTextAtSelection` returns
`TS_E_READONLY`, consistently with query admission and [the TSF return-value
contract](https://learn.microsoft.com/en-us/windows/win32/tsf/text-store-return-values).
Read-only selection and geometry queries remain available. Masked-field access
refusal is a separate transport policy and retains its existing access-denied
result.

Source highlight input remains available exactly as submitted. Preparation unions
overlapping coverage, with `current` taking priority, before querying geometry;
duplicated full-document intervals must not multiply retained rectangles. The
prepared top-order/prefix-bottom index selects visible highlights without mapping
source or allocating during painting. Source changes retire highlights as before.

RichTextEditor native input boundaries decline explicit nonthrowing precommit allocation refusal
without changing document source, revision, selection or undo history. A failed
trail-surrogate insertion retains the pending lead for a retry. Once source or
selection publication, capture, or a binding change has occurred, the owned input
remains handled and must not fall through to an unrelated application command.
Lifetime tokens guard the failure continuation itself. Allocation failure in
application observer callbacks retains the explicit fatal observer policy;
all other unexpected observer exceptions require the same fatal outcome, not continuation after the committed change.
Embedded key and character dispatch declines checked nonthrowing allocation refusal before entering
an application control callback. Once an arbitrary control callback has begun,
the host cannot infer whether it committed. An unexpected exception requires fatal diagnostics; it must not be
treated as an ordinary consumed failure followed by continued input. A matching character receipt is consumed
once before the callback. Published source `5fc4d4c` still has legacy recovery: its correlated character overload
can return false after consuming a matching receipt when `OnChar` returns false or a non-allocation standard
exception is swallowed. The latter violates the new failure policy; the false-callback case retains its separate
correlated-transport adoption condition. A
false return MUST NOT authorize retry or retargeting. Before a transport adopts
correlated receipts, those post-consumption results MUST be repaired and tested
to report the character handled; this retained adoption condition is not an
implemented repair. This does not promise
rollback of arbitrary consumer code or change the fatal observer policy.

RichTextEditor exposes prepared `RichTextScrollInfo` and finite, clamped
`SetScrollOffsetDip` requests. Pending/hidden/detached geometry refuses; disabled
controls refuse changes, while read-only controls allow navigation. Scrolling
preserves source, source selection, undo history and focus. Text-store layout and
accessibility geometry are republished before a committed scroll observer runs;
application reentrancy is lifetime and binding guarded. Observers hold their own
callback registration across replacement and publish the predecessor offset
before invocation. They may scroll reentrantly or retire the control. No-op
offsets are silent. Automatic caret reveal and clamp occur in preparation;
painting and geometry queries never mutate scroll. The opt-in vertical scrollbar
reserves a stable lane before layout (leading for RTL), uses the canonical shared
thumb geometry/theme, and owns only its captured drag. Escape/capture loss ends
that gesture. Wheel input at the document edge remains available to ancestors.

Emoji shortcode expansion MAY be supplied by an application at insertion time.
The library does not parse or expand shortcodes. An application using
`RichTextEditor::ApplySourceEdits` MUST retain and revalidate its source snapshot,
revision, selection and owner/focus/composition policy before committing an
admitted replacement. The synchronous edit requires valid source boundaries and
borrows replacement text only for the call; stale or invalid work MUST NOT
change source or history.

ScrollPanel commits its offset before notifying the scroll observer. An unexpected
exception from that callback requires host fatal diagnostics, not continued scrolling
after suppression. A normally returning callback may replace its
subscription or retire the panel without invalidating the retained call storage.

A ComboBox popup, selection or submit callback may transfer a surviving control to a
different host. The old input request MUST stop before opening a popup, syncing
text input or invalidating through its previous host.
