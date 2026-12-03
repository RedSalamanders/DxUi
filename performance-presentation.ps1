<#
.SYNOPSIS Runs the presentation-mode comparison (plan W0.9) and writes presentation-mode.json under Measurements.
.DESCRIPTION Tests/README.md, "Presentation-mode comparison". For each fixture (FX5 and FX1's text page), adapter (WARP and the default
hardware adapter) and order of the two swap-chain modes, a fresh DxUi.ControlTests.exe process runs `--presentation-modes`: the same
fixture on a WindowHost in HwndSwapChain and in CompositionSwapChain, with the pixel, cost and behaviour parts, the scope and the
presented-image read-back. This script adds provenance (source commit and dirty flag, build profile, OS, displays, power plan,
host-idle record, input hashes), merges the case documents into one receipt, and checks that the receipt carries all four parts on
both adapters. It changes nothing on the machine: the power plan is recorded, never switched, and nothing here runs
performance-timing.ps1 or a calibration. Every window it shows is non-activating and off-screen.
Timing is advisory. It is recorded as "not judged, machine busy" unless -Judged is given. -Judged takes at least 1,000 timed frames
  per mode. It uses Tools/Watch-BenchmarkHost.ps1 and the W0.2 CPU rule for an idle preflight and to check load throughout each
  measurement. The script publishes judged timing only when both checks pass. An existing receipt is never replaced without -Replace.
.EXAMPLE ./performance-presentation.ps1
.EXAMPLE ./performance-presentation.ps1 -Adapter Hardware -Judged -TimingFrames 2000 -OutputRoot Measurements/PerformanceAndMotion_2026-11-13/W0.9/judged
#>
[CmdletBinding()]
param(
    [ValidateSet('All','Warp','Hardware')][string] $Adapter = 'All',
    [ValidateSet('Debug','Release','ASan Debug')][string] $Configuration = 'Release',
    [ValidateSet('x64','ARM64')][string] $Platform = 'x64',
    [string] $OutputRoot = 'Measurements/PerformanceAndMotion_2026-11-13/W0.9',
    [ValidateRange(30,100000)][int] $TimingFrames = 120,
    [ValidateRange(1,60)][int] $IdleSeconds = 3,
    [switch] $Judged,
    [switch] $Replace,
    [switch] $SkipBuild
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'Tools/PresentationModes.psm1') -Force
Import-Module (Join-Path $PSScriptRoot 'Tools/FrameTiming.psm1') -Force
Import-Module (Join-Path $PSScriptRoot 'Tools/FrameAttribution.psm1') -Function Invoke-FrameEvidenceChild
Import-Module (Join-Path $PSScriptRoot 'Tools/PerformanceFixtures.psm1') -Force
Import-Module (Join-Path $PSScriptRoot 'Tools/DxUiBuildEvidence.psm1') -Force
Import-Module (Join-Path $PSScriptRoot '.ci-engine/Tools/Modules/Ci.Policy.psm1') -Function Assert-CiContainedPath

if ($Judged -and $Adapter -ne 'Hardware') { throw '-Judged requires -Adapter Hardware.' }
if ($Judged -and $TimingFrames -lt 1000) { throw '-Judged needs at least 1,000 timed frames per mode: pass -TimingFrames 1000 or more.' }
$target = Assert-CiContainedPath $PSScriptRoot ([IO.Path]::Combine([IO.Path]::GetFullPath($OutputRoot, $PSScriptRoot), 'presentation-mode.json'))
if ((Test-Path -LiteralPath $target) -and -not $Replace) { throw "Preserve the existing receipt $target (use -Replace to measure it again deliberately)." }

if (-not $SkipBuild) {
    $global:LASTEXITCODE = 0
    & (Join-Path $PSScriptRoot 'build.ps1') -Configuration $Configuration -Platform $Platform -Projects 'DxUi.ControlTests'
    if ($LASTEXITCODE -ne 0) { throw "The presentation-mode build failed with exit code $LASTEXITCODE." }
}
$executable = Join-Path $PSScriptRoot ".build/$Platform/$Configuration/DxUi.ControlTests.exe"
$buildInputs = Get-ScopedBuildInputIdentity $PSScriptRoot $Platform
$buildArtifacts = Get-ScopedArtifactIdentity $PSScriptRoot $Platform $Configuration
if (-not (Test-ScopedBuildCoverage $PSScriptRoot $Platform $Configuration @('DxUi.ControlTests') $buildInputs $buildArtifacts)) {
    throw 'Presentation-mode comparison requires an attested ControlTests build for the current source, dependencies and artifacts.'
}
$commit = & git -C $PSScriptRoot rev-parse HEAD
if ($LASTEXITCODE -ne 0) { throw 'Cannot identify the presentation-mode source commit.' }
$changes = @(& git -C $PSScriptRoot status --porcelain)
if ($LASTEXITCODE -ne 0) { throw 'Cannot identify the presentation-mode source status.' }
$inputs = Get-PresentationModeInputHashes -Root $PSScriptRoot
$executableHash = (Get-FileHash -LiteralPath $executable -Algorithm SHA256).Hash
$raw = Assert-CiContainedPath $PSScriptRoot (Join-Path $PSScriptRoot ('.build/reports/presentation-modes/' + [guid]::NewGuid().ToString('N')))
New-Item -ItemType Directory -Force -Path $raw | Out-Null
function Read-Json([string] $Path) { return (Get-Content -Raw -LiteralPath $Path | ConvertFrom-Json -AsHashtable -Depth 60 -DateKind String) }

