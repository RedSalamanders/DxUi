<# .SYNOPSIS Proves the summary stage of performance-scroll.ps1 (plan W0.10) on small canned raw reports, without measuring: a clean
judged run is judged, a run with one case not composed and a dry run are not, a directory without the runner's record of the checks
is never judged, and zeroMissedFramesInEveryRun follows the reports. No native build is needed. #>
[CmdletBinding()] param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$runner = Join-Path $root 'performance-scroll.ps1'
Import-Module (Join-Path $PSScriptRoot 'TestSupport.psm1') -Force

$cases = @('a-hwnd', 'b-hwnd', 'a-composition', 'b-composition', 'c-composition')

function New-WindowReport([string] $Case, [int64] $Missed = 0, [double] $RefreshHz = 120.0, [int] $Frames = 100) {
    $presentation = if ($Case -like '*-hwnd') { 'HwndSwapChain' } else { 'CompositionSwapChain' }
    return [ordered]@{ schema = 1; item = 'W0.10'; method = 'dxui-w010-scroll-run-v1'; fixture = 'FX9'; frames = $Frames; elapsedSeconds = $Frames / $RefreshHz
        presentation = $presentation
        adapter = [ordered]@{ description = 'Canned adapter'; vendorId = 1; deviceId = 2; software = $false; driverVersion = '1.0'; requested = 'hardware (the default adapter)' }
        statistics = [ordered]@{ available = $true; failures = 0 }
        refreshHzFromStatistics = $RefreshHz; displayedPresents = $Frames; refreshes = $Frames + $Missed; missedFrames = $Missed; framesWithoutPresent = 0
        missedFramesMethod = 'dxui-w010-missed-v2 (both samples in the grid phase, past its first 8 presents)'
        presents = [ordered]@{ traced = $Frames; overflow = 0; ok = $Frames; occluded = 0; otherStatus = 0; failed = 0; intervalsOverOneAndAHalfPeriods = $Missed }
        hostFrame = [ordered]@{ renderUsMedian = 900.0; presentUsMedian = 100.0; pixelsPaintedPerFrame = 1000.0; accessibilitySnapshotBuilds = 0 }
        uiThread = [ordered]@{ cyclesPerFrameMedian = 1.0e6; cyclesPerFrameP95 = 2.0e6; cpuMsPerFrameMedian = 0.5; cpuMsPerFrameP95 = 1.0; threadCpuSeconds = 0.4 }
        memory = [ordered]@{ privateBytes = 100MB; workingSetBytes = 120MB; videoLocalBytes = 50MB; videoNonLocalBytes = 1MB; layerBytesEstimate = 0 }
        prototypeStatistics = [ordered]@{ scrollFrames = $(if ($Case -like 'a-*') { 0 } else { $Frames }); wholeFrames = 0; fallbacks = 0; presentFailures = 0; bandPixels = 0; layerBuilds = 0 } }
}

function New-RunRecord([string] $Mode = 'judged', [string[]] $Refusals = @(), [hashtable] $Extra = @{}) {
    $record = New-BaseRunRecord $Mode $Refusals
    foreach ($key in $Extra.Keys) { $record[$key] = $Extra[$key] }
    return $record
}

# The record of a judged run that showed its window on the 120 Hz monitor: the placement, the idle rule and the foreground proof.
function New-OnScreenExtra([bool] $ForegroundUnchanged = $true) {
    return @{ placement = 'on-screen'; onScreen = $true; onScreenNow = $false; idleMinutes = 10; idleSecondsAtStart = 900.0
        foreground = [ordered]@{ before = '0x00010203 (process 4242)'; after = $(if ($ForegroundUnchanged) { '0x00010203 (process 4242)' } else { '0x00040506 (process 77)' }); unchanged = $ForegroundUnchanged } }
}

function New-BaseRunRecord([string] $Mode = 'judged', [string[]] $Refusals = @()) {
    return [ordered]@{ schema = 1; kind = 'dxui-w010-run-record'; mode = $Mode; refusals = @($Refusals); source = [ordered]@{ commit = ('a' * 40); dirty = $false }
        buildProfile = 'x64 Release'; adapterRequested = 'Hardware'; highPerformance = $true; runs = 1; frames = 100; secondsSinceBoot = 360.5; logicalProcessors = 32
        skipPixels = $false; skipLargeStep = $true; skipEmbedded = $true; executablesSha256 = [ordered]@{ controlTests = ('A' * 64); embeddedTests = ('B' * 64) } }
}

