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
grid phase. Missed frames come from DXGI frame statistics of the swap chain (the refreshes between two displayed presents of the grid
phase, the first past its first 8 presents and the last read after the phase ended, less the presents displayed between them), with the
W0.8 trace's late present intervals beside them; the embedded host has no
swap chain, so it reports frames over the 8.33 ms budget, a stated proxy, never missed frames. UI-thread CPU is
QueryThreadCycleTime per frame (W0.2's clock), memory is private bytes, working set and IDXGIAdapter3::QueryVideoMemoryInfo
(W0.3's method), plus the prototype's own surface bytes.
Nothing on the machine is changed, in any mode: the power scheme and the display refresh rate are read, never set; nothing takes
focus or moves the pointer. Where the timed window sits matters: a window off every monitor (the W0.6 capture placement) is
displayed by the Windows compositor only while the compositor runs for another reason, so on an idle desktop its presents are not
displayed and the run is not composed. Therefore a JUDGED run (and a dry run given -OnScreen) shows the timed window, still
non-activating, topmost, with its whole client area on a 120 Hz monitor, in the corner of that monitor's work area farthest from the
pointer (DXUI_W010_PLACEMENT=onscreen for the child). Because a window then appears on the user's screen, the run starts only if the
user has given no input for -IdleMinutes (default 10; read with GetLastInputInfo, nothing is simulated or changed) or -OnScreenNow
says the person at the machine agreed; it reads the last input again after every window run and marks a run during which the user
gave input (a judged receipt is refused when any run has the mark); and it records the foreground window before the first and after
the last window run (it must be the same window: the proof that nothing took focus). Without -OnScreen a dry run keeps the
off-screen placement and shows no window. The pixel check and the embedded runs always keep their placement. A judged run refuses unless the High performance scheme is already active, a display
runs at 120 Hz, the build is x64 Release on a clean tree and the hardware adapter renders; it then refuses to publish a receipt
whose runs show the window was not composed at 120 Hz (frame statistics missing, a compositor clock other than 120 Hz, an
occluded or failed present) or whose pixel check failed. -DryRun runs the same path on the machine as it is and marks every
number "not judged".
The run writes its record of these checks (run-record.json) into its raw directory before it measures anything, and every child's
report beside it; the receipt is built from that directory alone. -SummarizeFrom <raw directory> rebuilds a receipt from such a
directory without measuring (receipt.rebuilt.json beside the raw directory, or in -ReceiptDirectory): it is labelled rebuilt from
raw reports and is never judged unless the directory holds the run record of a judged run.
.EXAMPLE ./performance-scroll.ps1                       # the judged run (about 9 minutes after the build; needs the user idle for 10 minutes)
.EXAMPLE ./performance-scroll.ps1 -DryRun -SkipBuild -OnScreen -Runs 1 -Frames 600 -SkipPixels -SkipLargeStep -SkipEmbedded
.EXAMPLE ./performance-scroll.ps1 -DryRun -SkipBuild -Runs 2
.EXAMPLE ./performance-scroll.ps1 -SummarizeFrom .build/w0-10/judged-20261207T082707Z/raw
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
    [switch] $SkipBuild,
    [string] $SummarizeFrom = '',
    # Show the timed window on the 120 Hz monitor (a judged run always does); refuses unless the user gave no input for -IdleMinutes.
    [switch] $OnScreen,
    # The person at the machine agreed to a window appearing on their screen now: skips the idle rule at the start only.
    [switch] $OnScreenNow,
    [ValidateRange(1,1440)][double] $IdleMinutes = 10,
    # Tests only: replaces the start reading of GetLastInputInfo (seconds). Never used by a measurement.
    [double] $LastInputIdleSecondsForTest = -1
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'Tools/FrameTiming.psm1') -Force
Import-Module (Join-Path $PSScriptRoot 'Tools/PerformanceFixtures.psm1') -Force
$culture = [Globalization.CultureInfo]::InvariantCulture
$targetHz = 120
$budgetUs = 1.0e6 / $targetHz
$windowCases = @(
    [ordered]@{ id = 'a-hwnd'; variant = 'a'; prototype = ''; presentation = 'hwnd' }
    [ordered]@{ id = 'b-hwnd'; variant = 'b'; prototype = 'band'; presentation = 'hwnd' }
    [ordered]@{ id = 'a-composition'; variant = 'a'; prototype = ''; presentation = 'composition' }
    [ordered]@{ id = 'b-composition'; variant = 'b'; prototype = 'band'; presentation = 'composition' }
    [ordered]@{ id = 'c-composition'; variant = 'c'; prototype = 'layer'; presentation = 'composition' }
)

# ---- Summary stage: everything below reads the raw directory only, so a receipt can be rebuilt from it (-SummarizeFrom). ----

function Get-Median([double[]] $Values) { if (-not $Values.Count) { return $null }; $s = @($Values | Sort-Object); $n = $s.Count; if ($n % 2) { return $s[($n - 1) / 2] }; return ($s[$n / 2 - 1] + $s[$n / 2]) / 2.0 }

function Read-W010Json([string] $Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { return $null }
    return Get-Content -Raw -LiteralPath $Path | ConvertFrom-Json -AsHashtable -Depth 30
}

function Write-W010Json([string] $Path, [object] $Value) {
    [IO.File]::WriteAllText($Path, (ConvertTo-Json -InputObject $Value -Depth 30).Replace("`r`n", "`n") + "`n", [Text.UTF8Encoding]::new($false))
}

# A value at a dotted path of a report, or the default when any part is missing (reports of older runners lack newer fields).
# An array comes back as one array, never unrolled: a list of one display stays a list, an empty list is not $null. Do not wrap
# the result in @() (that would nest it).
function Get-W010Field([object] $Data, [string] $Path, [object] $Default = $null) {
    $value = $Data
    foreach ($key in $Path.Split('.')) {
        if ($value -isnot [Collections.IDictionary] -or -not $value.Contains($key)) { $value = $null; break }
        $value = $value[$key]
    }
    if ($null -eq $value) { $value = $Default }
    if ($value -is [Array]) { return , $value }
    return $value
}

function ConvertTo-W010WindowEntry([string] $ReportPath, [Collections.IDictionary] $Case, [string] $Step, [int] $Round, [object] $Observations) {
    $data = Read-W010Json $ReportPath
    $frames = [int64](Get-W010Field $data 'frames' 0)
    # Evidence that DWM composed the window at the display's rate.
    $composedReasons = [Collections.Generic.List[string]]::new()
    $refreshHz = [double](Get-W010Field $data 'refreshHzFromStatistics' 0.0)
    if (-not (Get-W010Field $data 'statistics.available' $false)) { $composedReasons.Add('no frame statistics') }
    if ([Math]::Abs($refreshHz - $targetHz) -gt 0.5) { $composedReasons.Add("compositor clock $refreshHz Hz") }
    $occluded = [int64](Get-W010Field $data 'presents.occluded' 0); if ($occluded -ne 0) { $composedReasons.Add("$occluded occluded presents") }
    $failed = [int64](Get-W010Field $data 'presents.failed' 0); if ($failed -ne 0) { $composedReasons.Add("$failed failed presents") }
    $displayed = [int64](Get-W010Field $data 'displayedPresents' 0)
    if ($displayed -lt [int64]($frames * 0.5)) { $composedReasons.Add("only $displayed of $frames presents displayed") }
    if ((Get-W010Field $data 'adapter.software' $false) -and ([string](Get-W010Field $data 'adapter.requested' '')) -like 'hardware*') { $composedReasons.Add('rendered on a software adapter') }
    $field = { param([string] $Path) [double](Get-W010Field $data $Path 0.0) }
    $entry = [ordered]@{ case = $Case.id; variant = $Case.variant; presentation = (Get-W010Field $data 'presentation' $Case.presentation); step = $Step; round = $Round
        sequence = (Get-W010Field $Observations 'sequence')
        # Where the window was shown (the test's report names it; the runner's observation backs it) and whether the user gave input
        # during the run (GetLastInputInfo read before and after it).
        placement = [string](Get-W010Field $data 'window.placementMode' (Get-W010Field $Observations 'placement' 'off-screen'))
        userInputDuringRun = [bool](Get-W010Field $Observations 'userInputDuringRun' $false)
        missedFrames = [int64](Get-W010Field $data 'missedFrames' 0)
        # Reports written before the repair of 7 December 2026 carry no method: their first sample was the preamble's present.
        missedFramesMethod = [string](Get-W010Field $data 'missedFramesMethod' 'v1 (first sample before the grid phase)'); refreshes = [int64](Get-W010Field $data 'refreshes' 0); displayedPresents = $displayed
        refreshHz = $refreshHz; latePresentIntervals = [int64](Get-W010Field $data 'presents.intervalsOverOneAndAHalfPeriods' 0)
        uiCyclesMedian = (& $field 'uiThread.cyclesPerFrameMedian'); uiCyclesP95 = (& $field 'uiThread.cyclesPerFrameP95')
        uiCpuMsMedian = (& $field 'uiThread.cpuMsPerFrameMedian'); uiCpuMsP95 = (& $field 'uiThread.cpuMsPerFrameP95')
        threadCpuSeconds = (& $field 'uiThread.threadCpuSeconds'); elapsedSeconds = (& $field 'elapsedSeconds')
        privateBytes = [int64](Get-W010Field $data 'memory.privateBytes' 0); workingSetBytes = [int64](Get-W010Field $data 'memory.workingSetBytes' 0)
        videoLocalBytes = [int64](Get-W010Field $data 'memory.videoLocalBytes' 0); videoNonLocalBytes = [int64](Get-W010Field $data 'memory.videoNonLocalBytes' 0)
        layerBytesEstimate = [int64](Get-W010Field $data 'memory.layerBytesEstimate' 0); prototypeScrollFrames = [int64](Get-W010Field $data 'prototypeStatistics.scrollFrames' 0)
        prototypeWholeFrames = [int64](Get-W010Field $data 'prototypeStatistics.wholeFrames' 0); prototypeFallbacks = [int64](Get-W010Field $data 'prototypeStatistics.fallbacks' 0)
        renderUsMedian = (& $field 'hostFrame.renderUsMedian'); presentUsMedian = (& $field 'hostFrame.presentUsMedian')
        # The window host's frame.pixelsPainted counter counts what each frame painted into the swap chain: since W4.9/W4.10 a
        # prototype frame is a region frame and is counted as its rectangles. The layer's own draws are not in it; they are in
        # the prototype's bandPixels (with the rectangles), reported beside it.
        pixelsPaintedPerFrame = (& $field 'hostFrame.pixelsPaintedPerFrame')
        prototypeBandPixelsPerFrame = $(if ($frames) { (& $field 'prototypeStatistics.bandPixels') / $frames } else { 0.0 })
        accessibilitySnapshotBuilds = [int64](Get-W010Field $data 'hostFrame.accessibilitySnapshotBuilds' 0)
        layerBuilds = [int64](Get-W010Field $data 'prototypeStatistics.layerBuilds' 0); presentFailuresPrototype = [int64](Get-W010Field $data 'prototypeStatistics.presentFailures' 0)
        composed = -not $composedReasons.Count; notComposedReasons = @($composedReasons); hostBusyPercentBefore = (Get-W010Field $Observations 'hostBusyPercentBefore')
        secondsSinceBoot = (Get-W010Field $Observations 'secondsSinceBoot'); processorBusyPercent = (Get-W010Field $Observations 'processorBusyPercent')
        adapter = (Get-W010Field $data 'adapter'); report = (Split-Path -Leaf $ReportPath); reportSha256 = (Get-FileHash -LiteralPath $ReportPath -Algorithm SHA256).Hash }
    return $entry
}

function Format-W010WindowLine([Collections.IDictionary] $Entry) {
    return ("  {0,-14} {1,-5} round {2}: missed {3,4} of {4} refreshes at {5:N2} Hz (late present intervals {12}), UI {6:N3} ms median / {7:N3} ms p95, render {10:N0} us, present {11:N0} us, scroll frames {8}; {13}{9}" -f `
        $Entry.case, $Entry.step, $Entry.round, $Entry.missedFrames, $Entry.refreshes, $Entry.refreshHz, $Entry.uiCpuMsMedian, $Entry.uiCpuMsP95, $Entry.prototypeScrollFrames,
        $(if (-not $Entry.composed) { " NOT COMPOSED: $($Entry.notComposedReasons -join ', ')" } else { '' }), $Entry.renderUsMedian, $Entry.presentUsMedian, $Entry.latePresentIntervals,
        ((Format-W010Observations $Entry) + $(if ($Entry.userInputDuringRun) { '; USER INPUT DURING THE RUN' } else { '' }) + "; placement $($Entry.placement)"))
}

function Format-W010Observations([Collections.IDictionary] $Entry) {
    $boot = if ($null -ne $Entry.secondsSinceBoot) { '{0:N0} s after boot' -f [double]$Entry.secondsSinceBoot } else { 'boot time not recorded' }
    $busy = if ($null -ne $Entry.processorBusyPercent) { 'processors {0:N1}% busy over the run' -f [double]$Entry.processorBusyPercent } else { 'processor load not recorded' }
    return "$boot, $busy"
}

function ConvertTo-W010EmbeddedEntry([string] $ReportPath, [string] $Variant, [int] $Round, [object] $Observations) {
    $data = Read-W010Json $ReportPath
    $s = $data['samples']
    $over = 0; $count = [int]$s['frames']
    for ($i = 0; $i -lt $count; $i++) {
        $gpu = if ($s['gpuValid'][$i]) { [double]$s['gpuPrepareUs'][$i] + [double]$s['gpuCompositeUs'][$i] } else { 0.0 }
        if ([double]$s['submitUs'][$i] -gt $budgetUs -or $gpu -gt $budgetUs) { $over++ }
    }
    $log = [IO.Path]::ChangeExtension($ReportPath, '.log')
    $logLines = if (Test-Path -LiteralPath $log -PathType Leaf) { [IO.File]::ReadAllLines($log) } else { [string[]]@() }
    return [ordered]@{ variant = $Variant; round = $Round; sequence = (Get-W010Field $Observations 'sequence'); frames = $count; framesOverBudget = $over
        budgetMs = [Math]::Round($budgetUs / 1000.0, 3); proxy = 'a frame whose CPU submission (prepare and composite) or GPU time exceeds 8.33 ms; not missed frames'
        prepareCyclesMedian = Get-Median @($s['prepareCycles'] | ForEach-Object { [double]$_ }); compositeCyclesMedian = Get-Median @($s['compositeCycles'] | ForEach-Object { [double]$_ })
        submitUsMedian = Get-Median @($s['submitUs'] | ForEach-Object { [double]$_ }); gpuPrepareUsMedian = Get-Median @($s['gpuPrepareUs'] | ForEach-Object { [double]$_ })
        adapter = $data['adapter']; report = (Split-Path -Leaf $ReportPath); reportSha256 = (Get-FileHash -LiteralPath $ReportPath -Algorithm SHA256).Hash
        prototypeLine = @($logLines | Where-Object { $_ -match '\[W0\.10\]' }) -join ' '
        secondsSinceBoot = (Get-W010Field $Observations 'secondsSinceBoot'); processorBusyPercent = (Get-W010Field $Observations 'processorBusyPercent') }
}

function Format-W010EmbeddedLine([Collections.IDictionary] $Entry) {
    return ("  embedded {0} round {1}: {2} of {3} frames over budget, prepare cycles median {4:N0}, submit {5:N0} us median; {6}" -f `
        $Entry.variant, $Entry.round, $Entry.framesOverBudget, $Entry.frames, $Entry.prepareCyclesMedian, $Entry.submitUsMedian, (Format-W010Observations $Entry))
}

function Get-W010PixelCheck([string] $RawDirectory, [bool] $Skipped) {
    $log = Join-Path $RawDirectory 'pixels.log'
    if (-not (Test-Path -LiteralPath $log -PathType Leaf)) { return [ordered]@{ run = $false; skipped = $Skipped } }
    $exitCode = Get-W010Field (Read-W010Json (Join-Path $RawDirectory 'pixels.result.json')) 'exitCode'
    $lines = @([IO.File]::ReadAllLines($log) | Where-Object { $_ -match '\[W0\.10\]|CAPABILITY SKIP|FAILED|SKIPPED' })
    return [ordered]@{ run = $true
        exitCode = $exitCode
        passed = $null -ne $exitCode -and [int]$exitCode -eq 0 -and -not @($lines | Where-Object { $_ -match 'FAILED|differing pixels in' }).Count
        cases = @($lines | Where-Object { $_ -match '\[W0\.10\] pixels ' } | ForEach-Object { ($_ -replace '^\s*\[W0\.10\] pixels ', '').Trim() })
        notes = @($lines | Where-Object { $_ -notmatch '\[W0\.10\] pixels ' } | ForEach-Object { $_.Trim() })
        log = $log }
}

function Get-W010Summary([object[]] $Entries, [string[]] $Fields) {
    $summary = [ordered]@{ runs = $Entries.Count }
    foreach ($field in $Fields) {
        $values = @($Entries | ForEach-Object { [double]$_[$field] })
        $summary[$field] = [ordered]@{ median = Get-Median $values; min = ($values | Measure-Object -Minimum).Minimum; max = ($values | Measure-Object -Maximum).Maximum; values = $values }
    }
    return $summary
}

# The receipt, from the raw directory alone: the run record of the checks (run-record.json, written before anything is measured),
# the pixel check's log and exit code, and one report per child run with the runner's observations beside it.
function New-W010Receipt([string] $RawDirectory, [bool] $Rebuilt) {
    $record = Read-W010Json (Join-Path $RawDirectory 'run-record.json')
    $windowRuns = [Collections.Generic.List[object]]::new()
    foreach ($file in @(Get-ChildItem -LiteralPath $RawDirectory -Filter 'window-*.json' -File)) {
        if ($file.Name -notmatch '^window-(?<case>[abc]-(?:hwnd|composition))-(?<step>fx9|large)-round(?<round>\d+)\.json$') { continue }
        $caseId = $Matches['case']; $step = $Matches['step']; $round = [int]$Matches['round']
        $case = @($windowCases | Where-Object { $_.id -eq $caseId })[0]
        $observations = Read-W010Json (Join-Path $RawDirectory "$($file.BaseName).host.json")
        $windowRuns.Add((ConvertTo-W010WindowEntry $file.FullName $case $step $round $observations))
    }
    $caseIndex = @{}; for ($i = 0; $i -lt $windowCases.Count; $i++) { $caseIndex[$windowCases[$i].id] = $i }
    $windowRuns = @($windowRuns | Sort-Object @{ Expression = { if ($_.step -eq 'fx9') { 0 } else { 1 } } }, @{ Expression = { $_.round } },
        @{ Expression = { if ($null -ne $_.sequence) { [int]$_.sequence } else { [int]$caseIndex[$_.case] } } })
    $embeddedRuns = [Collections.Generic.List[object]]::new()
    foreach ($file in @(Get-ChildItem -LiteralPath $RawDirectory -Filter 'embedded-*.json' -File)) {
        if ($file.Name -notmatch '^embedded-(?<variant>[ab])-round(?<round>\d+)\.json$') { continue }
        $variant = $Matches['variant']; $round = [int]$Matches['round']
        $observations = Read-W010Json (Join-Path $RawDirectory "$($file.BaseName).host.json")
        $embeddedRuns.Add((ConvertTo-W010EmbeddedEntry $file.FullName $variant $round $observations))
    }
    $embeddedRuns = @($embeddedRuns | Sort-Object @{ Expression = { $_.round } }, @{ Expression = { $_.variant } })
    $runsPerCase = [int](Get-W010Field $record 'runs' 0)
    $framesPerRun = [int](Get-W010Field $record 'frames' 0)
    if (-not $framesPerRun -and $windowRuns.Count) { $framesPerRun = [int](Get-W010Field (Read-W010Json (Join-Path $RawDirectory $windowRuns[0].report)) 'frames' 0) }
    $pixelCheck = Get-W010PixelCheck $RawDirectory ([bool](Get-W010Field $record 'skipPixels' $false))

    $windowFields = @('missedFrames','latePresentIntervals','uiCpuMsMedian','uiCpuMsP95','uiCyclesMedian','renderUsMedian','presentUsMedian','pixelsPaintedPerFrame','prototypeBandPixelsPerFrame','accessibilitySnapshotBuilds','privateBytes','workingSetBytes','videoLocalBytes','videoNonLocalBytes','layerBytesEstimate','prototypeScrollFrames')
    $summaries = [ordered]@{}
    foreach ($case in $windowCases) {
        foreach ($step in @('fx9','large')) {
            $entries = @($windowRuns | Where-Object { $_.case -eq $case.id -and $_.step -eq $step })
            if ($entries.Count) { $summaries["$($case.id)-$step"] = Get-W010Summary $entries $windowFields }
        }
    }
    foreach ($variant in @('a','b')) {
        $entries = @($embeddedRuns | Where-Object { $_.variant -eq $variant })
        if ($entries.Count) { $summaries["embedded-$variant"] = Get-W010Summary $entries @('framesOverBudget','prepareCyclesMedian','compositeCyclesMedian','submitUsMedian') }
    }

    $judged = $null -ne $record -and (Get-W010Field $record 'mode') -eq 'judged'
    # A list, never "if (...) { @() } else { ... }": an empty array does not survive an if used as an expression (it becomes $null,
    # and $null.Count throws under strict mode; that ended the judged run of 7 December 2026 before it wrote the receipt).
    $notJudged = [Collections.Generic.List[string]]::new()
    if ($null -eq $record) { $notJudged.Add('no run record of the checks in the raw directory') }
    elseif (-not $judged) { $notJudged.Add('dry run') }
    foreach ($refusal in (Get-W010Field $record 'refusals' @())) { if ($refusal) { $notJudged.Add([string]$refusal) } }
    $notComposed = @($windowRuns | Where-Object { -not $_.composed })
    if ($notComposed.Count) { $notJudged.Add("$($notComposed.Count) window runs were not composed at $targetHz Hz") }
    if ($pixelCheck['run'] -and -not $pixelCheck['passed']) { $notJudged.Add('the pixel check failed') }
    $withInput = @($windowRuns | Where-Object { $_.userInputDuringRun })
    if ($withInput.Count) { $notJudged.Add("$($withInput.Count) window runs had user input during the run (the window was on the user's screen: the numbers may carry the user's own activity)") }
    $placement = [string](Get-W010Field $record 'placement' 'off-screen')
    $foreground = Get-W010Field $record 'foreground'
    if ($null -ne $record -and $placement -eq 'on-screen') {
        if ($null -eq $foreground) { $notJudged.Add('the foreground window was not recorded before the first and after the last window run (the proof that nothing took focus)') }
        elseif (-not (Get-W010Field $foreground 'unchanged' $false)) { $notJudged.Add("the foreground window changed during the runs (before: $(Get-W010Field $foreground 'before' 'not recorded'); after: $(Get-W010Field $foreground 'after' 'not recorded'))") }
    }
    $oldMethod = @($windowRuns | Where-Object { $_.missedFramesMethod -notlike 'dxui-w010-missed-v2*' })
    if ($oldMethod.Count) { $notJudged.Add("$($oldMethod.Count) window runs counted missed frames from a sample before the grid phase (reports older than dxui-w010-missed-v2)") }
    if ($null -ne $record) {
        # A directory left by a run that stopped early holds fewer reports than its record asked for.
        if (-not $pixelCheck['run'] -and -not $pixelCheck['skipped']) { $notJudged.Add('the pixel check left no result') }
        $expected = [ordered]@{ fx9 = 5 * $runsPerCase; large = $(if (Get-W010Field $record 'skipLargeStep' $false) { 0 } else { 5 }) }
        foreach ($step in $expected.Keys) {
            $found = @($windowRuns | Where-Object { $_.step -eq $step }).Count
            if ($found -ne $expected[$step]) { $notJudged.Add("$found of $($expected[$step]) window runs of the $step step") }
        }
        $expectedEmbedded = if (Get-W010Field $record 'skipEmbedded' $false) { 0 } else { 2 * $runsPerCase }
        if ($embeddedRuns.Count -ne $expectedEmbedded) { $notJudged.Add("$($embeddedRuns.Count) of $expectedEmbedded embedded runs") }
    }
    $isJudged = $judged -and $notJudged.Count -eq 0
    # The decision rule's inputs (plan W0.10): which variants held 0 missed frames (G6) in every run of FX9's step.
    $zeroMissed = [ordered]@{}
    foreach ($case in $windowCases) {
        $entries = @($windowRuns | Where-Object { $_.case -eq $case.id -and $_.step -eq 'fx9' })
        if ($entries.Count) { $zeroMissed[$case.id] = -not @($entries | Where-Object { $_.missedFrames -ne 0 }).Count }
    }

    return [ordered]@{
        schema = 1; item = 'W0.10'; method = 'dxui-w010-scroll-receipt-v2'
        judged = $isJudged
        label = "$(if ($isJudged) { 'judged' } else { 'not judged' })$(if ($Rebuilt) { ', rebuilt from raw reports' } else { '' })"
        rebuiltFromRawReports = $Rebuilt
        notJudgedReasons = $notJudged
        runRecord = $(if ($null -ne $record) { 'run-record.json' } else { $null })
        scenario = "FX9 default variant (1280x720 at 96 DPI, 100,000-row Grid beside a 10,000-row Tree), warm-up and hover phases, then the grid phase: $framesPerRun frames, one wheel notch (72 px) per paced frame at the display's rate; a whole repaint (a), the band through Present1's scroll rectangle (b) and a DirectComposition layer (c)"
        source = (Get-W010Field $record 'source')
        buildProfile = (Get-W010Field $record 'buildProfile')
        executablesSha256 = (Get-W010Field $record 'executablesSha256')
        adapterRequested = (Get-W010Field $record 'adapterRequested')
        adapter = $(if ($windowRuns.Count) { $windowRuns[0].adapter } else { $null })
        displays = (Get-W010Field $record 'displays')
        displayRefreshHzRequired = $targetHz
        powerScheme = (Get-W010Field $record 'powerScheme')
        highPerformance = (Get-W010Field $record 'highPerformance')
        os = (Get-W010Field $record 'os')
        placement = $placement
        foreground = $foreground
        idle = [ordered]@{ idleMinutes = (Get-W010Field $record 'idleMinutes'); idleSecondsAtStart = (Get-W010Field $record 'idleSecondsAtStart'); onScreenNow = (Get-W010Field $record 'onScreenNow' $false) }
        window = $(if ($placement -eq 'on-screen') { 'non-activating, topmost test window with its whole client area on a 120 Hz monitor, in the corner of the work area farthest from the pointer (DWM composes it there; nothing took focus, the pointer was never moved)' }
                   else { 'non-activating test window off every monitor at the bottom of the z-order (W0.6 capture placement; W3.6 hardware test windows sit there too); DWM displays its presents only while the compositor runs for another reason' })
        presentationModes = @('HwndSwapChain','CompositionSwapChain')
        runsPerCase = $runsPerCase; framesPerRun = $framesPerRun
        measured = [ordered]@{
            missedFrames = 'DXGI frame statistics of the swap chain (method dxui-w010-missed-v2), read after every frame of the grid phase and after its last present retired: PresentRefreshCount delta less PresentCount delta between two displayed presents of the grid phase, the first the first sample whose displayed present lies past the phase''s first 8 presents (the swap chain queue at its steady depth; before 7 December 2026 the first sample still showed the preamble''s present and the count took in about 3 idle refreshes), the last the sample read after four compositor flushes past the phase''s last frame (its displayed present is the phase''s final present, or one of its last few when the compositor is behind: statistics.lastPresentCount against lastPresentCallCount); the frame count is the presents between the two samples. A run without a late frame reports 0. The W0.8 trace''s count of present intervals over 1.5 refresh periods (latePresentIntervals, whole phase) stands beside it in every run and summary'
            uiThreadCpu = 'QueryThreadCycleTime around input, render and present of each frame (W0.2 clock), converted to ms at the measured time-stamp counter rate'
            memory = 'private bytes and working set (GetProcessMemoryInfo), local and non-local video memory (IDXGIAdapter3::QueryVideoMemoryInfo, W0.3), layer bytes estimated from the drawn and kept area of the virtual surface'
            embedded = 'W0.2 frame timing method on FX9 grid phase; frames over the 8.33 ms budget, a stated proxy: the embedded host has no swap chain and sees no vertical blank'
        }
        observations = [ordered]@{
            note = 'Recorded, never refusals: secondsSinceBoot (Environment.TickCount64) at the start and before each run, and processorBusyPercent, the whole machine''s processor load averaged over each child run (GetSystemTimes before and after it: 1 - idle / (kernel + user), across all logical processors, the measured process and DWM included); hostBusyPercentBefore is one Win32_PerfFormattedData_PerfOS_Processor sample taken before a window run'
            secondsSinceBootAtStart = (Get-W010Field $record 'secondsSinceBoot')
            logicalProcessors = (Get-W010Field $record 'logicalProcessors')
            processorBusyPercentMedian = Get-Median @(@($windowRuns) + @($embeddedRuns) | Where-Object { $null -ne $_.processorBusyPercent } | ForEach-Object { [double]$_.processorBusyPercent })
        }
        pixelCheck = $pixelCheck
        cases = $summaries
        zeroMissedFramesInEveryRun = $zeroMissed
        decisionRule = 'Plan W0.10 gate: if (b) gives 0 missed frames (G6), W4.9 carries the scroll rectangle and W5.9 serves transforms and opacity, not scrolling. If only (c) does, W5.9 adds scroll layers under a developer-approved surface budget (W9.8) and W4.9 does not add the scroll rectangle. If (a) already does, neither adds scroll-specific work. The large step is outside the gate.'
        windowRuns = $windowRuns
        embeddedRuns = $embeddedRuns
        rawDirectory = $RawDirectory
    }
}

function Write-W010Receipt([Collections.IDictionary] $Receipt, [string] $Path) {
    if (Test-Path -LiteralPath $Path) { throw "Preserve the existing W0.10 receipt: $Path" }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Path) | Out-Null
    Write-W010Json $Path $Receipt
    Write-Host ("Receipt ({0}): {1}" -f $Receipt.label, $Path)
    foreach ($key in $Receipt.cases.Keys) {
        $s = $Receipt.cases[$key]
        if ($s.Contains('missedFrames')) {
            Write-Host ("  {0,-22} missed median {1} (min {2}, max {3}); late present intervals median {8} (max {9}); UI {4:N3} ms median; private {5:N1} MB; video local {6:N1} MB [{7}]" -f $key, $s.missedFrames.median, $s.missedFrames.min, $s.missedFrames.max,
                $s.uiCpuMsMedian.median, ($s.privateBytes.median / 1MB), ($s.videoLocalBytes.median / 1MB), $Receipt.label, $s.latePresentIntervals.median, $s.latePresentIntervals.max)
        } else {
            Write-Host ("  {0,-22} frames over budget median {1} (min {2}, max {3}) [{4}, proxy]" -f $key, $s.framesOverBudget.median, $s.framesOverBudget.min, $s.framesOverBudget.max, $Receipt.label)
        }
    }
}

