- With the opt-in `Abbreviations` extension, a manuscript whose `PaperHeading` supplies references or that has labelled
  figures lost the abbreviations of every text run that also holds a citation, a figure reference, a `[`, an `@` or a
  backslash: the word had no element, no UI Automation help text and no hover title, while its declaration was still
  hidden. Such a word is now recognized like any other; the key of a reference is never taken for one.
  - The matching of citations and figure references now yields every 256 source units, as that of abbreviations does,
    instead of writing a whole paragraph in one step of the semantic preparation.
  - Validation: `TestRichPaperCitationFigureAndSectionNote` (abbreviations beside a citation and a figure reference, in
    the same text and in the text after it, a surrogate pair beside a citation, a paragraph of 32,787 units).
