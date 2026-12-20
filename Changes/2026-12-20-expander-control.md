- New control `Expander` (W5.15): a section header that reveals and hides one content child with motion.
  - The Expander is the header: a 40-DIP row with the title, an optional leading icon, an optional trailing summary and
    the disclosure chevron, drawn with the subtle Button rules. `SetContent<T>` gives it one content child;
    `SetExpanded`, `IsExpanded`, `RequestExpanded`, `SetOnExpandedChanged` and the caller-acknowledged mode
    (`SetCallerAcknowledged`) follow the disclosure Button's contract. It is in the control catalog and the factory.
  - A toggle commits the layout once: the state, the measured height (`GetLayoutHeight`), the hit test, the Tab
    order and the UI Automation tree change at once; one reveal on `spring.spatial` clips and fades the content and
    turns the chevron, and the siblings below glide when their panel's layout transition is on. Collapsed content is
    hidden once the collapse lands and costs no tick, paint or UI Automation node. Reduced motion lands at once.
  - The summary takes its measured width, at most 40 % of the row, and the title the rest; both end in an ellipsis
    when cut. In High Contrast the summary takes the header's text colour. A header given less room than its parts
    draws nothing outside its bounds.
  - Out of the logical tree, a collapsed content still follows its Expander: it joins and leaves hosts with it and hears
    flow direction, density, DPI and hiding changes; a collapse paints it, clipped and fading, until it lands.
  - With no content height set, the content is measured at the Expander's width when it expands and when
    `GetLayoutHeight` is asked, so a StackPanel gets its height too. The content is the first child; another child
    added through the `Panel` base is owned, never hit or focused, and hidden (so never ticked or painted) when the
    Expander takes a content, joins a host or toggles.
  - An expand always moves; a collapse moves only in a StackPanel, FlexPanel or FormPanel parent whose layout transition
    is on, and lands at the toggle elsewhere, where the siblings below would cover the fading content.
  - A frame in which only the hover or the focus ring moves repaints the header alone. A toggle re-entered by
    application code ends with the reveal where the state is, and a content set while a collapse moves is never shown.
  - A left click, Enter and Space toggle, the keys at each press as a Toggle; a key pressed with Alt is left to the
    system (Alt+Space opens the window menu). Focus inside a collapsing content moves to
    the header, or leaves at once when the header is not focusable. `RequestExpanded` refuses a request through a host
    the Expander is not in, and the changed callback tells only a state the Expander has. UI Automation exposes a Group
    named from the title with ExpandCollapse only.
  - Three rows of the control motion catalog cover it ("Expander reveal", "Expander reveal with content", "Expander
    hover"); the embedded tests run alone
    with `DxUi.EmbeddedTests.exe --test-expander <name|all>`.
