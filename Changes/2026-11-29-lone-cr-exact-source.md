- Fixed a fatal contract failure when a rendered Markdown document uses lone CR line ends and a block shown as its exact
  source ends with one: a `$$` math fence that is unclosed or not supported (shown as source), any block opened for source
  editing (fenced or indented code, an HTML block, front matter), or a Mermaid diagram that falls back to its source. Opening
  such a document, or the edit that produced such a block, ended the process through the host's fatal diagnostic path. The
  semantic builder ended the block's line with a generated LF after the block's own CR; the two formed one CR LF pair split
  between two display spans, which the semantic map refuses, and the builder treats a refused map as a contract failure. The
  block's own CR now ends its line, as an LF or CR LF document's own line end already does, so the three line-ending forms of a
  document show the same lines with the same spans (W7.1, found by the semantic projection fuzz). The same code is on `main`
  (`0cf18dfb3`, read, not built); `maintenance/api4` has the same separator rule and a map that refuses the split pair (read,
  not built) for its source-editing and diagram-fallback blocks. No DxUi release contains it: the changelog has no released
  section.