function Start-HostObserver([string] $Path) {
    $start = [Diagnostics.ProcessStartInfo]::new((Join-Path $PSHOME 'pwsh.exe'))
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    foreach ($argument in @('-NoProfile','-NonInteractive','-File',(Join-Path $PSScriptRoot 'Tools/Watch-BenchmarkHost.ps1'),'-OutputPath',$Path,'-IntervalMilliseconds','500')) { $start.ArgumentList.Add($argument) }
    return [Diagnostics.Process]::Start($start)
}

function Read-HostObservations([string] $Path) {
    # The producer flushes complete lines. While it runs, a trailing write may be incomplete.
    $text = Get-Content -Raw -LiteralPath $Path
    $end = $text.LastIndexOf("`n")
    if ($end -ge 0) { $text.Substring(0, $end) -split "`n" | Where-Object { $_ } | ForEach-Object { $_ | ConvertFrom-Json -AsHashtable -Depth 6 } }
}

$adapters = @(@('Warp','Hardware') | Where-Object { $Adapter -eq 'All' -or $_ -eq $Adapter })
$runs = [Collections.Generic.List[object]]::new()
$children = [Collections.Generic.List[object]]::new()
$rule = Get-FrameTimingAdmissionRule
$logical = [Environment]::ProcessorCount
$observerPath = Join-Path $raw 'host.jsonl'
$observer = Start-HostObserver $observerPath
try {
    $deadline = [DateTime]::UtcNow.AddSeconds(30)
    while (-not (Test-Path -LiteralPath ($observerPath + '.ready'))) {
        if ($observer.HasExited -or [DateTime]::UtcNow -gt $deadline) { throw "The host observer did not start. Observation file $observerPath" }
        Start-Sleep -Milliseconds 100
    }
    Start-Sleep -Seconds $IdleSeconds
    $preflight = Test-FrameTimingPreflight -Samples @(Read-HostObservations $observerPath) -Rule $rule -LogicalProcessors $logical -ExcludeProcessIds $PID
    $idle = [ordered]@{ seconds = $IdleSeconds; busyPercent = $preflight['busyPercent']; busyProcessors = $preflight['busyProcessors']; logicalProcessors = $logical
        rule = $preflight['rule']; admitted = $preflight['admitted']; reason = $preflight['reason']; observer = 'Tools/Watch-BenchmarkHost.ps1' }
    if ($Judged -and -not $idle['admitted']) { throw "The idle preflight refused judged timing. $($idle['reason'])" }
    foreach ($adapterName in $adapters) {
        foreach ($fixture in (Get-PresentationModeFixtures)) {
            $documents = @{}
            foreach ($order in @('hwnd-first','composition-first')) {
                if ($Judged -and $observer.HasExited) { throw "Host observation ended before the $fixture $order measurement." }
                $path = Join-Path $raw ("{0}-{1}-{2}.json" -f $fixture.ToLowerInvariant(), $adapterName.ToLowerInvariant(), $order)
                $child = Invoke-FrameEvidenceChild -Executable $executable -Arguments @('--presentation-modes', $path, $fixture, $adapterName, $order, $TimingFrames,
                    $(if ($Judged) { '1' } else { '0' }), '--no-activate') -TimeoutSeconds (300 + [int][Math]::Ceiling(2 * $TimingFrames / 30.0))
                [IO.File]::WriteAllText($path + '.log', $child['stdout'] + $child['stderr'])
                if ($child['timedOut'] -or $child['exitCode'] -ne 0) { throw "The $fixture $adapterName case ($order) did not finish successfully. See $path.log" }
                $documents[$order] = Read-Json $path
                $document = $documents[$order]
                if ($document['fixture']['id'] -cne $fixture -or $document['adapterRequested'] -cne $adapterName -or $document['order'] -cne $order -or
                    $document['adapter']['software'] -ne ($adapterName -eq 'Warp')) { throw "Presentation-mode report does not match the $fixture $adapterName $order request." }
                $children.Add([ordered]@{ fixture = $fixture; adapter = $adapterName; order = $order; child = $child })
            }
            $runs.Add([pscustomobject]@{ Fixture = $fixture; Adapter = $adapterName; Primary = $documents['hwnd-first']; Reversed = $documents['composition-first'] })
        }
    }
} finally {
    try {
        if (-not $observer.HasExited) { [IO.File]::WriteAllText($observerPath + '.stop', [DateTime]::UtcNow.ToString('o')) }
        if (-not $observer.WaitForExit(30000)) { $observer.Kill(); [void]$observer.WaitForExit(5000) }
    } finally { $observer.Dispose() }
}
$observations = @()
if ($Judged) {
    $completion = Read-Json ($observerPath + '.completion.json')
    if ($completion['reason'] -cne 'stop-requested') { throw "The host observer did not finish cleanly. See $observerPath" }
    $samples = @(Read-HostObservations $observerPath)
    $observations = @(foreach ($entry in $children) {
        $check = Get-PresentationModeHostAdmission -Samples $samples -Child $entry['child'] -Rule $rule -LogicalProcessors $logical -RunnerId $PID
        if (-not $check['admitted']) { throw "Judged timing refused for $($entry['fixture']) $($entry['order']). $($check['reason']). See $observerPath" }
        [ordered]@{ fixture = $entry['fixture']; adapter = $entry['adapter']; order = $entry['order']; observation = $check }
    })
}

