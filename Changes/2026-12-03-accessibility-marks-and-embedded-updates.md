- Fix three accessibility publication defects found in the PR 374 review. A window whose marks went dormant while nobody
  listened now wakes them at its first provider request, so a later change publishes even when that request could not.
  A geometry mark that meets a full array of other marks no longer counts a collapse that freed no slot, and a collapse onto
  an ancestor that already has a mark merges into that mark. `EmbeddedHost::UpdateAccessibility` holds its own reference
  while it publishes, so a model callback that disconnects the view cannot free the target the update still reads. An update
  whose build a callback superseded or disconnected now returns `S_FALSE` and writes nothing: the published snapshot keeps
  its placement, the preparation stays unrecorded, and no event is raised. When the first update fails or is superseded,
  `AttachAccessibility` disconnects only the attachment it registered, so an attachment a callback made in the meantime
  survives. A nested update during the same target's snapshot build returns `S_FALSE` and the outer update owns the publication.
  Coverage includes `TestAccessibilityIncrementalFailedFirstRequestWakesDormantMarks`,
  `TestAccessibilityIncrementalNameMarksDoNotCountACollapse` (Accessibility suite) and the embedded
  `TestEmbeddedUpdateDisconnectedByAModelCallback`, `TestEmbeddedUpdateSupersededByARootReplacement`,
  `TestEmbeddedUpdateReattachedByAModelCallback`, `TestEmbeddedAttachReplacedByAModelCallback` and
  `TestEmbeddedUpdateRefusesSameTargetPublicationDuringAModelCallback`.
