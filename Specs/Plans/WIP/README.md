# Active work

Files in this directory are non-normative execution or decision records; current requirements stay in the owning
domain spec under `Specs/<Domain>/`. This index is routing only. Every direct plan in this directory is listed
exactly once, as a bullet that opens with its bold status and a colon (`- **ACTIVE**:`), links its title to its
file, and ends with an em dash and its purpose. `ACTIVE` is executable work, `HOLD` paused work, `DECISION`
unresolved product intent, and `RETIRED` a bounded tombstone that names its retirement date, reason, current
owner, and a `git show` recovery command.

- **ACTIVE**: [Remaining work and qualification](RemainingWork_2026-11-04.md) — the general DxUi execution and qualification ledger, with a verified checkpoint, ordered tasks and deferred decisions.

- **ACTIVE**: [Performance and motion, part 2: motion, compositor layers and scale](PerformanceAndMotionPart2_2026-12-13.md) — everything that remains of the performance and motion plan of 13 November 2026 (now under Done), closed on 13 December 2026 with what was built: the close-out of items built in part (`W5.4`, `W5.5`, `W5.6`, `W5.12`, `W5.13`, `W10.1`, `W10.3`) and the `W0.10` judged scroll run, with the checks owed across them; the rest of compositor layers (`W5.9`) with independent scrolling, compositor animations and the layer cap (`W5.10`, `W5.11`, `W9.8`); and the items not started (`W5.14`, `W5.15`, the conditional `W10.4`) with the `TabControl` tab drag picture. Item numbers are kept from the first plan.

- **ACTIVE**: [Motion polish: what transitions.dev shows and DxUi lacks](MotionPolish_2026-12-24.md) — planned on 24 December 2026, nothing started; waits for pull request 418 and the two highlight and row glide simplifications. A "Reduced motion" setting in every application that leaves only short fades, a speed for each direction, keys that land at once, opening motion for the `ComboBox` list and menus, quicker tooltips, content swaps, validation, rows and tags that appear, and six decisions for the developer.

- **HOLD** [RichText proofing and Markdown decoration infrastructure](RichTextProofingSupport_2026-11-24.md) — DX-SPELL-1–7 await the coordinated API. DX-SPELL-8 shipped the connected wave separately. Retain the remaining theme and DPI checks.

- **ACTIVE** [Native diagram routing and rich editing improvements](NativeDiagramRoutingAndRichEditing_2026-12-05.md) — SDK 0.1.2540 delivered grouped routing, Timeline and logical table selection. Track coordinated joins, rapid editing, math metrics, table commands and accessibility.

The [API 5 failure-policy execution record](../Done/FailurePolicy_2026-11-02.md#ordered-implementation-and-acceptance) closes library implementation and x64 qualification; the current plan retains formal performance-policy qualification, broader admission and product adoption separately. The owner's 7 November delivery scope requires x64 runtime tests and all three ARM64 compilation profiles, with ARM64 runtime explicitly set aside.

[Completed and superseded records](../Done/README.md#earlier-completed-records) retain decisions, evidence, failures and detailed appendices.
[The consolidation ledger](../Done/WipConsolidation_2026-11-04.md#pending-item-coverage) accounts for every original unchecked direct-plan item.
Add new in-scope work to the current plan instead of creating another overlapping queue.
