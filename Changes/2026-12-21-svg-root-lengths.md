- `RichImage::DecodeSvg` takes the size of an image from its `viewBox` when a root length is too large for a float once
  its unit is applied (`width="1e37in"`), as it already did for a length too large as written. It refused the image.
  - A root `width` or `height` with XML spaces around it (`width=" 100px "`) is read. Before, the `viewBox` gave the
    size instead, and an image without a `viewBox` was refused.
  - Validation: `TestRichTextNativeImageDecoder` compares the sizes of seventeen root elements, the first test of
    `DecodeSvg`.
