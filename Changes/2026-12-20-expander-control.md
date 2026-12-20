- New control `Expander` (W5.15): a section header that reveals and hides one content child with motion.
  - The Expander is the header: a 40-DIP row with the title, an optional leading icon, an optional trailing summary and
    the disclosure chevron, drawn with the subtle Button rules. `SetContent<T>` gives it one content child;
    `SetExpanded`, `IsExpanded`, `RequestExpanded`, `SetOnExpandedChanged` and the caller-acknowledged mode
    (`SetCallerAcknowledged`) follow the disclosure Button's contract. It is in the control catalog and the factory.
  - A toggle commits the layout once: the state, the measured height (`GetLayoutHeight`), the hit test, the Tab
    order and the UI Automation tree change at once; one reveal on `spring.spatial` clips and fades the content and
    turns the chevron, and the siblings below glide when their panel's layout transition is on. Collapsed content is
    hidden once the collapse lands and costs no tick, paint or UI Automation node. Reduced motion lands at once.
  - Out of the logical tree, a collapsed content still follows its Expander: it joins and leaves hosts with it and hears
    flow direction, density, DPI and hiding changes; a collapse paints it, clipped and fading, until it lands.
  - Click, Enter and Space toggle; focus inside a collapsing content moves to the header. UI Automation exposes a Group
    named from the title with ExpandCollapse only.
  - Two rows of the control motion catalog cover it ("Expander reveal", "Expander hover"); the embedded tests run alone
    with `DxUi.EmbeddedTests.exe --test-expander <name|all>`.
