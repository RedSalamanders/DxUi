# ScrollPanel

Clipping container with an internal scrollbar.

- **Consumer supplies**: a content tree, the content extent, and optionally `SetOnScrollChanged`. Pointer coordinates are translated into content space.
- **Scrollbar**: thickness 12, minimum thumb 20, inset 2, thumb radius 4; `scrollbarTrack`, `scrollbarThumb`, `scrollbarThumbHot`; the colours change at once.
- **Motion**: a wheel notch glides on `spring.spatial`; a touchpad's fraction of a notch moves at once; a touch or pen drag pans after 8 DIP, flings at the release and shows a rubber band past an end that springs back. Reduced motion keeps every scroll immediate ([scrolling feel](../../../UI/UI_InputAndAccessibility.md#scrolling-feel)). No edge fade.

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
