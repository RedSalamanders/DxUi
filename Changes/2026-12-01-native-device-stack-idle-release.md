- An embedded application no longer holds the native device stack of its popups for as long as an `EmbeddedHost` is
  attached: the stack DxUi keeps for the thread's native menus (performance and motion plan W2.4) is released 30 seconds
  after the last native popup or window host of the thread closed. Measured in DxUi (x64 Release, NVIDIA GeForce RTX 5080),
  the kept stack held about 40 to 43 MiB of private bytes, 8.7 MiB of dedicated and 1.6 to 1.8 MiB of non-local video
  memory with no popup shown; the idle release gives it back (40.1 to 40.9 MiB of private bytes, 8.7 and 1.6 MiB of video
  memory returned in three runs). The idle time is an internal constant, not a setting, and no
  API changes. The deadline is one one-shot timer of the thread's native wake source, armed when the last native attachment
  goes while the stack stays kept and cancelled by the next native attachment, `ReleaseRetainedNativeDeviceStack()`, the
  retained-resource drop, the last `EmbeddedHost`'s detach or destruction and thread exit; it is never periodic and arms
  nothing when no stack is kept. Menus closer together than the idle time still create no device (G10); the first menu
  after an idle release creates the stack again (about 101 ms to its first frame on that hardware, window creation
  included, against 5 to 6 ms on a kept stack).
  A thread that dispatches no messages keeps the stack as before. A kept stack whose device was removed is released at the
  deadline at the latest (nothing listens for a device loss while it is idle; earlier wording said "on device loss").
  Tests: `Controls.Tests.SharedDeviceStack.cpp` (WindowHost suite): release after the idle time with 0 D3D11 devices
  alive, 0 devices across eleven sessions closer than the idle time, exactly one after it with the same first frame, no
  release while a native window host is attached or when a popup attaches at the deadline, no callback after any
  cancellation (ASan Debug), one arming per idle period and 0 wakes after it, and the memory returned on hardware.
