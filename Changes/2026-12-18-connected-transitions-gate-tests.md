- Connected page transitions: a new embedded test (TestRemoveLandsInOneFrameWithNoTickAfter) proves that with reduced
  motion "remove" a PageHost page change lands in its first frame with no flight and no animation tick requested
  afterwards. The other open W5.6 gate clauses (retarget, source destroyed in mid-flight, frozen capture) were already
  proven by existing tests and a part 1 gallery capture; the "reduce" clause stays open until W5.14.