# One round of the five window cases, the pixel check passed, and the run record unless -NoRecord.
function New-RawDirectory([string] $Root, [Collections.IDictionary] $Record, [hashtable] $Missed = @{}, [string] $NotComposedCase = '', [string] $UserInputCase = '') {
    $raw = Join-Path $Root 'raw'
    New-Item -ItemType Directory -Force -Path $raw | Out-Null
    if ($null -ne $Record) { Set-FixtureJson $raw 'run-record.json' $Record }
    Set-FixtureFile $raw 'pixels.log' "    [W0.10] pixels band hwnd warp: 12 steps equal`n    [W0.10] pixels layer composition warp: 12 steps equal`n"
    Set-FixtureJson $raw 'pixels.result.json' ([ordered]@{ exitCode = 0 })
    for ($index = 0; $index -lt $cases.Count; $index++) {
        $case = $cases[$index]
        Set-FixtureJson $raw "window-$case-fx9-round1.host.json" ([ordered]@{ sequence = $index + 1; hostBusyPercentBefore = 2.0; secondsSinceBoot = 400.0 + 15 * $index
            processorBusyPercent = 3.0 + $index; exitCode = 0; userInputDuringRun = ($case -eq $UserInputCase)
            placement = $(if ($null -ne $Record -and $Record.Contains('placement')) { $Record['placement'] } else { 'off-screen' }) })
        $caseMissed = if ($Missed.ContainsKey($case)) { [int64]$Missed[$case] } else { 0 }
        $hz = if ($case -eq $NotComposedCase) { 60.0 } else { 120.0 }
        Set-FixtureJson $raw "window-$case-fx9-round1.json" (New-WindowReport $case $caseMissed $hz)
    }
    return $raw
}

function Invoke-Summary([string] $Raw) {
    $out = Join-Path (Split-Path -Parent $Raw) 'receipt'
    & $runner -SummarizeFrom $Raw -ReceiptDirectory $out 6>$null | Out-Null
    return Get-FixtureJson $out 'receipt.rebuilt.json'
}

Invoke-FixtureCase 'a clean judged run rebuilds as judged, every case with zero missed frames' {
    param($fixture)
    $receipt = Invoke-Summary (New-RawDirectory $fixture (New-RunRecord))
    Assert-Equal $true $receipt['judged'] 'judged'
    Assert-Equal 'judged, rebuilt from raw reports' $receipt['label'] 'label'
    Assert-Equal 0 @($receipt['notJudgedReasons']).Count "no reasons: $(@($receipt['notJudgedReasons']) -join '; ')"
    foreach ($case in $cases) { Assert-Equal $true $receipt['zeroMissedFramesInEveryRun'][$case] "$case held zero missed frames" }
    Assert-Equal 5 @($receipt['windowRuns']).Count 'five window runs'
    Assert-Equal $true $receipt['pixelCheck']['passed'] 'the pixel check passed'
}

Invoke-FixtureCase 'the seconds since boot and the processor load are recorded per run as observations, not refusals' {
    param($fixture)
    $receipt = Invoke-Summary (New-RawDirectory $fixture (New-RunRecord))
    Assert-Equal $true $receipt['judged'] 'a busy or freshly started machine is still judged'
    Assert-Equal 360.5 ([double]$receipt['observations']['secondsSinceBootAtStart']) 'seconds since boot at the start'
    Assert-Equal 5.0 ([double]$receipt['observations']['processorBusyPercentMedian']) 'median processor load over the runs'
    $first = @($receipt['windowRuns'])[0]
    Assert-Equal 'a-hwnd' $first['case'] 'runs in their order'
    Assert-Equal 400.0 ([double]$first['secondsSinceBoot']) 'seconds since boot before the run'
    Assert-Equal 3.0 ([double]$first['processorBusyPercent']) 'processor load over the run'
}

