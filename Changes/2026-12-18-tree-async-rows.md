- Added asynchronous `Tree` rows (W10.3, API 6, `DXUI_HAS_ASYNC_TREE_ROWS`): a model that also derives from
  `ITreeRowAvailability` reports visible rows Ready, Pending or Failed, and is answered through
  `Tree::NotifyRowStatesChanged` with the generation of `GetRowRequestGeneration`.
  - A row that is not ready keeps its identity and structure; its text, icon, badge and tooltip are ignored. It draws
    the Grid's placeholder after the same 150 ms grace and pulses with it through the shared
    `PlaceholderPulseOpacity`; hovering it shows no tooltip and type-ahead skips it unread.
  - UI Automation names it, and gives its `ItemStatus`, by `Tree::SetPendingStateText` ("Loading") or
    `SetFailedStateText` ("Unavailable"); only the focused row of a focused tree announces its changes of state, by its
    Name change alone, as the Grid's.
  - A node whose children are pending shows a pending child row the model publishes itself; the Tree keeps focus,
    selection and the rows in view by id when the model replaces it. A Tree whose model is not an availability
    allocates nothing and makes no extra call. Covered by the Tree and Accessibility suites; the fast-scroll held want
    of the Grid is not mirrored.
  - Every accepted arrival marks the Tree's name, since its UI Automation record holds every visible row of the model:
    a row that changes state out of view is published with its new state, without a repaint and without a whole build.
  - A notice whose range holds the hovered row begins its tooltip's hide, so a tooltip no longer outlives the row's
    content.
