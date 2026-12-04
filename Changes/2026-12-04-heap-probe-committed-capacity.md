- The Embedded heap probe now validates committed capacity in the before, live and freed samples. A region-backed
  allocation can reuse already committed space, as observed on hosted ARM64. The exact live-block counts and the
  post-free commitment bound still apply.
