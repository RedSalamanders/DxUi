- Began block-shared Markdown syntax and semantic documents (performance and motion plan item W7.1, part 2, API revision 6 as
  widened by the developer on 26 November 2026). The incremental parser now pairs the old nodes of its reparse window with the new
  ones by their index gaps and source start instead of an identity map: on `FX8` a one-character insert inserts no node into an
  identity map (2 before), and identities are assigned as before. Validated by the W7.2 parse-reuse oracle and the `FX8` parse gates
  (`TestFx8ParserInsertKinds`, `TestFx8ParseWorkPerInsert`) and the semantic capacity test. Before the public types change, the
  equality oracles (the parse-reuse AST oracle, the semantic projection oracle and their seeded fuzz) compare revision-5 shapes that a
  test-only helper copies out of the public accessors, so the judgement of equality with a fresh build stays the same code while the
  types and the storage behind them change; the fuzz also checks that a held publication and its parse read the same after the next
  edit, and a new embedded test reads held publications from two other threads while the owner thread edits. Remaining in this item:
  the block-shared storage behind both types.
  - API revision 6 source break (W7.1): a `MarkdownSyntax` publication's source and records are read on demand. `Source()` returns a
    `TextSequence` (units, searches and `Slice(first, last, buffer)`, no contiguous view); `Blocks`, `Nodes`, `EmptyLines`, `Lexemes`,
    `Inlines`, `Diagnostics`, `Footnotes` and `FootnoteReferences` return `RecordSequence` values whose records carry revision 5's
    absolute offsets and indices and are returned by value (a pointer kept into the parse, such as the address of a range-for element, is valid only for that iteration); inline values, destinations and titles and footnote labels are
    `std::wstring_view` borrowed from the parse, and nested arrays are sequences; `FootnoteReferenceFor` returns an optional; the
    one-argument `Slice` is replaced by `SliceInBlock(range)` (a range inside one top-level block, a fatal contract failure across
    blocks) and `Slice(range, buffer)` (any range), and `TrySlice` takes a buffer. An out-of-range record or source read is a fatal
    contract failure in every configuration. `SourceSnapshot::MatchesText` gains an overload for a `TextSequence`, and
    `DXUI_HAS_BLOCK_SHARED_SEMANTICS` marks the new headers. The storage is still flat, so nothing an editor user sees changes; the
    revision-5 equality oracles compare every published value unchanged. See the upgrade guide, "Markdown syntax records read on
    demand".
  - API revision 6 source break (W7.1): a `SemanticDocument` publication's records, display text and spans are read on demand.
    `Elements`, `Paragraphs`, `Headings`, `Navigation`, `Diagnostics`, `Runs` and `SourceRuns` return `RecordSequence` values whose
    records keep revision 5's absolute offsets and indices and are returned by value; `SemanticElement` and `SemanticHeading` are
    aggregates whose `name`, `destination`, `title` and `slug` are `std::wstring_view` borrowed from the publication. `Map()` returns
    a new `SemanticDisplayMap`: the coordinate queries of `SourceDisplayMap` with the same signatures, `SourceLength`,
    `DisplayLength`, `Display()` as a `TextSequence`, `DisplayUnitAt`, `DisplayText(range, buffer)` and `TryDisplayText`, and
    `Spans()` as a sequence; it has no `Source()` (use `Syntax()->Source()`). The standalone `SourceDisplayMap` and the editor's
    element-index calls are unchanged. An out-of-range record, display unit or display range is a fatal contract failure in every
    configuration. The library's export kept pointers to loop elements in five lists; they now keep indices. The storage is still
    flat, so nothing an editor user sees changes and the revision-5 equality oracles compare every published value unchanged. See
    the upgrade guide, "Semantic document records and display map read on demand".
  - A `SemanticDocument` publication now stores one immutable block of records, display text and spans per top-level syntax
    block behind a two-level index, and shares every unchanged block (and every unchanged leaf of the index) with the publication
    it was built from: an edit builds the edited block and copies no element and no display unit (W7.1). Every value a reader
    gets is unchanged; the revision-5 equality oracles compare every published value with a fresh build, and new tests prove
    that unedited blocks are the previous publication's own and that a held publication keeps its values. The rendered view's
    Backspace, Delete and their word forms read a window of the display text around the caret instead of the whole text.
  - Block-shared Markdown parse storage (W7.1): a parse stores its source and records per top-level block, and the parse after
    an edit reparses only a window of blocks (from the edited block back to one the parser began with nothing open, and on until
    it again has nothing open where an old block began so) and shares every other block, by pointer, with the parse before it;
    a two-level index of block leaves gives each record its absolute position on read. It replaces the incremental parser's
    copy of unchanged blocks: on `FX8` a one-character insert copies no node and only the window's source units, and writes a
    few KiB beyond the blocks it rebuilt (the new `rich.markdownBytesCopied` counter). An edit that changes a link reference or
    footnote definition, or a footnote reference's spelling, parses the whole text again (counted as a full inline reparse).
    `RecordSequence` gains a constructor taking the reader's initial state. No value a reader gets changes.
  - Closed W7.1: a keystroke's cost no longer grows with the document, and tests now hold it to the committed bounds on `FX8`
    (a 7,936-unit and a 65,280-unit document; the receipt is `Measurements/PerformanceAndMotion_2026-11-13/W7.1`). On the
    65,280-unit document a one-character insert builds 2 semantic elements (the edited block and the document root; 1,712
    before) and writes 134 display units (53,880 before), copies no element and no display unit, copies at most 12.4 KB into the
    semantic publication and 3.6 KB beyond the Markdown blocks it parses again (24 KiB is the bound of each), and copies at most
    the enclosing block plus the next in source units (136 against the whole text before), at every one of 100 inserts in the
    prose, the code fence and next to the table, and for Enter. The bounds are committed for `FX8`: a document at the editor's
    cap made of the smallest blocks rewrites about 68 KB of index per insert, an edit inside a link reference definition or a
    footnote label parses and builds the whole document, and the first open does too.
