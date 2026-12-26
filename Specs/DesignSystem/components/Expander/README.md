# Expander

Section header that reveals and hides one content child.

The Expander is the header: a 40-DIP row with the title, an optional leading icon, an optional trailing summary in
`subduedText` (the header's text colour in High Contrast) and the disclosure chevron at the trailing end. It draws with
the subtle Button rules (hover, press and focus ring; High Contrast system colours). The summary takes its measured
width, the title the rest; both end in an ellipsis when cut. A header given less room than its parts draws nothing
outside its bounds. The content sits below the header, the Expander's width.

- **Consumer supplies**: the title, the content (`SetContent<T>`), its height (`SetContentHeight`, or measured), and
  `SetOnExpandedChanged(bool)`. In a StackPanel the application gives the stack `GetLayoutHeight()` from that callback
  and lays it out again; with the panel's layout transition on, the siblings below glide. With
  `SetCallerAcknowledged(true)` the application decides each toggle and calls `SetExpanded`.
- **Motion**: one reveal on `spring.spatial` clips the content to the height it shows, fades it by the same progress
  and turns the chevron 90 degrees; the state, the layout and the accessibility tree change at the toggle, so no layout
  runs during the motion. An expand always moves; a collapse moves only in a StackPanel, FlexPanel or FormPanel whose
  layout transition is on (the direct parent), and lands at the toggle elsewhere, where the siblings below move up at
  once. A reversal continues from what is shown. Hover and the focus ring move on `spring.micro`.
  Under the `Remove` form of reduced motion every change lands at once and asks for no tick; under `Reduce` the hover and the focus ring still fade and the reveal lands. In High Contrast the reveal still moves and the focus
  ring draws at once.
- **Collapsed**: the content is hidden once the collapse lands; it is not painted, ticked, hit or focused and has no
  UI Automation element. Focus inside a content that collapses moves to the header; when the application made the header
  not focusable, the focus leaves the content at the toggle.
- **Metrics**: header 40, padding 12, chevron box 16, icon box 16 (both at most the header's height), gap 8, summary at
  most 40 % of the room between the icon and the chevron, header corner as the Button's.
- **Accessibility**: a Group named from the title, with ExpandCollapse only. Enter and Space toggle at the key press,
  as a Toggle; a key pressed with Alt is left to the system.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib
with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
