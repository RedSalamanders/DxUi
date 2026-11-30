- Rich documents no longer measure a Subtle table's columns again on every edit or width step: each column's natural
  and minimum width and its widest cell's layout carry from the published geometry when the table's block, source,
  typography, DPI and presentation are unchanged, and a width step lays only the drawn cells again. A table's source is
  compared once per preparation instead of once per cell, in every presentation. On `FX8`'s 200x5 table a one-character
  insert outside the table measured 1,005 cells and compared 6.5 million source units; it now measures none and compares
  at most the table's 6,523 units. New work counters `rich.tableProbeLayouts`, `rich.tableCellLayouts` and
  `rich.tableReuseUnitsCompared`; `FX8` gains the Default-presentation variants `plain` and `plain-full`. The test that
  compares a carried table's drawing with a fresh one no longer depends on when Windows first used a font face, and the
  documentation states every case in which a table is measured again (plan item `W7.5`).
