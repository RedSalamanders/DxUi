# TabControl

Tabbed pages with optional close and reorder.

- **Consumer supplies**: populated pages via `AddTab`; selection, close-request, closed and reorder callbacks as needed.
- **Metrics**: strip 32, header padding 12, gap 4, minimum tab width 72, close button 16, overflow button 24, tab radius `radius-tab` (5). Hover `headerHovered`.
- **Motion**: the selected tab's chrome moves between tabs on `spring.spatial` (a press on a tab of an unfocused tab control starts from the tab it showed), and the focus ring fades on `spring.micro`. A second selection retargets the motion in flight. Reduced motion lands both at once and asks for no tick. In High Contrast the focus ring draws at once, with no fade. A selection set before the first paint through the library's paint walk, or while the tab control is disabled, lands at once.
- **Accessibility**: a Tab element whose children are its tabs, TabItem elements named by their titles; the selected tab
  is its selection, which UI Automation's Select changes as a click does, and each tab reports its place among the
  visible tabs.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
