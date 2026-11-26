- Began block-shared Markdown syntax and semantic documents (performance and motion plan item W7.1, part 2, API revision 6 as
  widened by the developer on 26 November 2026). The incremental parser now pairs the old nodes of its reparse window with the new
  ones by their index gaps and source start instead of an identity map: on `FX8` a one-character insert inserts no node into an
  identity map (2 before), and identities are assigned as before. Validated by the W7.2 parse-reuse oracle and the `FX8` parse gates
  (`TestFx8ParserInsertKinds`, `TestFx8ParseWorkPerInsert`) and the semantic capacity test. Remaining in this item: the revision-6
  views of `MarkdownSyntax` and `SemanticDocument` and the block-shared storage behind them.
