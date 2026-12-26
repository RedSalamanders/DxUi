- A `Grid` or `Tree` with asynchronous rows sends its empty row request (count 0) only when it is hidden (W10.3):
  removed from its host, moved to another host or torn down with its host, it calls nothing on its model, which the
  application may already have destroyed, forgets its request and asks again when it is painted in a host.
  - The placeholders' pulse step repaints are declared as changing nothing for a screen reader, so a pulse step no
    longer makes the next UI Automation publication a whole build.
