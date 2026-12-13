# Active work

Files in this directory are non-normative execution or decision records; current requirements stay in the owning
domain spec under `Specs/<Domain>/`. This index is routing only. Every direct plan in this directory is listed
exactly once, as a bullet that opens with its bold status and a colon (`- **ACTIVE**:`), links its title to its
file, and ends with an em dash and its purpose. `ACTIVE` is executable work, `HOLD` paused work, `DECISION`
unresolved product intent, and `RETIRED` a bounded tombstone that names its retirement date, reason, current
owner, and a `git show` recovery command.

- **ACTIVE**: [Remaining work and qualification](RemainingWork_2026-11-04.md) — the general DxUi execution and qualification ledger, with a verified checkpoint, ordered tasks and deferred decisions.

- **ACTIVE**: [Performance and motion: speed, frame rate, memory and animation](PerformanceAndMotion_2026-11-13.md) — the one plan for making DxUi faster, raising its frame rate, lowering its memory use and animating every interactive change, on the Windows 11 version 25H2 baseline. Budgets `G1`–`G15`, assumptions `A1`–`A16`, 45 verified facts about today's cost, fixtures `FX1`–`FX14` and 92 items in waves `W0`–`W10`: measurement, correctness fixes, quick wins, frame clock, retained scene and regions, the motion system with a new `Expander` control, text and layout, rich documents, accessibility and IME cost, memory, and scale with a conditional GPU backend. It replaces the archived runtime efficiency study, its challenge review and the frontier plan and carries their confirmed decisions; the default presentation mode (`A5`) is still the developer's to decide. Implementation started on 13 November 2026; the plan's ticked items are the ones implemented.

- **ACTIVE**: [Performance and motion, part 2: motion, compositor layers and scale](PerformanceAndMotionPart2_2026-12-13.md) — everything that remains of the performance and motion plan of 13 November 2026, closed on 13 December 2026 with what was built: the close-out of items built in part (`W5.4`, `W5.5`, `W5.6`, `W5.12`, `W5.13`, `W10.1`, `W10.3`) and the `W0.10` judged scroll run, with the checks owed across them; the rest of compositor layers (`W5.9`) with independent scrolling, compositor animations and the layer cap (`W5.10`, `W5.11`, `W9.8`); and the items not started (`W5.14`, `W5.15`, the conditional `W10.4`) with the `TabControl` tab drag picture. Item numbers are kept from the first plan.

- **HOLD**: [RichText proofing and Markdown decoration infrastructure](RichTextProofingSupport_2026-11-24.md) — future API wave (`DX-SPELL-1`–`DX-SPELL-8`: canonical prose-segment visitors, layered viewport-clipped decorations, `O(1)` typing suppression, rich context-menu hit offset, display-range replacement planner, front-matter scalar query, publication callbacks, and smooth continuous Bezier wave rendering for `RichTextDecorationKind::Squiggle`) enabling consumer simplification and familiar squiggles in RedTilde without moving dictionaries or spellcheckers into DxUi. Plan only; paused pending coordinated API bump.

- **ACTIVE**: [Native diagram routing and rich editing improvements](NativeDiagramRoutingAndRichEditing_2026-12-05.md) — own shared Mermaid routing, positive-corpus layout recovery, diagram replay/export and demonstrated math and editing seams for RedTilde adoption.

The [API 5 failure-policy execution record](../Done/FailurePolicy_2026-11-02.md#ordered-implementation-and-acceptance) closes library implementation and x64 qualification; the current plan retains formal performance-policy qualification, broader admission and product adoption separately. The owner's 7 November delivery scope requires x64 runtime tests and all three ARM64 compilation profiles, with ARM64 runtime explicitly set aside.

[Completed and superseded records](../Done/README.md#earlier-completed-records) retain decisions, evidence, failures and detailed appendices.
[The consolidation ledger](../Done/WipConsolidation_2026-11-04.md#pending-item-coverage) accounts for every original unchecked direct-plan item.
Add new in-scope work to the current plan instead of creating another overlapping queue.
