# DxUi explicit state machines — qualification closeout

This record binds the completed [Explicit state machines and lifetime safety](../../Specs/Plans/Done/ExplicitStateMachines_2026-11-10.md) plan (`DXUI-SM-01`–`DXUI-SM-08`, 19 subsystems, Slices `S0`–`S3`) to its qualifying `main` commit and hosted native `x64` and `ARM64` qualification run.

## Qualified source and workflow run

- **Main commit SHA**: `eb42721305d1844c8e7658951e50b1389483f8f3`
- **Pull requests**:
  - `https://github.com/RedSalamanders/DxUi/pull/388` — `Harden explicit state machines and lifetime safety (Slices S0-S3)` (`1f668d747`)
  - `https://github.com/RedSalamanders/DxUi/pull/390` — `Fix NativeTextInput TSF lock and Embedded readiness test after PR #388` (`eb4272130`)
- **Hosted `Qualify main Release` run**: `https://github.com/RedSalamanders/DxUi/actions/runs/47562591859` (`status=completed`, `conclusion=success`)
  - `qualify / admission`: `completed success`
  - `qualify / regression (x64, windows-2025-vs2026)`: `completed success`
  - `qualify / regression (ARM64, windows-11-vs2026-arm)`: `completed success`
  - `qualify / test-gate`: `completed success`
  - `qualify / production (x64, windows-2025-vs2026)`: `completed success`
  - `qualify / production (ARM64, windows-11-vs2026-arm)`: `completed success`
  - `qualify / complete`: `completed success`

## Local pre-merge verification highlights

- **All 6 build profiles (`x64`/`ARM64` × `Debug`/`Release`/`ASan Debug`)**: `0 warning(s), 0 error(s)` plus `Tools/tests/Test-AsanRuntime.ps1` `PASS`.
- **`x64 Release` paired `ComplexUi` comparison (`17129eb41` vs PR #383 `main` baseline)**:
  - Clean rounds 1–5: `2543.61–2767.67` FPS (`p95` `0.4245–0.517 ms`, `30.36–30.48 MB`) vs baseline `2438.39–2559.03` FPS (`p95` `0.4519–0.5921 ms`, `29.38–29.82 MB`).
  - Dirty rounds 1–5: `784.251–825.432` FPS (`p95` `1.2793–1.4339 ms`, `30.91–31.64 MB`) vs baseline `756.50–783.17` FPS (`p95` `1.358–1.618 ms`, `29.95–31.18 MB`).
- **PR #390 verification on `eb4272130` parent**: `format.ps1 -Check`, `validate.ps1`, `TestNativeTextStoreStaleSameLockCompositionCannotReplaceExternalText` across `x64 Debug`/`Release`/`ASan Debug`, `--test-remediation-embedded` across `x64 Debug`/`Release`/`ASan Debug`, and `x64 Release` `TextField`/`MultilineText`/`ComboBox`/`Accessibility` all passed.

## Separately retained consumer and manual items

- Downstream consumer pin bumps and formal performance-policy / Narrator / NVDA / physical IME hardware acceptance remain separately tracked under [Remaining work](../../Specs/Plans/WIP/RemainingWork_2026-11-04.md).
