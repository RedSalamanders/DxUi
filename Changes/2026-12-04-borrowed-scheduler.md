- Add the borrowed work scheduler (W10.2, `DXUI_HAS_WORK_SCHEDULER`): an application lends `DxUi::IWorkScheduler` to a
  host with `ControlHost::SetWorkScheduler`, exactly as it lends the device. A `RichTextEditor` then runs the first slice
  of each request (its parse's and build's `Begin` and one cooperative budget) on the owner thread as before, and hands
  only what that slice leaves of its Markdown parse and semantic build to `DxUi::WorkItem`s: a one-character edit submits
  nothing, a larger request takes one round trip for its parse and one for its build. Results are published at the next
  preparation on the owner thread, only for the current request; an edit withdraws, takes back or cancels an outstanding
  item. Content preparation still creates no thread, timer or wait of its own, and without a scheduler nothing changes.
  While an item is away the view withholds the editor's new content, keeps text input open (also across
  `PrepareInteraction`, which no longer closes it for pending content either), cancels a gesture captured over it, and
  requests no turn; the completion asks for one as a cooperative continuation does. `SetWorkScheduler` is refused off
  the owner thread, may be called inside `Submit`, and resumes the Source view too. Disclosure states are dropped when
  a parse starts a new node identity numbering. DirectWrite text layout, painting and UI Automation stay on the owner
  thread, and image decoding stays the application's. New counters `rich.scheduledWorkItems`, `rich.imageDecodes`,
  `rich.markdownAdvances` and `rich.semanticAdvances`. `DxUi.EmbeddedTests.exe --test-borrowed-scheduler` gates FX8 (at
  most one owner parse step and build step per request, 0 pixel differences against cooperative preparation, no extra
  repaints or invalidations, no thread or pool work from the library), a truly concurrent item, stale and cancelled
  results, teardown with items outstanding, misbehaving and re-entrant schedulers and every completion order.
  `ControlHost` gains two private data members.
