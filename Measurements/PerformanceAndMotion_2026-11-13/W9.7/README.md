# W9.7 Accessibility snapshot residency

Plan item W9.7 of the [performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md); behavior in
[input and accessibility](../../../Specs/UI/UI_InputAndAccessibility.md#incremental-publication) ("what the library holds, and
until when") and [record build cost](../../../Specs/UI/UI_InputAndAccessibility.md#record-build-cost) (memory).

- **Source**: base `344b43cf5` (the integration tip after `W8.3`), this item's commit on top. **Build**: x64 Release, MSVC 14.52.
  **Adapter**: WARP (Microsoft Basic Render Driver). **OS**: Windows 11 build 26300. Counts are exact byte counts of the
  generation's accounting (`AccessibilitySnapshotHeapBytes`, which equals what the heap frees: `TestSnapshotBytesMatchTheHeap`,
  106,987 B reported and freed) and heap bytes freed measured by the test allocator, so they do not depend on timing.
- **Gate**: `DxUi.EmbeddedTests.exe --test-accessibility-residency` (`Tests/Embedded/Embedded.Tests.AccessibilityResidency.h`, also run by
  the Embedded suite) on the `FX12` `form-10k` definition (10,000 controls, one client: the client gate's override), every incremental
  publication verified against a whole build; and the UI Automation client test
  `TestAccessibilityClientGateEmbeddedLastListenerLeavesReleasesTheBaseline` in the Accessibility suite.

## Clause 1: at most 512 B per non-text control record

Two figures, never one. The gate is judged on the record's own bytes (a reading made during the implementation, not a decision of the developer;
recorded as such in the plan):

| | Bytes |
| --- | --- |
| A non-text record's own bytes: hot core 376 B plus the parts it holds (none) | **376** (gate 512: met) |
| What a non-text control costs in a generation, all-in (8,002 records, 4,599,418 B) | **574** |
| The same averaged over the whole 10,000-control form, text fields included (6,587,921 B) | 658 |
| A text control's record adds about | 994 |

Where a non-text control's 574 B go (B per control): its record in the block with the spine and chunks 392 (the 376 B core and 16 B
of spine and chunks), name strings 7, bounding rectangles and scroll scopes 89, path index 16, address, ordinal and fragment
tables 68, label index 0. The 376 B is the record, not the cost of a control. Whole 10,000-control form: records 4,410,870, name
strings 64,000, rectangles and scroll scopes 1,068,407, path index 262,223, address, ordinal and fragment tables 782,381, label
index 40 (total 6,587,921 B).

## Clause 2: after one value change, all generations at most 1.1 x one generation

One generation 6,587,921 B. After one label's text changes: the published generation 6,588,281 B; the event baseline is the
published generation itself; no stand-in and no queued notification is held; the generation before it is held by nothing in the
library and would add 6,055 B if a client held it (it shares its records, rectangles and tables). All generations together:
**1.00097 x** one generation (met; was already met before this item).

## Clause 3: 0 retained text copies beyond the shared buffer

Not met before this item, in the case the first measurement missed: the 64 Ki-unit text is in the whole build and then changes.
A whole build keeps every record in one block that lives while any record of it is shared, so the replaced field record, with the old
131,072 B text it owns, stayed in the published generation until the next whole build (the generation before it freed 6,055 B when
released alone, not the 137,862 B it carried). Now records that own heavy storage (a text, grid, tree or tab part, a shared text
buffer, a string over 256 units) are allocated on their own: on `FX12`'s form 2,000 records of 10,000. After the change the generation
before it, held alone, frees **137,862 B** when released (the old text 131,072 B and its record), nothing else holds the old text, and
the text copy counter `accessibility.textCopies` stays 0. **Met.**

## The last listener leaves

An embedded view reads that no client listens where it next acts (a provider call, `UpdateAccessibility`). Test on the form with a
64 Ki-unit field: the view is unrequested while nobody listens and a change is recorded; a listener arrives and the first provider
call builds it, the event baseline staying the generation before it (2 generations held); the listener leaves and the next provider
call makes the baseline the published generation: the library's reference to the older generation is gone (2 holders to 1, the test's
own) and releasing it frees 137,862 B. A text range and an element a client holds keep answering (the range read 65,536 units after
the listener left and the text changed), a worker thread reads the published generation while the listener comes and goes four times
(owner-confined baseline), and a returning listener's change publishes once. With a real UI Automation client (the Accessibility suite):
it hears nothing of the change owed to it or made unheard while it was gone, and the change made after it subscribed again is heard once.

## Not measured

Narrator, NVDA and an out-of-process client; ARM64; a window host's baseline (unchanged: its drain advances it, and its providers pin no
snapshot); hardware adapters (the counts are heap bytes and do not depend on the adapter).

## Measured on 1 December 2026: the cost of a whole build

A whole build of `form-10k` (x64 Release, WARP; median of 21 whole builds, three rounds, on a machine running other builds) has a live
peak of 10,337,616 B above its start, against 6,573,179 B with the sealing of before the item (+3.76 MB), 6,357 allocations against
4,355, and 12.65 MB asked against 8.69 MB. "Before the item" is the earlier sealing restored at the tip, not a build of the parent
commit. The cause: the build vector and the new vector of light records live side by side while the build is sealed. An incremental
update is unchanged (8 allocations, 6,767 B). A record that owns heavy storage costs 16 B more by the test allocator and about 24 B with
heap block headers. These are costs of the item, stated as measured and not corrected.
