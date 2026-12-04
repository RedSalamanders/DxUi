- Fixed UI Automation geometry coalescing on a window host whose animation runs on the dispatcher's periodic timer (performance
  and motion plan items W8.2 and W3.6, [contract](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/UI/UI_InputAndAccessibility.md)): between two periodic ticks the host's
  clock reads the earlier tick's time, so a deferral made between them was dated too early, and a tick 32 ms or more after the
  previous one (a missed timer period, a hitch) counted the layout as settled and published although the field still moved every
  few milliseconds. A second-long move then published 13 to 17 times where the rule allows 12. A deferral that reads a clock still at
  the host's last wake or the dispatcher's last periodic tick is now dated at the host's next wake with a later clock, so the
  settle counts from no earlier than the deferral; such a settle can come up to one wake interval later than 32 ms after the
  deferral, never later than the 100 ms interval's wake. Scroll publications and every publication that is not geometry-only are
  unchanged. `TestAccessibilityIncrementalPacedAnimationCoalescesGeometry` now judges the still, unpaced and paced hosts on the
  test's clock (each publication 100 ms after the previous one or after 32 ms without a move) and only prints its wall-time runs.
  A publication a client's request forces (a root provider request, a query on the owner thread, a query from another thread that asked the owner to publish) is never coalesced and
  is now counted in the new `accessibility.queryPublications`; the test counts those publications apart and does not judge them,
  since a UI Automation client running on the machine can ask the test's window for its provider at any time. Such a
  publication that carried a geometry change now also counts as the host's last geometry publication, so the 100 ms interval
  runs from it and it spends the deferral it published; before, the next move after a client's request could publish less than
  100 ms after it.