Invoke-FixtureCase 'a judged run with one case not composed is not judged and says why' {
    param($fixture)
    $receipt = Invoke-Summary (New-RawDirectory $fixture (New-RunRecord) -Missed @{ 'a-hwnd' = 3 } -NotComposedCase 'b-composition')
    Assert-Equal $false $receipt['judged'] 'not judged'
    Assert-Equal 'not judged, rebuilt from raw reports' $receipt['label'] 'label'
    Assert-Equal 1 @($receipt['notJudgedReasons']).Count "one reason: $(@($receipt['notJudgedReasons']) -join '; ')"
    Assert-True (@($receipt['notJudgedReasons'])[0] -like '1 window runs were not composed at 120 Hz*') 'the reason names the run not composed'
    Assert-Equal $false $receipt['zeroMissedFramesInEveryRun']['a-hwnd'] 'a-hwnd missed frames'
    Assert-Equal $true $receipt['zeroMissedFramesInEveryRun']['b-hwnd'] 'b-hwnd held zero'
    $run = @($receipt['windowRuns'] | Where-Object { $_['case'] -eq 'b-composition' })[0]
    Assert-True (-not $run['composed'] -and @($run['notComposedReasons'])[0] -like 'compositor clock 60*') 'the run carries its reason'
}

Invoke-FixtureCase 'a dry run is not judged and lists the dry run and its refusals' {
    param($fixture)
    $receipt = Invoke-Summary (New-RawDirectory $fixture (New-RunRecord 'dry run' @('the High performance power scheme (active: Balanced; this script never switches it)')))
    Assert-Equal $false $receipt['judged'] 'not judged'
    Assert-Equal 'not judged, rebuilt from raw reports' $receipt['label'] 'label'
    Assert-Equal 2 @($receipt['notJudgedReasons']).Count "two reasons: $(@($receipt['notJudgedReasons']) -join '; ')"
    Assert-Equal 'dry run' @($receipt['notJudgedReasons'])[0] 'the dry run first'
    Assert-True (@($receipt['notJudgedReasons'])[1] -like 'the High performance power scheme*') 'then the refusal'
    foreach ($case in $cases) { Assert-Equal $true $receipt['zeroMissedFramesInEveryRun'][$case] "$case held zero missed frames" }
}

Invoke-FixtureCase 'a raw directory without the run record is never judged' {
    param($fixture)
    $receipt = Invoke-Summary (New-RawDirectory $fixture $null)
    Assert-Equal $false $receipt['judged'] 'not judged'
    Assert-Equal 'not judged, rebuilt from raw reports' $receipt['label'] 'label'
    Assert-True (@($receipt['notJudgedReasons'] | Where-Object { $_ -like 'no run record*' }).Count -eq 1) "the missing record is named: $(@($receipt['notJudgedReasons']) -join '; ')"
}

Invoke-FixtureCase 'a judged run that stopped before its last report is not judged' {
    param($fixture)
    $raw = New-RawDirectory $fixture (New-RunRecord)
    Remove-Item -LiteralPath (Join-Path $raw 'window-c-composition-fx9-round1.json')
    $receipt = Invoke-Summary $raw
    Assert-Equal $false $receipt['judged'] 'not judged'
    Assert-Contains @($receipt['notJudgedReasons']) '4 of 5 window runs of the fx9 step' 'the missing run is named'
}

Invoke-FixtureCase 'reports that counted missed frames from a sample before the grid phase are not judged' {
    param($fixture)
    $raw = New-RawDirectory $fixture (New-RunRecord)
    $path = Join-Path $raw 'window-a-hwnd-fx9-round1.json'
    $report = Get-FixtureJson $raw 'window-a-hwnd-fx9-round1.json'
    $report.Remove('missedFramesMethod')
    Set-FixtureJson $raw (Split-Path -Leaf $path) $report
    $receipt = Invoke-Summary $raw
    Assert-Equal $false $receipt['judged'] 'not judged'
    Assert-True (@($receipt['notJudgedReasons'] | Where-Object { $_ -like '1 window runs counted missed frames from a sample before the grid phase*' }).Count -eq 1) "the old method is named: $(@($receipt['notJudgedReasons']) -join '; ')"
    Assert-True ($receipt['measured']['missedFrames'] -like '*dxui-w010-missed-v2*') 'the receipt states the method'
}

Invoke-FixtureCase 'a rebuilt receipt never overwrites an existing one' {
    param($fixture)
    $raw = New-RawDirectory $fixture (New-RunRecord)
    $null = Invoke-Summary $raw
    Assert-Throws { Invoke-Summary $raw } 'the second rebuild refuses'
}

