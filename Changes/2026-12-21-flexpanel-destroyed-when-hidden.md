- Fix a use after free in a `FlexPanel` on an embedded host whose application destroys the panel inside
  `requestPreparation` when an ancestor of the panel is hidden.
  - The panel asks for its layout when it is hidden, and went on using itself after that request.
