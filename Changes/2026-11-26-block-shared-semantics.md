- Block-shared Markdown syntax and semantic documents (performance and motion plan item W7.1, API revision 6 as
  widened by the developer on 26 November 2026). The incremental parser now pairs the old nodes of its reparse window with the new
  ones by their index gaps and source start instead of an identity map: on `FX8` a one-character insert inserts no node into an
  identity map (2 before), and identities are assigned as before. Validated by the W7.2 parse-reuse oracle and the `FX8` parse gates
  (`TestFx8ParserInsertKinds`, `TestFx8ParseWorkPerInsert`) and the semantic capacity test. Before the public types change, the
  equality oracles (the parse-reuse AST oracle, the semantic projection oracle and their seeded fuzz) compare revision-5 shapes that a
  test-only helper copies out of the public accessors, so the judgement of equality with a fresh build stays the same code while the
  types and the storage behind them change; the fuzz also checks that a held publication and its parse read the same after the next
  edit, and a new embedded test reads held publications from two other threads while the owner thread edits.
  - API revision 6 source break (W7.1): a `MarkdownSyntax` publication's source and records are read on demand. `Source()` returns a
    `TextSequence` (units, searches and `Slice(first, last, buffer)`, no contiguous view); `Blocks`, `Nodes`, `EmptyLines`, `Lexemes`,
    `Inlines`, `Diagnostics`, `Footnotes` and `FootnoteReferences` return `RecordSequence` values whose records carry revision 5's
    absolute offsets and indices and are returned by value (a pointer kept into the parse, such as the address of a range-for element, is valid only for that iteration); inline values, destinations and titles and footnote labels are
    `std::wstring_view` borrowed from the parse, and nested arrays are sequences; `FootnoteReferenceFor` returns an optional; the
    one-argument `Slice` is replaced by `SliceInBlock(range)` (a range inside one top-level block, a fatal contract failure across
    blocks) and `Slice(range, buffer)` (any range), and `TrySlice` takes a buffer. An out-of-range record or source read is a fatal
    contract failure in every configuration. `SourceSnapshot::MatchesText` gains an overload for a `TextSequence`, and
    `DXUI_HAS_BLOCK_SHARED_SEMANTICS` marks the new headers. Nothing an editor user sees changes; the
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
    configuration. The library's export kept pointers to loop elements in five lists; they now keep indices. Nothing an editor
    user sees changes and the revision-5 equality oracles compare every published value unchanged. See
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
    few KiB beyond the blocks it rebuilt (the new `rich.markdownBytesCopied` counter). An edit that changes a link reference
    definition, a footnote label or a footnote reference's spelling parses the whole text again (counted as a full inline
    reparse); an edit of a footnote definition's body that keeps its label is a window parse.
    `RecordSequence` gains a constructor taking the reader's initial state. No value a reader gets changes.
  - Closed W7.1: a keystroke's cost grows with the top-level block that encloses it, not with the document (except the
    whole-text edits named above and the first open), and tests now hold it to the committed bounds on `FX8`
    (a 7,936-unit and a 65,280-unit document; the receipt is `Measurements/PerformanceAndMotion_2026-11-13/W7.1`). On the
    65,280-unit document a one-character insert builds 2 semantic elements (the edited block and the document root; 1,712
    before) and writes 134 display units (53,880 before), copies no element and no display unit, copies at most 12.4 KB into the
    semantic publication and 3.6 KB beyond the Markdown blocks it parses again (6.5 KB for Enter; 24 KiB is the bound of each), and copies at most
    the enclosing block plus the next in source units (at most 196 for a prose insert, against the whole text before), at every one of 100 inserts in the
    prose, the code fence and next to the table, and for Enter. The bounds are committed for `FX8`: a document at the editor's
    cap made of the smallest blocks rewrites 68 to 71 KB of index per insert (71,288 B at most, at the document's end), an
    insert in a list item of `FX8` with a list added copies 201 source units on average and 222 at most against 121 to 160, an edit inside a link reference definition or a
    footnote label parses and builds the whole document, and the first open does too.
  - The incremental parser's pairing of old and new nodes no longer grows with the square of its window (W7.1). It
    bisected the old nodes by source start only while they were in source order and read every old node of the window for
    each new node otherwise, and one ordinary construct, a link reference definition followed by text in the same
    paragraph, put them out of order: a keystroke in a definition of a document of 15,000 one-letter paragraphs read
    112,597,512 old nodes and took 6.8 s (Release), an ordinary keystroke in the last item of a list of 3,001 items 476 ms.
    Such a gap is now indexed by source start over bounded units of work and searched by bisection, which chooses exactly
    the twin the old search chose (compared on 12,656 edits, 0 differences): the same keystrokes read 90,013 and 36,025
    old nodes and take about 38 and 16 ms, as with the nodes in order. The new counter `rich.markdownPairingOldNodesRead`
    counts the pairing's reads, and `rich.identityMapNodes` now counts the entries of that index (0 on every `FX8`
    insert). The counters `rich.markdownNodesCopied` and `rich.markdownInlineLeavesCopied`, which nothing wrote, are
    removed; the tests now compare every block outside a parse's window with the previous parse's by pointer instead.
    The parse oracle runs as five tests with the same seeds and edits, so that none nears the per-test deadline under ASan.
  - Corrections of the semantic half (W7.1). In Release only, an incremental publication could keep stale block identities
    in a shared block (a table followed by a line holding one space, the space deleted: a cell with identity 8 where a fresh
    build gives 9; a builder fed by a second parser: 51 of 202 elements), because Release compared only the top element's
    identity while Debug compared every element and silently rebuilt. A block is now shared only when its node lies at the
    same place of the same stored parse block, in every configuration; Debug's full check only counts and the test programs
    fail on a count; a parse from another parser shares nothing. The counters `rich.semanticElementsCopied` and
    `rich.semanticDisplayUnitsCopied`, which nothing wrote, are removed; the `FX8` gate compares every block outside the edit
    by pointer, and its negative control fails it. A keystroke with layout on the 65,280-unit `FX8` document had become
    slower (Release median 28.2 ms against 18.6 ms before the storage); the readers that paid now read once per publication
    or a stored piece at a time, and the keystroke is 17.9 ms against 17.2 ms (+3.8 %). The projection fuzz runs as 16
    tests plus Release-only seeds. Index and map sizes at the editor's cap are measured: the root is at most 12,936 B (link
    reference definitions, 9,362 blocks), and the map holds 28 % more than its display text and spans.
