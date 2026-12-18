- Performance fixture `FX9` has a receipt-only variant `async` (plan `W10.3`): its `Grid` and `Tree` models are also
  row availabilities that deliver every range they are asked for 6 fixture steps (50 ms at 120 Hz) later, on the owner
  thread, and its gate (`TestFx9AsyncRowsGate`, Embedded suite; alone `--test-fx9-async-rows`) holds both lists to
  0 owner-thread waits (no content read of a row not delivered, every model call on the owner thread) and at most 1
  re-request per arrival over the whole run. Test-only: no library behaviour changes, and `FX9`'s other variants record
  the same counters as before.
