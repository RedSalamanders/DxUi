# Active work

Files in this directory are non-normative execution or decision records; current requirements stay in the owning
domain spec under `Specs/<Domain>/`. This index is routing only. Every direct plan in this directory is listed
exactly once, as a bullet that opens with its bold status and a colon (`- **ACTIVE**:`), links its title to its
file, and ends with an em dash and its purpose. `ACTIVE` is executable work, `HOLD` paused work, `DECISION`
unresolved product intent, and `RETIRED` a bounded tombstone that names its retirement date, reason, current
owner, and a `git show` recovery command.

- **ACTIVE**: [Suites owed on the merged code of part 2](FocusSuitesAfterPart2_2026-12-25.md) — a proof to take, at a time the developer names: performance and motion part 2 was merged with its nineteen suites that take no focus proven on its final code, and with `Menu`, `NativeTextInput`, the menu resource fixtures and `Gallery` proven on an older code only (the developer's decision of 25 December 2026: "test will be later"); the plan holds the commands, what each run must show, what changed since their last run and what to do when one fails.

- **ACTIVE**: [Audit simplifications](AuditSimplifications_2026-12-22.md) — HIGH PRIORITY, the next plan to run once performance and motion part 2 is merged: the seven refactorings that the two red-team audits of 21 December 2026 proposed beside their findings (one set of keyed motion slots, one rows glide for the `Grid` and the `Tree`, one motion box in the public header, the Windows includes of the public headers, and three on the rich text page flow), none started.

- **ACTIVE**: [Older faults found while reviewing part 2](OlderFaultsFollowUp_2026-12-23.md) — to run once performance and motion part 2 is merged, after the audit simplifications: the faults that the reviews of the part 2 branch found and that `main` has too (a hover lost after a click on a window, built and held on its own branch; host changes inside a callback; two decisions on the right button and on a host destroyed in its own dispatch; a `TabControl` destroyed inside its own page's paint; ten more that the part 2 plan still listed as open, among them a whole repaint at every focus move)

- **ACTIVE**: [Scroll rectangle](ScrollRectangle_2026-12-24.md) — medium priority, to run once performance and motion part 2 is merged, after the audit simplifications and the older faults: on the developer's decision of 24 December 2026 ("Build it later"), a scrolled opaque viewport moves the pixels it already painted and repaints only the band that the scroll exposes, in a native window (`Present1`'s scroll rectangle) and in an embedded view, ported from the prototype that part 2's `W0.10` measured. Nothing is started.

- **ACTIVE**: [Tests and small work deferred from part 2](MotionTestGapsFollowUp_2026-12-23.md) — low priority, to run once performance and motion part 2 is merged, after the audit simplifications and the older faults: the test gaps of the part 2 plan that no user of an application meets (tests never shown able to fail, cases no test reaches, the same test on a native window or a hardware adapter, allocation counts) and four small pieces of work that plan never planned, moved here on the developer's decision of 23 December 2026 ("user visible only but ensure you are keeping the remaining in another spec for later").

- **ACTIVE**: [Remaining work and qualification](RemainingWork_2026-11-04.md) — the general DxUi execution and qualification ledger, with a verified checkpoint, ordered tasks and deferred decisions.

- **ACTIVE**: [Performance and motion, part 2: motion and scale](PerformanceAndMotionPart2_2026-12-13.md) — what remains of the performance and motion plan of 13 November 2026 (now under Done), closed on 13 December 2026 with what was built, apart from the compositor: the close-out of items built in part (`W5.4`, `W5.5`, `W5.6`, `W5.12`, `W5.13`, `W10.1`, `W10.3`) and the `W0.10` judged scroll run, with the checks owed across them; and the items not started (`W5.14`, `W5.15`; the conditional `W10.4` was closed unbuilt on 23 December 2026) with the `TabControl` tab drag picture. Item numbers are kept from the first plan. Since the final proof of 24 December 2026 every row is ticked but the close in the branch's pull request; what the items leave open is in the plan's Implementation record and in the plans of deferred tests and older faults.

- **HOLD**: [Performance and motion, compositor: layers, independent scrolling and animations](PerformanceAndMotionCompositor_2026-12-22.md) — the compositor section moved out of part 2 on 22 December 2026 on the developer's decision: the rest of compositor layers (`W5.9`), the layer cap (`W9.8`), independent scrolling (`W5.10`) and compositor animations (`W5.11`), with two points of part 2 that need them. It waits for part 2 to close.

- **ACTIVE**: [Red-team audit remediation](RedTeamAuditRemediation_2026-12-21.md) — two audits of 21 December 2026, of `main` and of the performance and motion part 2 branch, merged: each finding is verified against the code, then corrected with its test on the part 2 branch, before that plan goes on.

- **ACTIVE**: [Motion polish: what transitions.dev shows and DxUi lacks](MotionPolish_2026-12-24.md) — planned on 24 December 2026, nothing started; waits for pull request 418 and the two highlight and row glide simplifications. A "Reduced motion" setting in every application that leaves only short fades, a speed for each direction, keys that land at once, opening motion for the `ComboBox` list and menus, quicker tooltips, content swaps, validation, rows and tags that appear, and six decisions for the developer.

- **HOLD** [RichText proofing and Markdown decoration infrastructure](RichTextProofingSupport_2026-11-24.md) — DX-SPELL-1–7 await the coordinated API. DX-SPELL-8 shipped the connected wave separately. Retain the remaining theme and DPI checks.

- **ACTIVE** [Native diagram routing and rich editing improvements](NativeDiagramRoutingAndRichEditing_2026-12-05.md) — SDK 0.1.2540 delivered grouped routing, Timeline and logical table selection. Track coordinated joins, rapid editing, math metrics, table commands and accessibility.

The [API 5 failure-policy execution record](../Done/FailurePolicy_2026-11-02.md#ordered-implementation-and-acceptance) closes library implementation and x64 qualification; the current plan retains formal performance-policy qualification, broader admission and product adoption separately. The owner's 7 November delivery scope requires x64 runtime tests and all three ARM64 compilation profiles, with ARM64 runtime explicitly set aside.

[Completed and superseded records](../Done/README.md#earlier-completed-records) retain decisions, evidence, failures and detailed appendices.
[The consolidation ledger](../Done/WipConsolidation_2026-11-04.md#pending-item-coverage) accounts for every original unchecked direct-plan item.
Add new in-scope work to the current plan instead of creating another overlapping queue.