if ($SummarizeFrom) {
    $rawDirectory = [IO.Path]::GetFullPath($SummarizeFrom)
    if (-not (Test-Path -LiteralPath $rawDirectory -PathType Container)) { throw "No raw directory at $rawDirectory" }
    $receipt = New-W010Receipt $rawDirectory $true
    $directory = if ($ReceiptDirectory) { [IO.Path]::GetFullPath($ReceiptDirectory) } else { Split-Path -Parent $rawDirectory }
    Write-W010Receipt $receipt (Join-Path $directory 'receipt.rebuilt.json')
    return
}

# ---- Measurement. ----

Write-Host @"
W0.10 scroll prototype measurement. A judged run needs, and this script checks the first five and never changes any:
  1. the High performance power scheme already active (powercfg /getactivescheme);
  2. a display at 120 Hz, the compositor clock the windows are paced by (each run measures it from DXGI frame statistics);
  3. an x64 Release build of a clean tree (no uncommitted change), measured on the hardware adapter (the default adapter);
  4. -Runs of at least 5 and -Frames of at least 1200 (10 s of FX9's grid phase at 120 Hz per run);
  5. a window DWM composes: an off-screen window is composed only while the compositor runs for another reason, so a judged run
     shows its window on the 120 Hz monitor (non-activating, topmost, in the corner farthest from the pointer); the runner
     refuses to judge a run whose presents report occlusion or whose statistics stop advancing, or that was not composed at 120 Hz;
  6. a quiet machine: no build, test or other GPU/CPU-heavy work while it runs (not checked; recorded as an observation);
  7. the user is away: the run starts only after -IdleMinutes without input (or with -OnScreenNow, the person at the machine
     agreed), a window run during which the user gave input is marked and refuses the receipt, and the foreground window must be
     the same before the first and after the last window run. Nothing takes focus or moves the pointer; the window is visible
     on the screen during the run.
"@

$native = [Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
if (($Platform -eq 'ARM64' -and $native -ne 'Arm64') -or ($Platform -eq 'x64' -and $native -ne 'X64')) { throw 'W0.10 requires native execution matching the requested architecture.' }
$powerScheme = Get-FrameTimingActiveScheme
$highPerformance = $powerScheme.guid -eq (Get-FrameTimingHighPerformanceScheme)
$displays = @(Get-PerformanceFixtureDisplayRecord)
$displayAt120 = @($displays | Where-Object { $_['refreshRateHz'] -eq $targetHz }).Count -gt 0
$commit = @(& git -C $PSScriptRoot rev-parse HEAD)[0].Trim()
$dirty = [bool]@(& git -C $PSScriptRoot status --porcelain).Count
$refusals = [Collections.Generic.List[string]]::new()
if (-not $highPerformance) { $refusals.Add("the High performance power scheme (active: $($powerScheme.text); this script never switches it)") }
if (-not $displayAt120) { $refusals.Add("a display at $targetHz Hz (found: $(@($displays | ForEach-Object { "$($_['name']) $($_['refreshRateHz']) Hz" }) -join ', '); this script never changes it)") }
if ($Configuration -ne 'Release' -or $Platform -ne 'x64') { $refusals.Add('an x64 Release build') }
if ($Adapter -ne 'Hardware') { $refusals.Add('the hardware adapter (WARP is for pixels only)') }
if ($Runs -lt 5 -or $Frames -lt 1200) { $refusals.Add('at least 5 runs of at least 1200 frames') }
if ($dirty) { $refusals.Add('a clean tree (the receipt names its source commit)') }
if ($SkipPixels) { $refusals.Add('the pixel check (-SkipPixels skips it)') }
$judged = -not $DryRun
if ($judged -and $refusals.Count) { throw "A judged W0.10 run requires $($refusals -join '; '). Use -DryRun to run the pipeline with every number marked not judged." }
Write-Host ("Mode: {0}. Power scheme: {1}. Displays: {2}. Source {3}{4}." -f $(if ($judged) { 'judged' } else { 'DRY RUN, every number not judged' }), $powerScheme.text,
    (@($displays | ForEach-Object { "$($_['name']) $($_['refreshRateHz']) Hz" }) -join ', '), $commit, $(if ($dirty) { ' (uncommitted changes)' } else { '' }))
# Where the timed window sits: a window off every monitor is displayed only while the compositor runs for another reason, so a
# judged run (and a dry run given -OnScreen) shows it on the 120 Hz monitor. That needs the user away: GetLastInputInfo (read only)
# says how long ago the user last gave input. A failure to read it counts as "active".
if (-not ('DxUiW010.Input' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace DxUiW010 {
    public static class Input {
        [StructLayout(LayoutKind.Sequential)]
        private struct LastInputInfo { public uint Size; public uint Time; }
        [DllImport("user32.dll")]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool GetLastInputInfo(ref LastInputInfo info);
        [DllImport("user32.dll")]
        private static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")]
        private static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
        // The tick count of the user's last input in this session, or -1 when it cannot be read.
        public static long LastInputTick() {
            LastInputInfo info = new LastInputInfo();
            info.Size = (uint)Marshal.SizeOf(typeof(LastInputInfo));
            return GetLastInputInfo(ref info) ? (long)info.Time : -1L;
        }
        // Seconds since the user's last input; 0 when it cannot be read.
        public static double IdleSeconds() {
            long last = LastInputTick();
            if (last < 0) return 0.0;
            return unchecked((uint)Environment.TickCount - (uint)last) / 1000.0;
        }
        // The foreground window as text (handle and process id), or "none".
        public static string Foreground() {
            IntPtr window = GetForegroundWindow();
            if (window == IntPtr.Zero) return "none";
            uint processId;
            GetWindowThreadProcessId(window, out processId);
            return String.Format("0x{0:X8} (process {1})", window.ToInt64(), processId);
        }
    }
}
'@
}
$onScreenRun = $judged -or [bool]$OnScreen
$idleSecondsAtStart = $null
if ($onScreenRun) {
    $idleSecondsAtStart = if ($LastInputIdleSecondsForTest -ge 0) { $LastInputIdleSecondsForTest } else { [DxUiW010.Input]::IdleSeconds() }
    if (-not $OnScreenNow -and $idleSecondsAtStart -lt $IdleMinutes * 60.0) {
        throw ("This run shows its timed window on the screen, and the user gave input within the last {0:G} minutes (idle for {1:N0} s). Nothing was started. Run it when the user has been away that long, or pass -OnScreenNow only when the person at the machine agreed to a window appearing now." -f $IdleMinutes, $idleSecondsAtStart)
    }
}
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

# What else could disturb a run, recorded as observations, never as refusals: the seconds since the machine started (the run of
# 7 December 2026 began six minutes after a reboot and its first rounds were the noisiest) and the whole machine's processor load
# over each child run (GetSystemTimes, whose kernel time includes idle: busy = 1 - idle / (kernel + user); it includes the measured
# process itself and DWM).
if (-not ('DxUiW010.Clock' -as [type])) {
    Add-Type -TypeDefinition @'
using System.Runtime.InteropServices;
namespace DxUiW010 {
    public static class Clock {
        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool GetSystemTimes(out ulong idle, out ulong kernel, out ulong user);
    }
}
'@
}
function Get-W010SecondsSinceBoot { return [Math]::Round([Environment]::TickCount64 / 1000.0, 1) }
function Get-W010SystemTimes {
    $idle = $kernel = $user = [uint64]0
    if (-not [DxUiW010.Clock]::GetSystemTimes([ref]$idle, [ref]$kernel, [ref]$user)) { return $null }
    return @{ idle = [double]$idle; kernel = [double]$kernel; user = [double]$user }
}
function Get-W010BusyPercent([object] $Before, [object] $After) {
    if ($null -eq $Before -or $null -eq $After) { return $null }
    $total = ($After.kernel - $Before.kernel) + ($After.user - $Before.user)
    if ($total -le 0) { return $null }
    return [Math]::Round(100.0 * (1.0 - ($After.idle - $Before.idle) / $total), 2)
}

# The record of the checks, written before anything is built or measured so that a later failure loses nothing; -SummarizeFrom
# judges a rebuilt receipt only with it.
$recordPath = Join-Path $raw 'run-record.json'
$record = [ordered]@{ schema = 1; kind = 'dxui-w010-run-record'; mode = $(if ($judged) { 'judged' } else { 'dry run' }); refusals = @($refusals)
    startedUtc = [DateTime]::UtcNow.ToString('o', $culture); secondsSinceBoot = Get-W010SecondsSinceBoot; logicalProcessors = [Environment]::ProcessorCount
    command = $MyInvocation.Line
    source = [ordered]@{ commit = $commit; dirty = $dirty }; buildProfile = "$Platform $Configuration"; adapterRequested = $Adapter
    powerScheme = $powerScheme; highPerformance = $highPerformance; displays = $displays; os = Get-PerformanceFixtureOsRecord
    placement = $(if ($onScreenRun) { 'on-screen' } else { 'off-screen' }); onScreen = $onScreenRun; onScreenNow = [bool]$OnScreenNow; idleMinutes = $IdleMinutes
    idleSecondsAtStart = $idleSecondsAtStart; foreground = $null
    runs = $Runs; frames = $Frames; skipPixels = [bool]$SkipPixels; skipLargeStep = [bool]$SkipLargeStep; skipEmbedded = [bool]$SkipEmbedded; skipBuild = [bool]$SkipBuild
    executablesSha256 = $null }
Write-W010Json $recordPath $record

if (-not $SkipBuild) {
    $global:LASTEXITCODE = 0
    & (Join-Path $PSScriptRoot 'build.ps1') -Configuration $Configuration -Platform $Platform
    if ($LASTEXITCODE -ne 0) { throw "W0.10 build failed with exit code $LASTEXITCODE." }
}
$bin = Join-Path $PSScriptRoot ".build/$Platform/$Configuration"
$controlTests = Join-Path $bin 'DxUi.ControlTests.exe'
$embeddedTests = Join-Path $bin 'DxUi.EmbeddedTests.exe'
foreach ($path in @($controlTests, $embeddedTests)) { if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing $path; build first." } }
$record['executablesSha256'] = [ordered]@{ controlTests = (Get-FileHash -LiteralPath $controlTests -Algorithm SHA256).Hash; embeddedTests = (Get-FileHash -LiteralPath $embeddedTests -Algorithm SHA256).Hash }
Write-W010Json $recordPath $record

# One child process with the given environment; the variables are removed again whatever happens.
function Invoke-W010Child([string] $Executable, [string[]] $Arguments, [hashtable] $Environment, [string] $LogPath) {
    $names = @('DXUI_SCROLL_PROTOTYPE','DXUI_W010_PIXELS','DXUI_W010_RUN','DXUI_W010_PRESENTATION','DXUI_W010_ADAPTER','DXUI_W010_STEP','DXUI_W010_FRAMES','DXUI_W010_PLACEMENT')
    $saved = @{}; foreach ($name in $names) { $saved[$name] = [Environment]::GetEnvironmentVariable($name, 'Process'); [Environment]::SetEnvironmentVariable($name, $null, 'Process') }
    try {
        foreach ($key in $Environment.Keys) { [Environment]::SetEnvironmentVariable($key, [string]$Environment[$key], 'Process') }
        $global:LASTEXITCODE = 0
        $output = @(& $Executable @Arguments 2>&1 | ForEach-Object { "$_" })
        $code = $LASTEXITCODE
        [IO.File]::WriteAllLines($LogPath, [string[]]$output, [Text.UTF8Encoding]::new($false))
        return [pscustomobject]@{ ExitCode = $code; Output = $output }
    } finally {
        foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $saved[$name], 'Process') }
    }
}

function Get-HostBusyPercent {
    $sample = Get-CimInstance -ClassName Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'" -ErrorAction SilentlyContinue
    if ($sample) { return [double]$sample.PercentProcessorTime }
    return $null
}

# 1. Pixels.
if (-not $SkipPixels) {
    Write-Host 'Pixel check: (b) and (c) against a whole repaint after every step, WARP and hardware, each mode ...'
    $result = Invoke-W010Child $controlTests @('--no-activate','--suite=WindowHost','--test=TestScrollPrototypePresentedImageEqualsWholeRepaint','--test-timeout=900') @{ DXUI_W010_PIXELS = '1' } (Join-Path $raw 'pixels.log')
    Write-W010Json (Join-Path $raw 'pixels.result.json') ([ordered]@{ exitCode = $result.ExitCode })
    $pixelCheck = Get-W010PixelCheck $raw $false
    Write-Host ("  pixel check {0} (exit {1}); {2}" -f $(if ($pixelCheck['passed']) { 'passed' } else { 'FAILED' }), $result.ExitCode, ($pixelCheck['cases'] -join ' | '))
}

# 2. Window-host matrix.
$script:sequence = 0
function Invoke-WindowRun([Collections.IDictionary] $Case, [int] $Round, [string] $Step) {
    $name = "window-$($Case.id)-$Step-round$Round"
    $report = Join-Path $raw "$name.json"
    $environment = @{ DXUI_W010_RUN = $report; DXUI_W010_PRESENTATION = $Case.presentation; DXUI_W010_ADAPTER = $Adapter.ToLowerInvariant(); DXUI_W010_STEP = $Step; DXUI_W010_FRAMES = [string]$Frames }
    if ($Case.prototype) { $environment['DXUI_SCROLL_PROTOTYPE'] = $Case.prototype }
    if ($onScreenRun) { $environment['DXUI_W010_PLACEMENT'] = 'onscreen' }
    $observations = [ordered]@{ sequence = ++$script:sequence; hostBusyPercentBefore = Get-HostBusyPercent; secondsSinceBoot = Get-W010SecondsSinceBoot
        placement = $(if ($onScreenRun) { 'on-screen' } else { 'off-screen' }) }
    $times = Get-W010SystemTimes
    $inputBefore = [DxUiW010.Input]::LastInputTick()
    $result = Invoke-W010Child $controlTests @('--no-activate','--suite=WindowHost','--test=TestScrollPrototypeTimedRun','--test-timeout=900') $environment (Join-Path $raw "$name.log")
    $inputAfter = [DxUiW010.Input]::LastInputTick()
    # Any change of the last input time is the user's input (the runner simulates none); an unreadable time counts as input.
    $observations['userInputDuringRun'] = $onScreenRun -and ($inputBefore -lt 0 -or $inputAfter -lt 0 -or $inputAfter -ne $inputBefore)
    $observations['processorBusyPercent'] = Get-W010BusyPercent $times (Get-W010SystemTimes)
    $observations['exitCode'] = $result.ExitCode
    Write-W010Json (Join-Path $raw "$name.host.json") $observations
    if ($result.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $report)) { throw "W0.10 run $name failed (exit $($result.ExitCode)); see $(Join-Path $raw "$name.log")" }
    Write-Host (Format-W010WindowLine (ConvertTo-W010WindowEntry $report $Case $Step $Round $observations))
}
Write-Host "Window host: $Runs rounds of $($windowCases.Count) cases, $Frames frames each$(if ($onScreenRun) { ', the window shown on the 120 Hz monitor' }) ..."
$foregroundBefore = [DxUiW010.Input]::Foreground()
for ($round = 1; $round -le $Runs; $round++) {
    $offset = ($round - 1) % $windowCases.Count
    for ($index = 0; $index -lt $windowCases.Count; $index++) { Invoke-WindowRun $windowCases[($index + $offset) % $windowCases.Count] $round 'fx9' }
}
if (-not $SkipLargeStep) {
    Write-Host 'Window host, outside the gate: one run per case of ten notches per frame (more than the viewport) ...'
    foreach ($case in $windowCases) { Invoke-WindowRun $case 1 'large' }
}
# The proof that nothing took focus: the same foreground window before the first and after the last window run.
$foregroundAfter = [DxUiW010.Input]::Foreground()
$record['foreground'] = [ordered]@{ before = $foregroundBefore; after = $foregroundAfter; unchanged = ($foregroundBefore -eq $foregroundAfter) }
Write-W010Json $recordPath $record
Write-Host ("Foreground window before the first and after the last window run: {0} / {1}: {2}." -f $foregroundBefore, $foregroundAfter, $(if ($record['foreground'].unchanged) { 'the same window' } else { 'CHANGED' }))

# 3. Embedded host: W0.2's timing method on FX9's grid phase.
if (-not $SkipEmbedded) {
    Write-Host "Embedded host: $Runs rounds of a and b through --timing-method ..."
    for ($round = 1; $round -le $Runs; $round++) {
        foreach ($variant in $(if ($round % 2) { @('a','b') } else { @('b','a') })) {
            $name = "embedded-$variant-round$round"
            $report = Join-Path $raw "$name.json"
            $environment = @{}; if ($variant -eq 'b') { $environment['DXUI_SCROLL_PROTOTYPE'] = 'band' }
            $observations = [ordered]@{ sequence = ++$script:sequence; secondsSinceBoot = Get-W010SecondsSinceBoot }
            $times = Get-W010SystemTimes
            $result = Invoke-W010Child $embeddedTests @('--timing-method', $report, 'FX9', 'Dirty', $Adapter, 'auto', [string]$Frames, '2000') $environment (Join-Path $raw "$name.log")
            $observations['processorBusyPercent'] = Get-W010BusyPercent $times (Get-W010SystemTimes)
            $observations['exitCode'] = $result.ExitCode
            Write-W010Json (Join-Path $raw "$name.host.json") $observations
            if ($result.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $report)) { throw "W0.10 embedded run $name failed (exit $($result.ExitCode)); see $(Join-Path $raw "$name.log")" }
            Write-Host (Format-W010EmbeddedLine (ConvertTo-W010EmbeddedEntry $report $variant $round $observations))
        }
    }
}

# 4. The receipt, from the raw directory.
$receipt = New-W010Receipt $raw $false
if ($judged -and -not $receipt.judged) { $receiptPath = Join-Path $OutputDirectory 'receipt.not-judged.json' }
Write-W010Receipt $receipt $receiptPath
if ($judged -and -not $receipt.judged) { throw "The run did not qualify for a verdict: $($receipt.notJudgedReasons -join '; '). The receipt is written and labelled not judged." }
