- Text assigned during a preparation pass into a branch the pass has already left is now laid out. Below a root that is
  no intrinsic owner (a plain `Panel` whose rows the application places), an application control's content preparation that
  set the text of a `Label` in an earlier row left that `Label` at its old size: the pass ended prepared, the view asked for
  nothing more, and the `Label` stayed 30.8 DIP wide against 232.8 (or 34.6 high against 17.3) until something else laid its
  row out. This happened with layout scopes off as well, and before they existed. A measure invalidation raised during
  a pass is now never lost: when the walk ends, a visible intrinsic owner still pending takes the host another turn (an embedded
  view asks for another preparation, a window host for another frame), with layout scopes on and off alike. A branch the walk
  reaches later is laid out in the same pass and a hidden one needs no layout, so neither adds a turn: an earlier branch takes
  2 turns, a later one and a hidden one 1, in both passes, as below a `FlexPanel` root already. A callback that assigns again
  on every turn keeps asking for turns under any root, as it did below a `FlexPanel` root. The rule replaces the count of
  deferred assignments that layout scopes kept for this purpose, which added a turn to the later and hidden cases.
  Tests: `TestInvalidationDuringAPassIntoALeftBranchIsLaidOut` (embedded and window host, scopes on and off, one `Label` and
  80 around the assigning row) and `TestCallbackAssigningOnEveryTurnEndsAtTheTurnLimit`.
