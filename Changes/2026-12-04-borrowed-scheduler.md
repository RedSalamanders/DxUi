- Add the borrowed work scheduler (W10.2, `DXUI_HAS_WORK_SCHEDULER`): an application lends `DxUi::IWorkScheduler` to a
  host with `ControlHost::SetWorkScheduler`, exactly as it lends the device. A `RichTextEditor` then runs the first slice
  of each request (its parse's and build's `Begin` and one cooperative budget) on the owner thread as before, also when the
  request begins while an earlier one is away, and hands only what that slice leaves of its Markdown parse and semantic
  build to `DxUi::WorkItem`s: a one-character edit submits nothing, a larger request takes one round trip for its parse
  and one for its build. Results are published at the next preparation on the owner thread, only for the current request;
  an edit withdraws, takes back or cancels an outstanding item. Content preparation still creates no thread, timer or wait
  of its own. Waiting holds the whole host's frame: while an item is away the host presents no new frame (a window host
  does not paint, an embedded view's `Prepare` returns `S_FALSE`) for as long as the scheduler takes, while the last frame
  stays, text and keyboard input stay open and edits are accepted; an item never completed holds the frame until the
  scheduler is replaced or removed, or an edit withdraws it with a request that fits its owner slice. The view requests no turn while it waits; the completion asks for one as that host's
  cooperative continuation does (an embedded view's `requestPreparation`; a window host's continuation frame, with its
  whole repaint and undeclared UI Automation invalidation). An embedded view also cancels a gesture captured over the
  waiting editor. `PrepareInteraction` no longer closes text input for pending or waiting content, with or without a
  scheduler, which restores the behaviour from before pull request 388. `SetWorkScheduler` is refused off the owner thread
  once the host has one, may be called inside `Submit`, and resumes the Source view too. Disclosure states are dropped
  when a running item's parser is replaced by a fresh one and no adoption succeeds on it (at a preparation start, or a
  refused adoption of a read-only snapshot's syntax). The parser, builder and the application objects they
  share are released on the owner thread, never on the scheduler's. DirectWrite text layout, painting and UI Automation
  stay on the owner thread, and image decoding stays the application's. New counters `rich.scheduledWorkItems`,
  `rich.imageDecodes`, `rich.markdownAdvances` and `rich.semanticAdvances`. `DxUi.EmbeddedTests.exe
  --test-borrowed-scheduler` gates FX8 (at most one owner parse step and build step per request, 0 pixel differences
  against cooperative preparation, no extra repaints or invalidations, no thread or pool work from the library), a truly
  concurrent item, stale and cancelled results, edits in the middle of a request, teardown with items outstanding,
  misbehaving, replaced and re-entrant schedulers, an editor moved between hosts, heading demotion and every completion
  order. `ControlHost` gains two private data members.
