- `TryReadYamlFrontMatter` gives every mapping and sequence its whole source range: from its first key, entry indicator
  or bracket to the end of its last entry or closing bracket, without the blanks and comments after it. A block
  collection reported an empty range at its first key, the root of an ordinary front matter included, and a flow
  collection the range of its opening bracket alone.
  - The header says that a scalar is counted text: an escape such as `"a\0b"` puts U+0000 in it. That is unchanged.
  - Validation: `TestReadYamlFrontMatterCollectionRanges` compares the ranges of block, flow, nested, empty and one-pair
    collections, and `TestReadYamlFrontMatterScalarHoldsNul` pins the counted scalar.