if ((Get-ScopedBuildInputIdentity $PSScriptRoot $Platform) -cne $buildInputs -or
    (Get-ScopedArtifactIdentity $PSScriptRoot $Platform $Configuration) -cne $buildArtifacts -or
    (ConvertTo-Json -Compress -InputObject (Get-PresentationModeInputHashes -Root $PSScriptRoot)) -cne (ConvertTo-Json -Compress -InputObject $inputs)) {
    throw 'The presentation-mode inputs or artifacts changed during measurement.'
}
$currentCommit = & git -C $PSScriptRoot rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $currentCommit -cne $commit) { throw 'The presentation-mode source commit changed during measurement.' }
$warp = Join-Path $env:SystemRoot 'System32/d3d10warp.dll'
$provenance = [ordered]@{
    sourceCommit = $commit; sourceDirty = [bool]$changes.Count; platform = $Platform; configuration = $Configuration
    command = "performance-presentation.ps1 -Adapter $Adapter -Configuration '$Configuration' -Platform $Platform -TimingFrames $TimingFrames$(if ($Judged) { ' -Judged' })"
    executableSha256 = $executableHash; buildInputIdentity = $buildInputs; buildArtifactIdentity = $buildArtifacts
    os = (Get-PerformanceFixtureOsRecord); warpVersion = (Get-Item -LiteralPath $warp).VersionInfo.FileVersion
    displays = @(Get-PerformanceFixtureDisplayRecord); powerPlan = (Get-FrameTimingActiveScheme); hostIdle = $idle
    cpu = (Get-ItemProperty -LiteralPath 'HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\0' -Name ProcessorNameString).ProcessorNameString.Trim()
    recordedUtc = [DateTime]::UtcNow.ToString('o')
}
$timing = if ($Judged) {
    [ordered]@{ judged = $true; status = 'judged: preflight and during-run CPU admission passed'; framesPerMode = $TimingFrames; rule = $idle['rule']; hostObservations = $observations }
} else {
    [ordered]@{ judged = $false; status = 'not judged, machine busy'; framesPerMode = $TimingFrames
        reason = 'recorded while other work ran on the machine; timing advises only (A6: a timing verdict needs a quiet hardware GPU). Counters and read-back decide.' }
}
$judgedCommand = './performance-presentation.ps1 -Adapter Hardware -Judged -TimingFrames 2000 -OutputRoot Measurements/PerformanceAndMotion_2026-11-13/W0.9/judged -Replace'
$receipt = New-PresentationModeReceipt -Runs @($runs) -Provenance $provenance -Inputs $inputs -Timing $timing -JudgedCommand $judgedCommand
if (@($adapters | Where-Object { -not $receipt['parts'][$_]['cost'] }).Count) {
    throw "Presentation-mode evidence failed validation: $($receipt['problems'] -join '; '). Raw reports: $raw"
}
$target = Assert-CiContainedPath $PSScriptRoot $target
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
$temporary = "$target.$([guid]::NewGuid().ToString('N')).tmp"
try {
    [IO.File]::WriteAllText($temporary, (ConvertTo-Json -InputObject $receipt -Depth 60) + "`n", [Text.UTF8Encoding]::new($false))
    [IO.File]::Move($temporary, $target, [bool]$Replace)
} finally {
    if ([IO.File]::Exists($temporary)) { [IO.File]::Delete($temporary) }
}
Write-Host "Presentation-mode receipt: $target"
foreach ($name in $receipt['parts'].Keys) { Write-Host ("  {0}: pixels {1}, cost {2}, behavior {3}, scope {4}" -f $name, $receipt['parts'][$name]['pixels'], $receipt['parts'][$name]['cost'], $receipt['parts'][$name]['behavior'], $receipt['parts'][$name]['scope']) }
foreach ($problem in $receipt['problems']) { Write-Host "  PROBLEM: $problem" }
