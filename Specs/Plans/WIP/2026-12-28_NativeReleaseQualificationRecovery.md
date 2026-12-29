# Native Release qualification recovery

The [Release run for `e36e207`](https://github.com/RedSalamanders/DxUi/actions/runs/52353501755) failed the
Embedded ComboBox landing callback and Tree glide assertions on x64. Both fixtures depend on Windows'
animation preference when initializing a scene that requires full motion. Set full motion in those scenes
and retain the reduced-motion cases and all existing assertions.

The ARM64 test-enabled build failed with C1002. The standalone build launched 32-bit MSBuild. MSVC's
toolset location props replace an ARM64 tool preference with x86 when the MSBuild process reports x86.
Use the shared native MSBuild selector for compilation and its build evidence so both resolve the tools
through the same host.

[DxUi #422](https://github.com/RedSalamanders/DxUi/pull/422) landed the initial fixture and host fixes.
The [next Release run](https://github.com/RedSalamanders/DxUi/actions/runs/52397547076) reached native
MSBuild on ARM64 and failed in pre-build attestation. Load the solution parser and its dependencies
from the shared MSBuild directory and include those bytes in the build identity. The x64 job also
found motion-dependent assertions in the Expander header repaint and Tree verifier cases. Set full
motion in their shared fixtures and retain the explicit reduced-motion cases.

The native x64 candidate passed the Expander repaint and Tree verifier cases. The tab-travel drawing
fixture also needs to select full motion when it applies a fresh palette. [Native candidate run](https://github.com/RedSalamanders/DxUi/actions/runs/52542493596)

ARM64 regression passed at `577021ed`. The x64 Embedded suite stopped when
`TestLandedPageDestroysThePageHost` expected an active transition from its default Windows theme.
Select full motion in the shared Embedded lifetime scene for page landing, interruption and host
handoff, and for the caret-blink assertions that use the same scene.
[Native Release run](https://github.com/RedSalamanders/DxUi/actions/runs/52570844820)

- [ ] Run the Embedded and Tree suites in x64 Release, Debug and ASan Debug alongside the tooling and format checks.
- [ ] Cross-build ARM64 Release, Debug and ASan Debug with tests enabled.
- [ ] Verify native x64 and ARM64 Release qualification after the follow-up merges.
