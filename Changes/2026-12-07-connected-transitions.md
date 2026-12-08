- Draw `PageHost` page transitions from the pages' content instead of an accent rectangle (plan item W5.6): the outgoing
  page fades out from one snapshot taken at the transition's first frame, the incoming page fades and slides in live, and
  the control named by `SetPage`'s connected key flies from its old rectangle to its new one on `spring.spatial`, its old
  picture cross-fading into its new live paint, so it is never shown twice. It flies only when both ends are drawn whole
  and opaque in their pages (not cut by a scrolled viewport or a clip, not under a faded panel, not under a later
  overlapping control); otherwise the page transition runs without it. No layer resource is created in any transition
  frame (FX11's page slide at 30, 60, 144 and 240 Hz) and the transition allocates nothing after its first. A later
  panel's visible children count as later controls (a floating button in a group panel left at empty bounds stops the
  flight), and an element that reaches into the corner band of a rounded clip above it does not fly. A transition
  frame repaints the `PageHost`'s bounds only, no longer the whole view, and only its landing frame repaints the whole
  view. A `Tree` reuses its row record from paint to paint (a model that assigns into its
  strings lets a repaint allocate nothing); before each `GetVisibleItem` call every field of the record is back at its
  declared default (strings empty, no parent), so a model may set only the fields it uses and rely on the others being
  defaults, never on values of an earlier row or another tree; and the frame schedule's list of due controls now grows together with its list of requests, so a wake allocates only when a
  tick inside it adds a request beyond the most the schedule has held at once (bounded and amortised). The first frame equals
  the live paint on WARP within 1 level on antialiased edges only. Text in a transition stays grayscale in a ClearType
  window, as it was before (Direct2D draws text inside a layer grayscale). Snapshots take at most 16 MiB per `PageHost`
  (until the W9.8 cap; up to twice that during the one paint that makes a retarget's composite, which is drawn from the
  interrupted transition's snapshots): a larger page (a 4K page is 31.6 MiB) is painted live for its transition instead, and the bytes
  held are reported in the new `EmbeddedStatistics::pageSnapshotBytes`. Nothing of a transition, its device context
  included, is kept once it has ended. A `SetPage` during a transition continues from
  what is shown, with the interrupted page's position and velocity (an element in flight then travels and fades with
  that picture instead of flying on); on a view larger than the budget allows, the fading
  content is then shown at a reduced resolution. A size, DPI, flow direction or device change during a transition lands it at once
  on the incoming page, also between a retarget and its next paint, and hiding the `PageHost` lands it and releases its
  snapshots. A connected transition now lasts until its flight lands (about 620 ms instead of 250 ms), and the pages
  receive input again only then; until then a pointer inside the `PageHost` reaches nothing, neither the pages nor what
  lies beneath it. At `SetPage` the outgoing page's input ends: a capture or touch or pen contact held inside it is
  cancelled, a focus inside it is cleared (again, once, when a focus-lost handler puts it back), its scrollers' pans,
  flings and wheel springs stop where they are drawn, and a tooltip of one of its controls ends at the next frame, so no
  key, move, release or wheel turn reaches it while its picture leaves. The library sets no new focus: the application
  sets it into the incoming page, and a focused source shows no focus ring from the first transition frame on. Its hover,
  and a list, menu or popup not tied to the focus, stay until the next message or landing.
