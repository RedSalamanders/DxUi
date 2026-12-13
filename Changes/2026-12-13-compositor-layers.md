- Add compositor layers to native hosts in composition presentation mode, library-internal (plan item W5.9, first
  slice): a subtree can be held in a DirectComposition surface of its own above the main surface. Only a diagnostics
  test seam promotes a subtree; no control uses the mechanism and there is no public API, so nothing an application
  can notice changes. An embedded host or a host in `HwndSwapChain` mode never creates the layers' state, and without
  it a panel's paint pays one null test. Promotion by the controls, compositor motion and its use by animations are
  planned work (`Rendering_Win32Host.md`, "Compositor layers").
