# Native Release qualification recovery

The [Release run for `e36e207`](https://github.com/RedSalamanders/DxUi/actions/runs/52353501755) failed the
Embedded ComboBox landing callback and Tree glide assertions on x64. Both fixtures depend on Windows'
animation preference when initializing a scene that requires full motion. Set full motion in those scenes
and retain the reduced-motion cases and all existing assertions.

The ARM64 test-enabled build failed with C1002. The standalone build launched 32-bit MSBuild. MSVC's
toolset location props replace an ARM64 tool preference with x86 when the MSBuild process reports x86.
Use the shared native MSBuild selector for compilation and its build evidence so both resolve the tools
through the same host.

- [ ] Run the Embedded and Tree suites in x64 Release, Debug and ASan Debug alongside the tooling and format checks.
- [ ] Cross-build ARM64 Release, Debug and ASan Debug with tests enabled.
- [ ] Verify native x64 and ARM64 Release qualification on the merged commit.
