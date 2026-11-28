- Began block-shared Markdown syntax and semantic documents (performance and motion plan item W7.1, part 2, API revision 6 as
  widened by the developer on 26 November 2026). The incremental parser now pairs the old nodes of its reparse window with the new
  ones by their index gaps and source start instead of an identity map: on `FX8` a one-character insert inserts no node into an
  identity map (2 before), and identities are assigned as before. Validated by the W7.2 parse-reuse oracle and the `FX8` parse gates
  (`TestFx8ParserInsertKinds`, `TestFx8ParseWorkPerInsert`) and the semantic capacity test. Before the public types change, the
  equality oracles (the parse-reuse AST oracle, the semantic projection oracle and their seeded fuzz) compare revision-5 shapes that a
  test-only helper copies out of the public accessors, so the judgement of equality with a fresh build stays the same code while the
  types and the storage behind them change; the fuzz also checks that a held publication and its parse read the same after the next
  edit, and a new embedded test reads held publications from two other threads while the owner thread edits. Remaining in this item:
  the revision-6 views of `MarkdownSyntax` and `SemanticDocument` and the block-shared storage behind them.
