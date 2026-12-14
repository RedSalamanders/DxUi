- Fix the cursor over controls inside a `ScrollPanel`: a `TextField` there showed the arrow instead of the text cursor,
  and a `Splitter` divider or a `Grid` column edge there showed no resize cursor. `ScrollPanel::ResolveCursorKind` now
  answers what the child its pointer events go to answers (the captured child, an overlay child, or the child under the
  pointer), at that child's own position, so nested panels and transformed children work too; its own scrollbar and
  empty content keep the default cursor (`TestNativeCursorInsideScrollPanel`).
