<#
.SYNOPSIS Plan item W0.10: scrolls FX9 three ways at 120 Hz and writes the receipt the decision rule of W4.9 and W5.9 reads.
.DESCRIPTION The prototypes live only on the branch of W0.10 (src/Support/ScrollPrototype.Tests.Hooks.h), behind the test switch
DXUI_SCROLL_PROTOTYPE, which this script sets for its child processes only:
  (a) whole repaint, as the hosts do today (switch unset);
  (b) band: Present1 with the scroll rectangle, the exposed band and the scrollbar as dirty rectangles on the window host; on the
      embedded host a copy inside DxUi's surface through a scratch texture and a region repaint of the band (DXUI_SCROLL_PROTOTYPE=band);
  (c) layer: a DirectComposition virtual-surface visual over the Grid's body that moves, CompositionSwapChain only (=layer).
The run is, in order: the presented-image check (DxUi.ControlTests.exe --no-activate, TestScrollPrototypePresentedImageEqualsWholeRepaint:
(b) and (c) after every scroll step equal a whole repaint, WARP and hardware, every mode the variant supports); -Runs rounds of
the window-host matrix (a, b in HwndSwapChain; a, b, c in CompositionSwapChain), each case a fresh DxUi.ControlTests.exe process
running TestScrollPrototypeTimedRun for -Frames paced frames of FX9's grid phase (one wheel notch per frame, the order rotated
each round); one run per case of a step larger than the viewport (outside the gate: it shows that (b) falls back and is never
worse than (a)); -Runs rounds of the embedded host, a and b, through W0.2's DxUi.EmbeddedTests.exe --timing-method on FX9's
grid phase. Missed frames come from DXGI frame statistics of the swap chain (refreshes between the first and the last displayed
present of the run, less the presents displayed), with the W0.8 trace's present records beside them; the embedded host has no
swap chain, so it reports frames over the 8.33 ms budget, a stated proxy, never missed frames. UI-thread CPU is
QueryThreadCycleTime per frame (W0.2's clock), memory is private bytes, working set and IDXGIAdapter3::QueryVideoMemoryInfo
(W0.3's method), plus the prototype's own surface bytes.
Nothing on the machine is changed, in any mode: the power scheme and the display refresh rate are read, never set; windows are
the non-activating test windows of the W0.6 capture and W3.6's hardware test, off every monitor at the bottom of the z-order;
nothing takes focus or moves the pointer. A judged run refuses unless the High performance scheme is already active, a display
runs at 120 Hz, the build is x64 Release on a clean tree and the hardware adapter renders; it then refuses to publish a receipt
whose runs show the window was not composed at 120 Hz (frame statistics missing, a compositor clock other than 120 Hz, an
occluded or failed present) or whose pixel check failed. -DryRun runs the same path on the machine as it is and marks every
number "not judged".
.EXAMPLE ./performance-scroll.ps1                       # the judged run (about 9 minutes after the build)
.EXAMPLE ./performance-scroll.ps1 -DryRun -SkipBuild -Runs 2
#>
[CmdletBinding()]
param(
    [switch] $DryRun,
    [ValidateRange(1,20)][int] $Runs = 5,
    [ValidateRange(10,100000)][int] $Frames = 1200,
    [ValidateSet('Hardware','Warp')][string] $Adapter = 'Hardware',
    [ValidateSet('Debug','Release','ASan Debug')][string] $Configuration = 'Release',
    [ValidateSet('x64','ARM64')][string] $Platform = 'x64',
    [string] $OutputDirectory = '',
    [string] $ReceiptDirectory = '',
    [switch] $SkipPixels,
    [switch] $SkipLargeStep,
    [switch] $SkipEmbedded,
    [switch] $SkipBuild
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'Tools/FrameTiming.psm1') -Force
Import-Module (Join-Path $PSScriptRoot 'Tools/PerformanceFixtures.psm1') -Force
$culture = [Globalization.CultureInfo]::InvariantCulture
$targetHz = 120
$budgetUs = 1.0e6 / $targetHz

Write-Host @"
W0.10 scroll prototype measurement. A judged run needs, and this script checks the first five and never changes any:
  1. the High performance power scheme already active (powercfg /getactivescheme);
  2. a display at 120 Hz, the compositor clock the windows are paced by (each run measures it from DXGI frame statistics);
  3. an x64 Release build of a clean tree (no uncommitted change), measured on the hardware adapter (the default adapter);
  4. -Runs of at least 5 and -Frames of at least 1200 (10 s of FX9's grid phase at 120 Hz per run);
  5. no hidden test window occluded: the windows sit off every monitor at the bottom of the z-order and are composed by DWM like
     any window; the runner refuses to judge a run whose presents report occlusion or whose statistics stop advancing;
  6. a quiet machine: no build, test or other GPU/CPU-heavy work while it runs (not checked; recorded as an observation);
  7. nobody needs the window positions: nothing takes focus or moves the pointer, nothing appears on screen.
"@

$native = [Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
if (($Platform -eq 'ARM64' -and $native -ne 'Arm64') -or ($Platform -eq 'x64' -and $native -ne 'X64')) { throw 'W0.10 requires native execution matching the requested architecture.' }
$powerScheme = Get-FrameTimingActiveScheme
$highPerformance = $powerScheme.guid -eq (Get-FrameTimingHighPerformanceScheme)
$displays = @(Get-PerformanceFixtureDisplayRecord)
$displayAt120 = @($displays | Where-Object { $_['refreshRateHz'] -eq $targetHz }).Count -gt 0
$commit = @(& git -C $PSScriptRoot rev-parse HEAD)[0].Trim()
$dirty = [bool]@(& git -C $PSScriptRoot status --porcelain).Count
$refusals = @()
if (-not $highPerformance) { $refusals += "the High performance power scheme (active: $($powerScheme.text); this script never switches it)" }
if (-not $displayAt120) { $refusals += "a display at $targetHz Hz (found: $(@($displays | ForEach-Object { "$($_['name']) $($_['refreshRateHz']) Hz" }) -join ', '); this script never changes it)" }
if ($Configuration -ne 'Release' -or $Platform -ne 'x64') { $refusals += 'an x64 Release build' }
if ($Adapter -ne 'Hardware') { $refusals += 'the hardware adapter (WARP is for pixels only)' }
if ($Runs -lt 5 -or $Frames -lt 1200) { $refusals += 'at least 5 runs of at least 1200 frames' }
if ($dirty) { $refusals += 'a clean tree (the receipt names its source commit)' }
if ($SkipPixels) { $refusals += 'the pixel check (-SkipPixels skips it)' }
$judged = -not $DryRun
if ($judged -and $refusals.Count) { throw "A judged W0.10 run requires $($refusals -join '; '). Use -DryRun to run the pipeline with every number marked not judged." }
$notJudged = if ($judged) { @() } else { @('dry run') + $refusals }
Write-Host ("Mode: {0}. Power scheme: {1}. Displays: {2}. Source {3}{4}." -f $(if ($judged) { 'judged' } else { 'DRY RUN, every number not judged' }), $powerScheme.text,
    (@($displays | ForEach-Object { "$($_['name']) $($_['refreshRateHz']) Hz" }) -join ', '), $commit, $(if ($dirty) { ' (uncommitted changes)' } else { '' }))
$perRun = [double]$Frames / $targetHz + 5.0
$cases = 5 * $Runs + $(if ($SkipLargeStep) { 0 } else { 5 })
Write-Host ("Expected duration after the build: about {0:N0} minutes ({1} window runs of about {2:N0} s, the pixel check about 2 min, the embedded runs about {3:N0} min)." -f `
    (($cases * $perRun + 120 + $(if ($SkipEmbedded) { 0 } else { 2 * $Runs * 15 })) / 60), $cases, $perRun, $(if ($SkipEmbedded) { 0 } else { 2 * $Runs * 15 / 60 }))

$stamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssZ', $culture)
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $PSScriptRoot ".build/w0-10/$(if ($judged) { 'judged' } else { 'dry-run' })-$stamp" }
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
if (-not $ReceiptDirectory) { $ReceiptDirectory = if ($judged) { Join-Path $PSScriptRoot 'Measurements/PerformanceAndMotion_2026-11-13/W0.10' } else { $OutputDirectory } }
$ReceiptDirectory = [IO.Path]::GetFullPath($ReceiptDirectory)
$receiptPath = Join-Path $ReceiptDirectory 'receipt.json'
if (Test-Path -LiteralPath $receiptPath) { throw "Preserve the existing W0.10 receipt: $receiptPath" }
$raw = Join-Path $OutputDirectory 'raw'
New-Item -ItemType Directory -Force -Path $raw | Out-Null

if (-not $SkipBuild) {
    $global:LASTEXITCODE = 0
    & (Join-Path $PSScriptRoot 'build.ps1') -Configuration $Configuration -Platform $Platform
    if ($LASTEXITCODE -ne 0) { throw "W0.10 build failed with exit code $LASTEXITCODE." }
}
$bin = Join-Path $PSScriptRoot ".build/$Platform/$Configuration"
$controlTests = Join-Path $bin 'DxUi.ControlTests.exe'
$embeddedTests = Join-Path $bin 'DxUi.EmbeddedTests.exe'
foreach ($path in @($controlTests, $embeddedTests)) { if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing $path; build first." } }
$executables = [ordered]@{ controlTests = (Get-FileHash -LiteralPath $controlTests -Algorithm SHA256).Hash; embeddedTests = (Get-FileHash -LiteralPath $embeddedTests -Algorithm SHA256).Hash }

# One child process with the given environment; the variables are removed again whatever happens.
function Invoke-W010Child([string] $Executable, [string[]] $Arguments, [hashtable] $Environment, [string] $LogPath) {
    $names = @('DXUI_SCROLL_PROTOTYPE','DXUI_W010_PIXELS','DXUI_W010_RUN','DXUI_W010_PRESENTATION','DXUI_W010_ADAPTER','DXUI_W010_STEP','DXUI_W010_FRAMES')
    $saved = @{}; foreach ($name in $names) { $saved[$name] = [Environment]::GetEnvironmentVariable($name, 'Process'); [Environment]::SetEnvironmentVariable($name, $null, 'Process') }
    try {
        foreach ($key in $Environment.Keys) { [Environment]::SetEnvironmentVariable($key, [string]$Environment[$key], 'Process') }
        $global:LASTEXITCODE = 0
        $output = & $Executable @Arguments 2>&1 | ForEach-Object { "$_" }
        $code = $LASTEXITCODE
        [IO.File]::WriteAllLines($LogPath, [string[]]@($output), [Text.UTF8Encoding]::new($false))
        return [pscustomobject]@{ ExitCode = $code; Output = @($output) }
    } finally {
        foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $saved[$name], 'Process') }
    }
}

function Get-Median([double[]] $Values) { if (-not $Values.Count) { return $null }; $s = @($Values | Sort-Object); $n = $s.Count; if ($n % 2) { return $s[($n - 1) / 2] }; return ($s[$n / 2 - 1] + $s[$n / 2]) / 2.0 }

function Get-HostBusyPercent {
    $sample = Get-CimInstance -ClassName Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'" -ErrorAction SilentlyContinue
    if ($sample) { return [double]$sample.PercentProcessorTime }
    return $null
}

# 1. Pixels.
$pixelCheck = [ordered]@{ run = -not $SkipPixels }
if (-not $SkipPixels) {
    Write-Host 'Pixel check: (b) and (c) against a whole repaint after every step, WARP and hardware, each mode ...'
    $log = Join-Path $raw 'pixels.log'
    $result = Invoke-W010Child $controlTests @('--no-activate','--suite=WindowHost','--test=TestScrollPrototypePresentedImageEqualsWholeRepaint','--test-timeout=900') @{ DXUI_W010_PIXELS = '1' } $log
    $lines = @($result.Output | Where-Object { $_ -match '\[W0\.10\]|CAPABILITY SKIP|FAILED|SKIPPED' })
    $pixelCheck['exitCode'] = $result.ExitCode
    $pixelCheck['passed'] = $result.ExitCode -eq 0 -and -not @($lines | Where-Object { $_ -match 'FAILED|differing pixels in' }).Count
    $pixelCheck['cases'] = @($lines | Where-Object { $_ -match '\[W0\.10\] pixels ' } | ForEach-Object { ($_ -replace '^\s*\[W0\.10\] pixels ', '').Trim() })
    $pixelCheck['notes'] = @($lines | Where-Object { $_ -notmatch '\[W0\.10\] pixels ' } | ForEach-Object { $_.Trim() })
    $pixelCheck['log'] = $log
    Write-Host ("  pixel check {0} (exit {1}); {2}" -f $(if ($pixelCheck['passed']) { 'passed' } else { 'FAILED' }), $result.ExitCode, ($pixelCheck['cases'] -join ' | '))
}

# 2. Window-host matrix.
$windowCases = @(
    [ordered]@{ id = 'a-hwnd'; variant = 'a'; prototype = ''; presentation = 'hwnd' }
    [ordered]@{ id = 'b-hwnd'; variant = 'b'; prototype = 'band'; presentation = 'hwnd' }
    [ordered]@{ id = 'a-composition'; variant = 'a'; prototype = ''; presentation = 'composition' }
    [ordered]@{ id = 'b-composition'; variant = 'b'; prototype = 'band'; presentation = 'composition' }
    [ordered]@{ id = 'c-composition'; variant = 'c'; prototype = 'layer'; presentation = 'composition' }
)
$windowRuns = [Collections.Generic.List[object]]::new()
function Invoke-WindowRun([Collections.IDictionary] $Case, [int] $Round, [string] $Step) {
    $name = "window-$($Case.id)-$Step-round$Round"
    $report = Join-Path $raw "$name.json"
    $environment = @{ DXUI_W010_RUN = $report; DXUI_W010_PRESENTATION = $Case.presentation; DXUI_W010_ADAPTER = $Adapter.ToLowerInvariant(); DXUI_W010_STEP = $Step; DXUI_W010_FRAMES = [string]$Frames }
    if ($Case.prototype) { $environment['DXUI_SCROLL_PROTOTYPE'] = $Case.prototype }
    $busyBefore = Get-HostBusyPercent
    $result = Invoke-W010Child $controlTests @('--no-activate','--suite=WindowHost','--test=TestScrollPrototypeTimedRun','--test-timeout=900') $environment (Join-Path $raw "$name.log")
    if ($result.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $report)) { throw "W0.10 run $name failed (exit $($result.ExitCode)); see $(Join-Path $raw "$name.log")" }
    $data = Get-Content -Raw -LiteralPath $report | ConvertFrom-Json -AsHashtable -Depth 20
    # Evidence that DWM composed the window at the display's rate.
    $composedReasons = @()
    if (-not $data['statistics']['available']) { $composedReasons += 'no frame statistics' }
    if ([Math]::Abs([double]$data['refreshHzFromStatistics'] - $targetHz) -gt 0.5) { $composedReasons += "compositor clock $([double]$data['refreshHzFromStatistics']) Hz" }
    if ($data['presents']['occluded'] -ne 0) { $composedReasons += "$($data['presents']['occluded']) occluded presents" }
    if ($data['presents']['failed'] -ne 0) { $composedReasons += "$($data['presents']['failed']) failed presents" }
    if ([int64]$data['displayedPresents'] -lt [int64]($Frames * 0.5)) { $composedReasons += "only $($data['displayedPresents']) of $Frames presents displayed" }
    if ($data['adapter']['software'] -and $Adapter -eq 'Hardware') { $composedReasons += 'rendered on a software adapter' }
    $entry = [ordered]@{ case = $Case.id; variant = $Case.variant; presentation = $data['presentation']; step = $Step; round = $Round
        missedFrames = [int64]$data['missedFrames']; refreshes = [int64]$data['refreshes']; displayedPresents = [int64]$data['displayedPresents']
        refreshHz = [double]$data['refreshHzFromStatistics']; latePresentIntervals = [int64]$data['presents']['intervalsOverOneAndAHalfPeriods']
        uiCyclesMedian = [double]$data['uiThread']['cyclesPerFrameMedian']; uiCyclesP95 = [double]$data['uiThread']['cyclesPerFrameP95']
        uiCpuMsMedian = [double]$data['uiThread']['cpuMsPerFrameMedian']; uiCpuMsP95 = [double]$data['uiThread']['cpuMsPerFrameP95']
        threadCpuSeconds = [double]$data['uiThread']['threadCpuSeconds']; elapsedSeconds = [double]$data['elapsedSeconds']
        privateBytes = [int64]$data['memory']['privateBytes']; workingSetBytes = [int64]$data['memory']['workingSetBytes']
        videoLocalBytes = [int64]$data['memory']['videoLocalBytes']; videoNonLocalBytes = [int64]$data['memory']['videoNonLocalBytes']
        layerBytesEstimate = [int64]$data['memory']['layerBytesEstimate']; prototypeScrollFrames = [int64]$data['prototypeStatistics']['scrollFrames']
        prototypeWholeFrames = [int64]$data['prototypeStatistics']['wholeFrames']; prototypeFallbacks = [int64]$data['prototypeStatistics']['fallbacks']
        renderUsMedian = [double]$data['hostFrame']['renderUsMedian']; presentUsMedian = [double]$data['hostFrame']['presentUsMedian']
        # The window host's frame.pixelsPainted counter counts what each frame painted into the swap chain: since W4.9/W4.10 a
        # prototype frame is a region frame and is counted as its rectangles. The layer's own draws are not in it; they are in
        # the prototype's bandPixels (with the rectangles), reported beside it.
        pixelsPaintedPerFrame = [double]$data['hostFrame']['pixelsPaintedPerFrame']; prototypeBandPixelsPerFrame = [double]$data['prototypeStatistics']['bandPixels'] / $Frames
        accessibilitySnapshotBuilds = [int64]$data['hostFrame']['accessibilitySnapshotBuilds']
        layerBuilds = [int64]$data['prototypeStatistics']['layerBuilds']; presentFailuresPrototype = [int64]$data['prototypeStatistics']['presentFailures']
        composed = -not $composedReasons.Count; notComposedReasons = $composedReasons; hostBusyPercentBefore = $busyBefore
        adapter = $data['adapter']; report = (Split-Path -Leaf $report); reportSha256 = (Get-FileHash -LiteralPath $report -Algorithm SHA256).Hash }
    Write-Host ("  {0,-14} {1,-5} round {2}: missed {3,4} of {4} refreshes at {5:N2} Hz, UI {6:N3} ms median / {7:N3} ms p95, render {10:N0} us, present {11:N0} us, scroll frames {8}{9}" -f `
        $Case.id, $Step, $Round, $entry.missedFrames, $entry.refreshes, $entry.refreshHz, $entry.uiCpuMsMedian, $entry.uiCpuMsP95, $entry.prototypeScrollFrames,
        $(if ($composedReasons.Count) { " NOT COMPOSED: $($composedReasons -join ', ')" } else { '' }), $entry.renderUsMedian, $entry.presentUsMedian)
    return $entry
}
Write-Host "Window host: $Runs rounds of $($windowCases.Count) cases, $Frames frames each ..."
for ($round = 1; $round -le $Runs; $round++) {
    $offset = ($round - 1) % $windowCases.Count
    for ($index = 0; $index -lt $windowCases.Count; $index++) { $windowRuns.Add((Invoke-WindowRun $windowCases[($index + $offset) % $windowCases.Count] $round 'fx9')) }
}
if (-not $SkipLargeStep) {
    Write-Host 'Window host, outside the gate: one run per case of ten notches per frame (more than the viewport) ...'
    foreach ($case in $windowCases) { $windowRuns.Add((Invoke-WindowRun $case 1 'large')) }
}

# 3. Embedded host: W0.2's timing method on FX9's grid phase.
$embeddedRuns = [Collections.Generic.List[object]]::new()
if (-not $SkipEmbedded) {
    Write-Host "Embedded host: $Runs rounds of a and b through --timing-method ..."
    for ($round = 1; $round -le $Runs; $round++) {
        foreach ($variant in $(if ($round % 2) { @('a','b') } else { @('b','a') })) {
            $name = "embedded-$variant-round$round"
            $report = Join-Path $raw "$name.json"
            $environment = @{}; if ($variant -eq 'b') { $environment['DXUI_SCROLL_PROTOTYPE'] = 'band' }
            $result = Invoke-W010Child $embeddedTests @('--timing-method', $report, 'FX9', 'Dirty', $Adapter, 'auto', [string]$Frames, '2000') $environment (Join-Path $raw "$name.log")
            if ($result.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $report)) { throw "W0.10 embedded run $name failed (exit $($result.ExitCode)); see $(Join-Path $raw "$name.log")" }
            $data = Get-Content -Raw -LiteralPath $report | ConvertFrom-Json -AsHashtable -Depth 20
            $s = $data['samples']
            $over = 0; $count = [int]$s['frames']
            for ($i = 0; $i -lt $count; $i++) {
                $gpu = if ($s['gpuValid'][$i]) { [double]$s['gpuPrepareUs'][$i] + [double]$s['gpuCompositeUs'][$i] } else { 0.0 }
                if ([double]$s['submitUs'][$i] -gt $budgetUs -or $gpu -gt $budgetUs) { $over++ }
            }
            $entry = [ordered]@{ variant = $variant; round = $round; frames = $count; framesOverBudget = $over
                budgetMs = [Math]::Round($budgetUs / 1000.0, 3); proxy = 'a frame whose CPU submission (prepare and composite) or GPU time exceeds 8.33 ms; not missed frames'
                prepareCyclesMedian = Get-Median @($s['prepareCycles'] | ForEach-Object { [double]$_ }); compositeCyclesMedian = Get-Median @($s['compositeCycles'] | ForEach-Object { [double]$_ })
                submitUsMedian = Get-Median @($s['submitUs'] | ForEach-Object { [double]$_ }); gpuPrepareUsMedian = Get-Median @($s['gpuPrepareUs'] | ForEach-Object { [double]$_ })
                adapter = $data['adapter']; report = (Split-Path -Leaf $report); reportSha256 = (Get-FileHash -LiteralPath $report -Algorithm SHA256).Hash
                prototypeLine = @($result.Output | Where-Object { $_ -match '\[W0\.10\]' }) -join ' ' }
            Write-Host ("  embedded {0} round {1}: {2} of {3} frames over budget, prepare cycles median {4:N0}, submit {5:N0} us median" -f $variant, $round, $over, $count, $entry.prepareCyclesMedian, $entry.submitUsMedian)
            $embeddedRuns.Add($entry)
        }
    }
}

# 4. Summary per case.
function Get-Summary([object[]] $Entries, [string[]] $Fields) {
    $summary = [ordered]@{ runs = $Entries.Count }
    foreach ($field in $Fields) {
        $values = @($Entries | ForEach-Object { [double]$_[$field] })
        $summary[$field] = [ordered]@{ median = Get-Median $values; min = ($values | Measure-Object -Minimum).Minimum; max = ($values | Measure-Object -Maximum).Maximum; values = $values }
    }
    return $summary
}
$windowFields = @('missedFrames','uiCpuMsMedian','uiCpuMsP95','uiCyclesMedian','renderUsMedian','presentUsMedian','pixelsPaintedPerFrame','prototypeBandPixelsPerFrame','accessibilitySnapshotBuilds','privateBytes','workingSetBytes','videoLocalBytes','videoNonLocalBytes','layerBytesEstimate','prototypeScrollFrames')
$summaries = [ordered]@{}
foreach ($case in $windowCases) {
    foreach ($step in @('fx9','large')) {
        $entries = @($windowRuns | Where-Object { $_.case -eq $case.id -and $_.step -eq $step })
        if ($entries.Count) { $summaries["$($case.id)-$step"] = Get-Summary $entries $windowFields }
    }
}
foreach ($variant in @('a','b')) {
    $entries = @($embeddedRuns | Where-Object { $_.variant -eq $variant })
    if ($entries.Count) { $summaries["embedded-$variant"] = Get-Summary $entries @('framesOverBudget','prepareCyclesMedian','compositeCyclesMedian','submitUsMedian') }
}
$notComposed = @($windowRuns | Where-Object { -not $_.composed })
if ($judged -and $notComposed.Count) { $notJudged += "$($notComposed.Count) window runs were not composed at $targetHz Hz" }
if ($judged -and $pixelCheck['run'] -and -not $pixelCheck['passed']) { $notJudged += 'the pixel check failed' }
$isJudged = $judged -and -not $notJudged.Count
# The decision rule's inputs (plan W0.10): which variants held 0 missed frames (G6) in every run of FX9's step.
$zeroMissed = [ordered]@{}
foreach ($case in $windowCases) {
    $entries = @($windowRuns | Where-Object { $_.case -eq $case.id -and $_.step -eq 'fx9' })
    if ($entries.Count) { $zeroMissed[$case.id] = -not @($entries | Where-Object { $_.missedFrames -ne 0 }).Count }
}

$receipt = [ordered]@{
    schema = 1; item = 'W0.10'; method = 'dxui-w010-scroll-receipt-v1'
    judged = $isJudged
    label = $(if ($isJudged) { 'judged' } else { 'not judged' })
    notJudgedReasons = $notJudged
    scenario = "FX9 default variant (1280x720 at 96 DPI, 100,000-row Grid beside a 10,000-row Tree), warm-up and hover phases, then the grid phase: $Frames frames, one wheel notch (72 px) per paced frame at the display's rate; a whole repaint (a), the band through Present1's scroll rectangle (b) and a DirectComposition layer (c)"
    source = [ordered]@{ commit = $commit; dirty = $dirty }
    buildProfile = "$Platform $Configuration"
    executablesSha256 = $executables
    adapterRequested = $Adapter
    adapter = $(if ($windowRuns.Count) { $windowRuns[0].adapter } else { $null })
    displays = $displays
    displayRefreshHzRequired = $targetHz
    powerScheme = $powerScheme
    highPerformance = $highPerformance
    os = Get-PerformanceFixtureOsRecord
    window = 'non-activating test window off every monitor at the bottom of the z-order (W0.6 capture placement; W3.6 hardware test windows sit there too)'
    presentationModes = @('HwndSwapChain','CompositionSwapChain')
    runsPerCase = $Runs; framesPerRun = $Frames
    measured = [ordered]@{
        missedFrames = 'DXGI frame statistics of the swap chain: PresentRefreshCount delta less PresentCount delta between the first and last displayed present of the run (W3.6 hardware test reads the same statistics); the W0.8 trace records each present beside it'
        uiThreadCpu = 'QueryThreadCycleTime around input, render and present of each frame (W0.2 clock), converted to ms at the measured time-stamp counter rate'
        memory = 'private bytes and working set (GetProcessMemoryInfo), local and non-local video memory (IDXGIAdapter3::QueryVideoMemoryInfo, W0.3), layer bytes estimated from the drawn and kept area of the virtual surface'
        embedded = 'W0.2 frame timing method on FX9 grid phase; frames over the 8.33 ms budget, a stated proxy: the embedded host has no swap chain and sees no vertical blank'
    }
    pixelCheck = $pixelCheck
    cases = $summaries
    zeroMissedFramesInEveryRun = $zeroMissed
    decisionRule = 'Plan W0.10 gate: if (b) gives 0 missed frames (G6), W4.9 carries the scroll rectangle and W5.9 serves transforms and opacity, not scrolling. If only (c) does, W5.9 adds scroll layers under a developer-approved surface budget (W9.8) and W4.9 does not add the scroll rectangle. If (a) already does, neither adds scroll-specific work. The large step is outside the gate.'
    windowRuns = $windowRuns
    embeddedRuns = $embeddedRuns
    rawDirectory = $raw
}
if ($judged -and -not $isJudged) { $receiptPath = Join-Path $OutputDirectory 'receipt.not-judged.json'; $ReceiptDirectory = $OutputDirectory }
New-Item -ItemType Directory -Force -Path $ReceiptDirectory | Out-Null
[IO.File]::WriteAllText($receiptPath, (ConvertTo-Json -InputObject $receipt -Depth 30).Replace("`r`n", "`n") + "`n", [Text.UTF8Encoding]::new($false))
Write-Host ("Receipt ({0}): {1}" -f $receipt.label, $receiptPath)
foreach ($key in $summaries.Keys) {
    $s = $summaries[$key]
    if ($s.Contains('missedFrames')) {
        Write-Host ("  {0,-22} missed median {1} (min {2}, max {3}); UI {4:N3} ms median; private {5:N1} MB; video local {6:N1} MB [{7}]" -f $key, $s.missedFrames.median, $s.missedFrames.min, $s.missedFrames.max,
            $s.uiCpuMsMedian.median, ($s.privateBytes.median / 1MB), ($s.videoLocalBytes.median / 1MB), $receipt.label)
    } else {
        Write-Host ("  {0,-22} frames over budget median {1} (min {2}, max {3}) [{4}, proxy]" -f $key, $s.framesOverBudget.median, $s.framesOverBudget.min, $s.framesOverBudget.max, $receipt.label)
    }
}
if ($judged -and -not $isJudged) { throw "The run did not qualify for a verdict: $($notJudged -join '; '). The receipt is written and labelled not judged." }
