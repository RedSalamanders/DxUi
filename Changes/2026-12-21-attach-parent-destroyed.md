- Fix a use after free when an application destroys a panel while a child is being added to it: inside an embedded
  host's `requestPreparation`, or in a callback of the added child's own children.
  - Reached through `Panel::AddChild`, `TabControl::AddTab`, `Expander::SetContent`, `FormField::AddEditor`,
    `FormPanel::AddField` and `PageHost::SetPage`.
  - `AddChild` also returns null, instead of a pointer to the destroyed child, when the panel is destroyed by the last
    request it makes.
