# DxUi ecosystem audit remediation — qualification closeout

This record binds the completed [DxUi ecosystem audit remediation](../../Specs/Plans/Done/EcosystemAuditRemediation_2026-12-01.md) (`DX-01`–`DX-14`) to its qualifying `main` commit and hosted native x64 and ARM64 qualification run.

## Qualified source and workflow run

- **Main commit SHA**: `980cc94dbf27a639487e97df48e1169bf4d1d56f`
- **Pull requests**:
  - `https://github.com/RedSalamanders/DxUi/pull/382` — `Implement DxUi ecosystem audit remediation (DX-01..DX-14)`
  - `https://github.com/RedSalamanders/DxUi/pull/383` — `Fix Qualify main Release audit test regressions`
- **Hosted `Qualify main Release` run**: `https://github.com/RedSalamanders/DxUi/actions/runs/47510441293` (`status=completed`, `conclusion=success`)
  - `qualify / admission`: `completed success`
  - `qualify / regression (x64, windows-2025-vs2026)`: `completed success`
  - `qualify / regression (ARM64, windows-11-vs2026-arm)`: `completed success`
  - `qualify / test-gate`: `completed success`
  - `qualify / production (x64, windows-2025-vs2026)`: `completed success`
  - `qualify / production (ARM64, windows-11-vs2026-arm)`: `completed success`
  - `qualify / complete`: `completed success`

## Shared CI engine and static lint boundaries

- **Shared `.ci-engine` pin** (`CI-01`/`CI-02`): [`.ci/project.json`](../../.ci/project.json) pins `RedSalamanders/.github` commit `d8ace2938e23e4a325b235bb0e567d34b255af68`, verified by PR checks (`CI`, `Security without native builds`, `CodeQL`) and `qualify / admission`.
- **Naming lint boundary** (`CI-04`): Root [`.clang-tidy`](../../.clang-tidy) enforces `_camelCase` private/protected non-static fields and reserved-identifier hygiene alongside `validate.ps1` and `format.ps1 -Check`.

## Separately retained consumer and manual items

- Downstream API 4/5/6 consumer migrations (`RedSalamander`, `RedMonitor`, `RedPrism`, `RedXe`, `RedTilde`) remain in their owning consumer plans and pin-update waves.
- Physical Narrator, NVDA, and real IME hardware replays remain maintainer-owned under [Remaining work](../../Specs/Plans/WIP/RemainingWork_2026-11-04.md#d-q1).
