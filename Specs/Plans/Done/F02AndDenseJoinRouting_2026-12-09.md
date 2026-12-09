# F02 and dense-join routing

Completed 2026-12-09. The routing acceptance was taken from the
[native diagram and rich editing plan](../WIP/NativeDiagramRoutingAndRichEditing_2026-12-05.md#b-resolve-the-dense-cases-with-measured-escalation).

## Delivered

- Try existing port columns and a bounded set of lanes around measured boxes for long links in
  horizontal cyclic flowcharts. Give returns first access, then evaluate forward skip links.
- Clear a straight branch's label along its own stroke. Align nearby ports for the outer dense joins
  while retaining the two separately identifiable crossing connectors.
- Preserve the exact authored sources, endpoints and arrow directions. Keep steady-state painting
  on the existing prepared representation.

## Evidence

The x64 Release baseline uses DxUi main f80da7925ef1cf7699fa3da1f28878efe17fed55.
The measured candidate routing blob is 3832946d129894dedeb74c773d8b5513df013e11. The native regression, independent corpus
and cancellation tests passed in run 20261209T155607648Z-50616-55d177f9e87e475889f2aa922e15d3e2.

| Fixture | Reviewed native geometry |
| --- | --- |
| F01 | The right-side save return and straight retry retain their geometry and zero crossings. |
| F02 | Proper crossings fall from 16 to 10. The retry changes from 1,543 to 1,372 DIP. All visible edge labels clear unrelated strokes. |
| F03 | The measured paths and six crossings match the baseline. |
| F04 | The measured bottom-to-top paths and zero crossings match the baseline. |
| Dense joins | Each outer link goes from four bends to a straight line. The four relationships retain one proper crossing and clear labels. |

The retained local diagnostic is .build/f02-routing-comparison.json. CPU timing samples came from
the same machine under different load and are recorded as diagnostic evidence. The admitted routing
and regression contracts are in [Controls and layout](../../UI/UI_ControlsAndLayout.md#native-mermaid-flowchart-profile)
and [Validation](../../Testing/Testing_Validation.md). Wider rank ordering, nested groups and
consumer adoption stay in their owning active plans.
