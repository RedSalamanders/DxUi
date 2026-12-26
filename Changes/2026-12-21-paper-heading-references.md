- `RichTextEditor::TrySetAppearance` refuses with `InvalidSource` a `PaperHeading` whose references hold a string that
  is not valid UTF-16 or holds a NUL. Such a table was accepted before, and the process ended when the text cited the
  record: an application that shortened an author's name inside a surrogate pair met it. An unknown `citationStyle`,
  shown as Vancouver before, and a table that is not in ascending key order, whose citations stayed plain text, are
  refused too; equal keys stay accepted and the first record is used.
  - A changed paper heading now resets what depends on the semantic document: a manuscript refused because of its
    generated bibliography is tried again with the next heading without an edit, an image request in flight is kept
    instead of cancelled and requested again, and UI Automation children of the replaced document are withdrawn at
    once.
  - Validation: the native and embedded rich text suites cover each refusal, the unchanged appearance and publication
    after it, and each reset; each test failed in the native suites before the
    correction.
