- Correct retained accessibility snapshot byte counts on ARM64. The counter uses the alignment overhead charged by
  the target's standard allocator. The embedded Release regression compares the counter with the bytes released.
