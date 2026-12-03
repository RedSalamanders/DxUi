- An empty task item followed by a block that interrupts its paragraph (`- [ ] ` then an indented table, a fence, a heading,
  a quote, an HTML block, a rule or a nested list) no longer ends the application with a fatal contract failure when its
  semantic document is built (W7.1). The item's marker was claimed twice, by the task object and by the marker paragraph's
  literal text; that text now starts after the marker, as its inlines do. Released code has the defect: `origin/main` ends
  the process on 360 of 600 documents of the class, `maintenance/api4` on 264. A fresh build also published a map the public
  admission refuses when a CR ended one block's display and an LF started the next (display math, two lone CR line ends and
  an HTML block), fatal with a footnote in the document; the display now shows a run of CRs that ends a block, or that
  another span's LF follows, as transformed LFs. Tests: 1,500 empty-task-item documents and 3,780 seam documents publish,
  pass the public admission and equal a fresh build after an edit; the projection oracle checks every publication with the
  public whole-map admission.
