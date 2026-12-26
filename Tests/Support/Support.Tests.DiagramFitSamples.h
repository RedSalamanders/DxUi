#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace SemanticDiagramTests
{
// Admitted syntax with twenty-four wide ranks. Default typography can be
// fitted, while the largest supported labels exceed the intrinsic extent cap.
inline std::wstring LayoutCapacityBody()
{
    std::wstring body = L"graph LR";
    for (unsigned node = 0u; node < 24u; ++node)
        body += L";A" + std::to_wstring(node) + L"[WWWWWWWWWWWWWWWWWWWWWWWW]";
    for (unsigned node = 1u; node < 24u; ++node)
        body += L";A" + std::to_wstring(node - 1u) + L"-->A" + std::to_wstring(node);
    return body;
}

// Exact positive fixtures from RedTilde 3f00278e283966c7890e68d24dc0d6773732de4f.
inline constexpr std::wstring_view diagramFitSamples[] = {
    // docs/examples/complex-flowcharts.md:9
    LR"MD(```mermaid
flowchart TD
Start([Open document])
Read[Read UTF-8 bytes]
Validate{Valid source?}
Reject[Keep existing document]
Decode[Decode source]
Revision[Publish immutable revision]
Parse[Analyze Markdown]
Math[Prepare equation leaves]
Graph[Prepare diagram leaves]
Text[Prepare text layout]
Ready{All visible work ready?}
Frame[Complete native frame]
Edited{Source edited?}
Dirty[Mark document changed]
Snapshot[Queue recovery snapshot]
Save{Save requested?}
Stage[Write staged file]
Replace[Replace destination]
Saved([Saved revision])
Failed[Retain dirty source]
Start --> Read --> Validate
Validate -->|no|Reject
Reject --> Start
Validate -->|yes|Decode --> Revision --> Parse
Parse --> Math
Parse --> Graph
Parse --> Text
Math --> Ready
Graph --> Ready
Text --> Ready
Ready -->|pending|Ready
Ready -->|complete|Frame --> Edited
Edited -->|yes|Dirty --> Snapshot
Snapshot --> Parse
Edited -->|no|Save
Save -->|yes|Stage --> Replace
Replace -->|success|Saved
Replace -->|failure|Failed
Failed -->|retry|Stage
Save -->|no|Frame
```
)MD",
    // docs/examples/complex-flowcharts.md:58
    LR"MD(```mermaid
flowchart LR
Client([Client request])
Gate{Admitted?}
Denied[Decline request]
Cache{Cached result?}
Hit[Reuse prepared result]
Queue[Join bounded queue]
Worker[Run owned work]
Check{Still current?}
Discard[Discard stale result]
Publish[Publish completion]
Retry{Retry allowed?}
Backoff[Wait for retry]
Error[Report local error]
Done((Complete))
Client --> Gate
Gate -->|no|Denied --> Done
Gate -->|yes|Cache
Cache -->|yes|Hit --> Done
Cache -->|no|Queue --> Worker --> Check
Check -->|yes|Publish --> Done
Check -->|no|Discard --> Done
Worker -->|recoverable error|Retry
Worker -->|permanent error|Error --> Done
Retry -->|yes|Backoff --> Queue
Retry -->|no|Error
Client -->|cancel|Discard
```
)MD",
    // docs/examples/complex-flowcharts.md:93
    LR"MD(```mermaid
flowchart RL
Input([Source α and β])
Scan[Scan tokens]
Index[Build line index]
Ready{Ready revision}
Compose[Compose view]
Split[Split view]
Inspect[Read-only inspector]
Output((Presented))
Input --> Scan & Index
Scan & Index --> Ready --> Compose & Split
Ready --> Inspect
Compose -->|first frame|Output
Compose -->|warm frame|Output
Split --> Output
Inspect --> Output
Output -->|new revision|Input
```
)MD",
    // docs/examples/complex-state-and-class-diagrams.md:9
    LR"MD(```mermaid
stateDiagram-v2
direction LR
state "Waiting for a file" as Idle
state "Preparing local data" as Preparing
state "Sending chunks" as Sending
state "Waiting to retry" as Backoff
state "Checking received data" as Verifying
state "Publishing result" as Publishing
[*] --> Idle
Idle --> Preparing : choose file
Preparing --> Sending : ready
Preparing --> Failed : invalid data
Sending --> Sending : next chunk
Sending --> Backoff : temporary error
Backoff --> Sending : retry
Backoff --> Failed : retry limit
Sending --> Verifying : all chunks sent
Verifying --> Publishing : digest matches
Verifying --> Failed : digest mismatch
Publishing --> Complete : result committed
Publishing --> Failed : publish failed
Preparing --> Cancelled : cancel
Sending --> Cancelled : cancel
Backoff --> Cancelled : cancel
Verifying --> Cancelled : cancel
Failed --> Idle : choose another file
Complete --> [*]
Cancelled --> [*]
Sending : progress is revision-bound
Failed : source and diagnostics retained
```
)MD",
    // docs/examples/complex-state-and-class-diagrams.md:46
    LR"MD(```mermaid
stateDiagram
direction TB
[*] --> Closed
Closed --> Closed : successful request
Closed --> Open : failure threshold
Open --> HalfOpen : quiet interval elapsed
HalfOpen --> Closed : probe succeeds
HalfOpen --> Open : probe fails
Closed --> Stopped : shutdown
Open --> Stopped : shutdown
HalfOpen --> Stopped : shutdown
Stopped --> [*]
Closed : ordinary requests allowed
Open : new requests declined
HalfOpen : one bounded probe
```
)MD",
    // docs/examples/complex-state-and-class-diagrams.md:68
    LR"MD(```mermaid
classDiagram
direction LR
class Document
class MarkdownDocument
class Revision
class SourceSnapshot
class Editor
class DerivedView
class OutlineView
class SourceMirror
class EquationInspector
class RecoveryStore
Document : +title
Document : +save(path)
MarkdownDocument : +replaceSource(text)
Revision : +number
Revision : +sourceUnits
SourceSnapshot : +sameRevision(other)
Editor : +applyEdit(range)
Editor : +undo()
DerivedView : +prepare(snapshot)
OutlineView : +navigateToHeading()
SourceMirror : +readOnly
EquationInspector : +notation
RecoveryStore : +queueSnapshot()
Document <|-- MarkdownDocument
DerivedView <|-- OutlineView
DerivedView <|-- SourceMirror
DerivedView <|-- EquationInspector
MarkdownDocument --> Revision : current
SourceSnapshot --> Revision : observes
Editor --> MarkdownDocument : edits
Editor --> SourceSnapshot : publishes
OutlineView --> SourceSnapshot : reads
SourceMirror --> SourceSnapshot : reads
EquationInspector --> SourceSnapshot : reads
RecoveryStore --> SourceSnapshot : checkpoints
```
)MD",
    // docs/examples/complex-state-and-class-diagrams.md:113
    LR"MD(```mermaid
classDiagram
direction TB
class NativeObject
class EquationObject
class DiagramObject
class Parser
class Layout
class DeviceCache
class RenderTarget
NativeObject : +sourceRange
NativeObject : +prepare()
EquationObject : +notation
DiagramObject : +nodesAndEdges
Parser : +parse(source)
Layout : +measure(width)
DeviceCache : +resourceGeneration
RenderTarget : +drawPrepared()
EquationObject --|> NativeObject
DiagramObject --|> NativeObject
Parser --> NativeObject : creates model
NativeObject --> Layout : supplies model
Layout --> DeviceCache : prepares resources
DeviceCache --> RenderTarget : supplies cached content
Parser -- Layout : shares source identity
```
)MD",
    // docs/examples/mermaid-display-regressions.md:28
    LR"MD(```mermaid
flowchart TB
Notebook -->|Retain the exact Markdown source| Source
Notebook -->|Prepare a readable preview| Compose
```
)MD",
    // docs/examples/mermaid-display-regressions.md:79
    LR"MD(```mermaid
stateDiagram-v2
direction LR
[*] --> Draft
Draft --> Reviewed: Review
Reviewed --> Saved: Save
```
)MD",
    // docs/examples/mermaid-sequence.md:9
    LR"MD(```mermaid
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
)MD",
    // docs/examples/mermaid-supported-families.md:61
    LR"MD(```mermaid
gantt
dateFormat YYYY-MM-DD
title Invented notebook review
section Writing
Draft : 2026-11-03, 2d
Review : 2026-11-05, 1d
```
)MD",
    // docs/examples/mermaid-supported-families.md:72
    LR"MD(```mermaid
mindmap
  root((Notebook))
    Drafts
      Ideas
    Research
```
)MD",
    // docs/examples/technical-notes.md:24
    LR"MD(```mermaid
stateDiagram-v2
direction LR
[*] --> Draft
Draft --> Reviewed : Review
Reviewed --> Saved : Save
```
)MD",
};
inline std::wstring_view DiagramFitBody(std::size_t index) noexcept
{
    const auto fence = diagramFitSamples[index];
    const auto start = fence.find(L'\n') + 1u;
    return fence.substr(start, fence.rfind(L"\x60\x60\x60") - start);
}
// docs/examples/complex-flowcharts.md, F04.
inline constexpr std::wstring_view dependencyOrderingBody =
    L"graph BT\nSource[Source revision]\nSelection[Selection state]\nTheme[Theme and DPI]\nSyntax[Parsed syntax]\n"
    L"Metrics[Measured labels]\nGeometry[Native geometry]\nResources[Device resources]\nPaint[Paint cached content]\n"
    L"Surface([Completed surface])\nSource --> Syntax\nSyntax --> Geometry\nTheme --> Metrics --> Geometry\n"
    L"Theme --> Resources\nGeometry --> Paint\nResources --> Paint\nSelection --> Paint\nPaint --> Surface\nSource --- Selection\n";
// Exact file-operation diagrams whose routing was compared with another
// renderer on 2026-12-26. Long captions make each one wide.
inline constexpr std::wstring_view copyDecisionsBody   = LR"MD(flowchart TD
    Start["Qualified Copy item"] --> Inspect["Revalidate source, target and write route"]
    Inspect -->|refused or unsafe same object| Retained["No new delivery, source retained"]
    Inspect -->|decision required| Question["Ask or apply an eligible current grant"]
    Question -->|Skip or Cancel| Retained
    Question -->|valid Replace or fresh sibling| Write["Write through the selected executor"]
    Inspect -->|eligible new name or directory merge| Write
    Write -->|proved no commit| Retry["Settle owned cleanup and test retry eligibility"]
    Retry -->|unchanged facts and allowed Retry| Inspect
    Retry -->|otherwise| Retained
    Write -->|publication unknown| Unknown["Indeterminate, retain recovery evidence"]
    Write -->|publication proved| Published["Record actual final name and receipt"]
    Published -->|Verify requested| Verify["Verify exact delivered content"]
    Verify -->|mismatch, unavailable or canceled| VerifyIssue["Report verification outcome, retain delivered copy"]
    Verify -->|matched| Copied["Copied, source retained"]
    Published -->|Verify off| Copied
)MD";
inline constexpr std::wstring_view moveDecisionsBody   = LR"MD(flowchart TD
    Start["Qualified Move item"] --> Route{"Selected strategy"}
    Route -->|Copy-only accepted| CopyOnly["Copy decisions, keep original"]
    Route -->|Native| Native["Provider-native operation"]
    Native -->|known Local or Curl directory collision| Merge["Rename merge after fresh checks"]
    Native -->|proved success| Done["Report actual Move results"]
    Native -->|other known non-commit| Conflict["Use the eligible conflict decision"]
    Native -->|unknown| Unknown["Indeterminate, retain recovery evidence"]
    Merge -->|children settle| Done
    Conflict -->|fresh qualified grant| Native
    Conflict -->|keep or Cancel| Retained
    Route -->|Managed| Copy["Apply Copy decisions with proof for source cleanup"]
    Copy -->|copy unproved, failed or skipped| Retained["Retain source, report delivery separately"]
    Copy -->|publication unknown| Unknown
    Copy -->|publication and required proof match| Remove["Remove exact unchanged source"]
    Remove -->|committed removal| Done
    Remove -->|known refusal and authority still available| Cleanup["Removal-only decision"]
    Cleanup -->|eligible Retry| Remove
    Cleanup -->|keep or Cancel| Retained
    Remove -->|proof changed or source retained| Retained
    Remove -->|outcome unknown| Unknown
)MD";
inline constexpr std::wstring_view operationStatesBody = LR"MD(stateDiagram-v2
    [*] --> Preparing
    Preparing --> AwaitingAcceptance: selected roots qualified and a decision is needed
    Preparing --> Ready: preparation and required receipts complete
    AwaitingAcceptance --> Ready: accepted and revalidated
    Preparing --> Terminal: preparation refused before mutation
    AwaitingAcceptance --> Terminal: declined or facts changed
    Ready --> Waiting: enter queue and interlock gate
    Ready --> Terminal: pre-dispatch failure
    Waiting --> Running: gate clears and dispatch is qualified
    Waiting --> PreparingExecution: deferred directory Delete reserves its scope
    Waiting --> Terminal: admission refused before dispatch
    PreparingExecution --> Running: rebind and permanent consent succeed
    PreparingExecution --> Terminal: refused before mutation
    Preparing --> Stopping: stop requested
    AwaitingAcceptance --> Stopping: stop requested
    Ready --> Stopping: stop requested
    Waiting --> Stopping: stop requested
    PreparingExecution --> Stopping: stop requested
    Running --> Stopping: execution settles or stop requested
    Stopping --> Terminal: receipts, owned cleanup and workers settled
    Terminal --> [*]
)MD";
} // namespace SemanticDiagramTests