Invoke-FixtureCase 'a judged on-screen run says so in the receipt and in every window run, and is judged' {
    param($fixture)
    $receipt = Invoke-Summary (New-RawDirectory $fixture (New-RunRecord 'judged' @() (New-OnScreenExtra)))
    Assert-Equal $true $receipt['judged'] "judged: $(@($receipt['notJudgedReasons']) -join '; ')"
    Assert-Equal 'on-screen' $receipt['placement'] 'the receipt names the placement'
    Assert-Equal 'on-screen' @($receipt['windowRuns'])[0]['placement'] 'the window run names the placement'
    Assert-Equal $true $receipt['foreground']['unchanged'] 'the foreground proof is carried'
    Assert-True ($receipt['window'] -like '*non-activating*120 Hz monitor*') "the window sentence is true for the placement: $($receipt['window'])"
    Assert-True ($receipt['window'] -notlike '*off every monitor*') 'the window sentence does not claim the off-screen placement'
}

Invoke-FixtureCase 'a record without an on-screen placement still says off-screen' {
    param($fixture)
    $receipt = Invoke-Summary (New-RawDirectory $fixture (New-RunRecord))
    Assert-Equal 'off-screen' $receipt['placement'] 'the placement of an older record'
    Assert-True ($receipt['window'] -like '*off every monitor*') 'the old sentence'
}

Invoke-FixtureCase 'a window run during which the user gave input makes the receipt not judged' {
    param($fixture)
    $receipt = Invoke-Summary (New-RawDirectory $fixture (New-RunRecord 'judged' @() (New-OnScreenExtra)) -UserInputCase 'b-hwnd')
    Assert-Equal $false $receipt['judged'] 'not judged'
    Assert-True (@($receipt['notJudgedReasons'] | Where-Object { $_ -like '1 window runs had user input during the run*' }).Count -eq 1) "the input is named: $(@($receipt['notJudgedReasons']) -join '; ')"
    $run = @($receipt['windowRuns'] | Where-Object { $_['case'] -eq 'b-hwnd' })[0]
    Assert-Equal $true $run['userInputDuringRun'] 'the run carries the mark'
}

Invoke-FixtureCase 'a foreground window that changed during the runs makes the receipt not judged' {
    param($fixture)
    $receipt = Invoke-Summary (New-RawDirectory $fixture (New-RunRecord 'judged' @() (New-OnScreenExtra $false)))
    Assert-Equal $false $receipt['judged'] 'not judged'
    Assert-True (@($receipt['notJudgedReasons'] | Where-Object { $_ -like 'the foreground window changed*' }).Count -eq 1) "the focus change is named: $(@($receipt['notJudgedReasons']) -join '; ')"
}

Invoke-FixtureCase 'an on-screen run whose record lacks the foreground proof is not judged' {
    param($fixture)
    $extra = New-OnScreenExtra; $extra.Remove('foreground')
    $receipt = Invoke-Summary (New-RawDirectory $fixture (New-RunRecord 'judged' @() $extra))
    Assert-Equal $false $receipt['judged'] 'not judged'
    Assert-True (@($receipt['notJudgedReasons'] | Where-Object { $_ -like 'the foreground window was not recorded*' }).Count -eq 1) "the missing proof is named: $(@($receipt['notJudgedReasons']) -join '; ')"
}

Invoke-FixtureCase 'an on-screen run started while the user is active refuses before it creates anything' {
    param($fixture)
    $output = Join-Path $fixture 'refused-output'
    $message = ''
    try { & $runner -DryRun -SkipBuild -OnScreen -Runs 1 -Frames 600 -SkipPixels -SkipLargeStep -SkipEmbedded -LastInputIdleSecondsForTest 5 -OutputDirectory $output 6>$null | Out-Null }
    catch { $message = $_.Exception.Message }
    Assert-True ($message -like '*input*within the last 10 minutes*') "the refusal says the user was active: <$message>"
    Assert-True ($message -like '*-OnScreenNow*') 'the refusal names the way past it'
    Assert-True (-not (Test-Path -LiteralPath $output)) 'nothing was written'
}

Invoke-FixtureCase 'the script text no longer says nothing appears on screen and names the placement rules' {
    param($fixture)
    $text = [IO.File]::ReadAllText($runner)
    Assert-True ($text -notmatch 'nothing appears on screen') 'the false sentence is gone'
    foreach ($needle in @('-OnScreen', '-OnScreenNow', '-IdleMinutes', 'GetLastInputInfo', 'compositor runs')) { Assert-True ($text.Contains($needle)) "the script mentions $needle" }
}

Complete-TestRun 'Test-ScrollPrototypeReceipt'
