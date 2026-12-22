<# .SYNOPSIS Proves the motion-core scan (Tools/MotionCore.psm1; performance and motion plan W5.4, gate "0 transition fields or EvaluateEasing
calls outside the motion core"): outside the core files, src and include hold no call of EvaluateEasing and no transition field
(a duration constant, a transition member, a duration setter or an animation-progress getter) except what Tools/MotionCoreAllowList.json
names with a reason; an allow-list entry that matches nothing is stale, so the list can only shrink. The same rule for W5.14, gate
"0 direct reads outside the policy": a member access of reducedMotion or reducedMotionForm outside the motion policy's own files is
a hit of kind R, and each allow-list entry of that kind names the exact number of accesses its function holds. #>
[CmdletBinding()] param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
Import-Module (Join-Path $root 'Tools/MotionCore.psm1') -Force
Import-Module (Join-Path $PSScriptRoot 'TestSupport.psm1') -Force

function Hits([string] $Text, [string] $Path = 'src/Controls/Probe.cpp') { , @(Find-MotionCoreHitsInText $Path $Text) }
function Entry([string] $File, [string] $Symbol, [string] $Identifier, [string] $Kind, [string] $Reason = 'later slice: Probe state change', [int] $Count = 1) {
    $entry = [pscustomobject]@{ file = $File; symbol = $Symbol; identifier = $Identifier; kind = $Kind; reason = $Reason }
    if ($Kind -ceq 'R') { $entry | Add-Member -NotePropertyName count -NotePropertyValue $Count }
    $entry
}
function Findings([object[]] $Hits, [object[]] $AllowList) { , @(Get-MotionCoreFindings -Hits $Hits -AllowList $AllowList) }

function ReducedMotionHits([string] $Text, [string] $Path = 'src/Controls/Probe.cpp') { , @(Find-ReducedMotionHitsInText $Path $Text) }
$routed = 'routed through the policy in a later change of W5.14'

$easingCall = @'
void Widget::Tick(uint64_t nowMs)
{
    const float eased = EvaluateEasing(EasingCurve::PointToPoint, t);
}
'@

Invoke-TestCase 'a call of EvaluateEasing is found with its file, class and identifier' {
    $hits = Hits $easingCall
    Assert-Equal 1 $hits.Count 'one hit'
    Assert-Equal 'src/Controls/Probe.cpp|Widget|EvaluateEasing|E' ('{0}|{1}|{2}|{3}' -f $hits[0].Path, $hits[0].Symbol, $hits[0].Identifier, $hits[0].Kind) 'file, symbol, identifier and kind'
    Assert-Equal 1 (Hits "float v = DxUi::EvaluateEasing (curve, t);").Count 'a qualified call with a space'
    Assert-Equal 1 (Hits "float v = EvaluateEasing`r`n    (curve, t);").Count 'a call split across lines'
    $free = Hits "[[nodiscard]] float EvaluateEasing(EasingCurve curve, float t) noexcept;`n"
    Assert-Equal 'EvaluateEasing' $free[0].Symbol 'a declaration at file scope is its own symbol'
}

Invoke-TestCase 'a call in a comment, a string or a longer identifier is not found' {
    foreach ($clean in @(
            '// const float eased = EvaluateEasing(curve, t);',
            "/* EvaluateEasing(curve, t) */",
            "/* a`n   EvaluateEasing(curve, t) b */",
            'Debug::Log(L"EvaluateEasing(curve, t)");',
            'const char* text = R"x(EvaluateEasing(a, b))x";',
            'const float v = MyEvaluateEasing(curve, t) + EvaluateEasingTable(1);',
            'const auto name = EvaluateEasing;')) {
        Assert-Equal 0 (Hits $clean).Count "no hit for: $clean"
    }
}

Invoke-TestCase 'every shape of a transition field is found' {
    $cases = @(
        @('static constexpr uint64_t kPanelFadeDurationMs = 120u;', 'kPanelFadeDurationMs'),
        @('constexpr uint64_t kRowSlideMs = 90u;', 'kRowSlideMs'),
        @('constexpr double kSpinnerFrameDurationMs = 80.0;', 'kSpinnerFrameDurationMs'),
        @('constexpr uint64_t kCaretBlinkTimeMs = 530u;', 'kCaretBlinkTimeMs'),
        @('uint64_t _hoverTransitionStartMs = 0u;', '_hoverTransitionStartMs'),
        @('float _animationFrom = 0.0f;', '_animationFrom'),
        @('float _transitionTo = 1.0f;', '_transitionTo'),
        @('std::optional<TreeExpansionAnimationState> _treeExpansionAnimation;', '_treeExpansionAnimation'),
        @('float _sortAnimationProgress = 0.0f;', '_sortAnimationProgress'),
        @('void SetTransitionDuration(uint64_t durationMs) noexcept;', 'SetTransitionDuration'),
        @('void SetFadeAnimationDuration(uint64_t durationMs) noexcept;', 'SetFadeAnimationDuration'),
        @('void SetSliderAnimationTarget(float value) noexcept;', 'SetSliderAnimationTarget'),
        @('[[nodiscard]] float DebugGetHoverAnimationProgress() const noexcept;', 'DebugGetHoverAnimationProgress'),
        @('[[nodiscard]] float DebugGetSelectionTransitionProgress() const noexcept;', 'DebugGetSelectionTransitionProgress'))
    foreach ($case in $cases) {
        $hits = Hits $case[0]
        Assert-Equal 1 $hits.Count "one hit for: $($case[0])"
        Assert-Equal $case[1] $hits[0].Identifier "the identifier of: $($case[0])"
        Assert-Equal 'T' $hits[0].Kind "kind T for: $($case[0])"
    }
}

Invoke-TestCase 'clocks, brushes, keys, delays and longer words are not transition fields' {
    foreach ($clean in @(
            'uint64_t GetAnimationTickMs() const noexcept;',
            'uint64_t _lastSuppliedAnimationTickMs = 0u;',
            'uint32_t _framesWithoutTransitionBrush = 0u;',
            'uint64_t _animationTimelineMs = 0u;',
            'AnimationClock _animationClockForTest;',
            'uint64_t _animationSubscriptionId = 0u;',
            'bool _animationSuspendedWhileHidden = false;',
            'bool _animationPaused = false;',
            'ID2D1SolidColorBrush* GetTransitionBrush(const D2D1_COLOR_F& color) const;',
            'std::wstring _connectedAnimationKey;',
            'void SetConnectedAnimationKey(std::wstring key);',
            'void SetAnimationPaused(bool paused) noexcept;',
            'constexpr uint64_t kTooltipMinShowDelayMs = 500u;',
            'constexpr uint64_t kTypeaheadResetMs = 1000u;',
            'float _hoverProgress = 0.0f;',
            '// uint64_t _hoverTransitionStartMs = 0u;',
            'Debug::Log(L"kPanelFadeDurationMs _treeExpansionAnimation");')) {
        Assert-Equal 0 (Hits $clean).Count "no hit for: $clean"
    }
}

Invoke-TestCase 'the symbol is the class of the enclosing definition, the class of a header member, or the constant itself' {
    $source = @'
namespace DxUi
{
namespace
{
constexpr uint64_t kGlowSlideDurationMs = 60u;

float Helper(float t)
{
    return EvaluateEasing(EasingCurve::Linear, t);
}
} // namespace

void Grid::Impl::Tick(uint64_t nowMs)
{
    _sortGlyphTransition.start = nowMs;
}

void Grid::Paint(ControlHost& host) const
{
    const float p = _sortGlyphTransition.progress;
    const float q = EvaluateEasing(EasingCurve::Linear, p);
}
} // namespace DxUi
'@
    $hits = Hits $source
    $keys = @($hits | ForEach-Object { '{0}|{1}' -f $_.Symbol, $_.Identifier })
    Assert-Contains $keys 'kGlowSlideDurationMs|kGlowSlideDurationMs' 'a constant is its own symbol'
    Assert-Contains $keys 'Helper|EvaluateEasing' 'a free function is its own symbol'
    Assert-Contains $keys 'Grid::Impl|_sortGlyphTransition' 'a nested class'
    Assert-Contains $keys 'Grid|_sortGlyphTransition' 'a class'
    Assert-Contains $keys 'Grid|EvaluateEasing' 'a call after a member read'
    Assert-Equal 5 $hits.Count 'the same identifier twice in one symbol is one hit'

    $header = @'
namespace DxUi
{
class Tree final : public Control
{
public:
    void SetTransitionDuration(uint64_t durationMs) noexcept;

private:
    static constexpr uint64_t _treeExpanderAnimationDurationMs = 240u;
    struct State
    {
        uint64_t _startTransition = 0;
    } _state;
};
} // namespace DxUi
'@
    $headerHits = Hits $header 'include/DxUi/Probe.h'
    $keys = @($headerHits | ForEach-Object { '{0}|{1}' -f $_.Symbol, $_.Identifier })
    Assert-Contains $keys 'Tree|SetTransitionDuration' 'a public member'
    Assert-Contains $keys 'Tree|_treeExpanderAnimationDurationMs' 'a private constant member'
    Assert-Contains $keys 'Tree|_startTransition' 'a member of a nested struct'
}

Invoke-FixtureCase 'a motion core file is skipped and any other file with the same text is scanned' {
    param($fixture)
    foreach ($core in (Get-MotionCoreFiles).Keys) {
        $path = Join-Path $fixture $core
        New-Item -ItemType Directory -Force -Path ([IO.Path]::GetDirectoryName($path)) | Out-Null
        [IO.File]::WriteAllText($path, "float Spring::Value() { return EvaluateEasing(curve, t); }`nuint64_t _heldTransitionStartMs = 0u;`n")
    }
    Assert-Equal 0 @(Find-MotionCoreHits -Root $fixture).Count 'every core file is skipped'
    New-Item -ItemType Directory -Force -Path (Join-Path $fixture 'src/Controls') | Out-Null
    $other = Join-Path $fixture 'src/Controls/DxUi.Other.cpp'
    [IO.File]::WriteAllText($other, "float Other::Tick() { return EvaluateEasing(curve, t); }`n")
    $hits = @(Find-MotionCoreHits -Root $fixture)
    Assert-Equal 1 $hits.Count 'a file outside the core is scanned'
    Assert-Equal 'src/Controls/DxUi.Other.cpp|Other|EvaluateEasing' ('{0}|{1}|{2}' -f $hits[0].Path, $hits[0].Symbol, $hits[0].Identifier) 'its hit'
    New-Item -ItemType Directory -Force -Path (Join-Path $fixture 'include/DxUi') | Out-Null
    [IO.File]::WriteAllText((Join-Path $fixture 'include/DxUi/Public.h'), "class Public`n{`n    void SetTransitionDuration(uint64_t ms);`n};`n")
    Assert-Equal 2 @(Find-MotionCoreHits -Root $fixture).Count 'include is scanned too'
}

Invoke-TestCase 'the motion core files each name a reason and exist in the repository' {
    $core = Get-MotionCoreFiles
    Assert-True ($core.Count -ge 4) 'the core list is not empty'
    foreach ($entry in $core.GetEnumerator()) {
        Assert-True (-not [string]::IsNullOrWhiteSpace([string] $entry.Value)) "a reason for $($entry.Key)"
        Assert-True (Test-Path -LiteralPath (Join-Path $root $entry.Key) -PathType Leaf) "$($entry.Key) exists"
    }
}

Invoke-TestCase 'an allow-listed hit is accepted and a hit that is not on the list fails with its file, symbol and identifier' {
    $hits = Hits $easingCall
    Assert-Equal 0 (Findings $hits @((Entry 'src/Controls/Probe.cpp' 'Widget' 'EvaluateEasing' 'E'))).Count 'a listed hit passes'
    $findings = Findings $hits @()
    Assert-Equal 1 $findings.Count 'an unlisted hit is one finding'
    foreach ($part in 'src/Controls/Probe.cpp', 'Widget', 'EvaluateEasing') {
        Assert-True ($findings[0].Contains($part)) "the message names $part : $($findings[0])"
    }
    $other = Findings $hits @((Entry 'src/Controls/Probe.cpp' 'Gadget' 'EvaluateEasing' 'E'), (Entry 'src/Controls/Other.cpp' 'Widget' 'EvaluateEasing' 'E'), (Entry 'src/Controls/Probe.cpp' 'Widget' 'EvaluateEasing' 'T'))
    Assert-True (@($other | Where-Object { $_ -like '*Widget*EvaluateEasing*not on the allow list*' }).Count -eq 1) 'an entry for another file, symbol or kind does not allow it'
}

Invoke-TestCase 'an allow-list entry that matches nothing fails as stale' {
    $hits = Hits $easingCall
    $findings = Findings $hits @((Entry 'src/Controls/Probe.cpp' 'Widget' 'EvaluateEasing' 'E'), (Entry 'src/Controls/Gone.cpp' 'Gone' 'kGoneFadeMs' 'T'))
    Assert-Equal 1 $findings.Count 'one finding'
    Assert-True ($findings[0] -like '*stale*' -and $findings[0].Contains('src/Controls/Gone.cpp') -and $findings[0].Contains('Gone') -and $findings[0].Contains('kGoneFadeMs')) $findings[0]
    Assert-Equal 0 (Findings @() @()).Count 'no hit and no entry is clean'
}

Invoke-TestCase 'an allow-list entry needs a kind, a reason of one of the three forms and appears once' {
    $hits = Hits $easingCall
    $good = Entry 'src/Controls/Probe.cpp' 'Widget' 'EvaluateEasing' 'E'
    foreach ($reason in 'later slice: Grid sort glyph', 'kept public member: returns the target', 'not a transition: a delay before a submenu opens') {
        Assert-Equal 0 (Findings $hits @((Entry 'src/Controls/Probe.cpp' 'Widget' 'EvaluateEasing' 'E' $reason))).Count "accepted: $reason"
    }
    foreach ($reason in '', ' ', 'later slice:', 'because', 'later slice Grid sort glyph', 'kept public member:   ') {
        $findings = Findings $hits @((Entry 'src/Controls/Probe.cpp' 'Widget' 'EvaluateEasing' 'E' $reason))
        Assert-True (@($findings | Where-Object { $_ -like '*reason*' }).Count -ge 1) "refused reason '$reason'"
    }
    $badKind = Findings $hits @((Entry 'src/Controls/Probe.cpp' 'Widget' 'EvaluateEasing' 'X'))
    Assert-True (@($badKind | Where-Object { $_ -like '*kind*' }).Count -ge 1) 'an unknown kind'
    $twice = Findings $hits @($good, $good)
    Assert-True (@($twice | Where-Object { $_ -like '*twice*' }).Count -eq 1) 'a duplicate entry'
}

Invoke-TestCase 'the repository holds no call of EvaluateEasing and no transition field outside the motion core except the reviewed allow list' {
    $allowPath = Join-Path $root 'Tools/MotionCoreAllowList.json'
    Assert-True (Test-Path -LiteralPath $allowPath) 'the allow list exists'
    $findings = Get-MotionCoreFindings -Hits @(Find-MotionCoreHits -Root $root) -AllowList @(Read-MotionCoreAllowList -Path $allowPath) -Root $root
    Assert-Equal 0 @($findings).Count ("`n" + (@($findings) -join "`n"))
}

Invoke-TestCase 'a read of reducedMotion is found with its file and function, however it is written' {
    $hits = ReducedMotionHits "void Widget::Tick(ControlHost& host)`n{`n    if (host.GetTheme().reducedMotion)`n        return;`n}`n"
    Assert-Equal 1 $hits.Count 'one hit'
    Assert-Equal 'src/Controls/Probe.cpp|Widget::Tick|reducedMotion|R|False|1' ('{0}|{1}|{2}|{3}|{4}|{5}' -f $hits[0].Path, $hits[0].Symbol, $hits[0].Identifier, $hits[0].Kind, $hits[0].Write, $hits[0].Count) 'the hit'
    foreach ($read in @(
            'if (theme->reducedMotion)',
            'if (_palette.reducedMotion == other)',
            'if (_palette . reducedMotion != other)',
            "return theme.`r`n    reducedMotion;",
            'MotionPolicy{host.GetTheme().reducedMotion}',
            'theme.reducedMotion |= other;')) {
        $hits = ReducedMotionHits $read
        Assert-Equal 1 $hits.Count "one hit for: $read"
        Assert-True (-not $hits[0].Write) "a read: $read"
    }
}

Invoke-TestCase 'comments, strings, declarations, parameters and other names are no reads of reducedMotion' {
    foreach ($clean in @(
            '// theme.reducedMotion selects Remove',
            "/* a`n   theme->reducedMotion b */",
            'Debug::Log(L"theme.reducedMotion");',
            'const char* text = R"x(theme.reducedMotion)x";',
            'bool reducedMotion = false;',
            'void SetReducedMotion(bool reducedMotion) noexcept;',
            'const bool reducedMotionChanged = false;',
            'state._reducedMotion = true;')) {
        Assert-Equal 0 (ReducedMotionHits $clean).Count "no hit for: $clean"
    }
}

Invoke-TestCase 'a write of reducedMotion is a hit marked as a write, and a function that also reads it is a read' {
    foreach ($write in 'theme.reducedMotion = reduced;', "theme->reducedMotion`n    = reduced;", 'const Options options{.reducedMotion = true};') {
        $hits = ReducedMotionHits $write
        Assert-Equal 1 $hits.Count "one hit for: $write"
        Assert-True $hits[0].Write "a write: $write"
    }
    $mixed = ReducedMotionHits "void Widget::Set(bool value)`n{`n    theme.reducedMotion = value;`n    Use(theme.reducedMotion);`n}`n"
    Assert-Equal 1 $mixed.Count 'one function is one hit'
    Assert-True (-not $mixed[0].Write) 'and a read, so a reason "write" cannot hide it'
    Assert-Equal 2 $mixed[0].Count 'with both places counted'
}

Invoke-TestCase 'the hits of reducedMotion are told apart by function, not by class' {
    $hits = ReducedMotionHits "bool Widget::Tick()`n{`n    return theme.reducedMotion;`n}`n`nvoid Widget::Paint()`n{`n    Use(theme.reducedMotion);`n}`n"
    Assert-Equal 'Widget::Tick,Widget::Paint' (@($hits | ForEach-Object Symbol) -join ',') 'a new read in another function of a listed class is a new hit'
}

Invoke-FixtureCase 'reducedMotion is free in the policy files and scanned in every other file, the motion core included' {
    param($fixture)
    $text = "bool Probe(const ThemePalette& theme)`n{`n    return theme.reducedMotion;`n}`n"
    $policy = @((Get-MotionPolicyFiles).Keys)
    Assert-Equal 'include/DxUi/FrameRuntime.h,src/Controls/DxUi.MotionPolicy.h,src/Foundation/FrameRuntime.cpp' (@($policy | Sort-Object) -join ',') 'the policy files'
    foreach ($file in $policy) {
        $path = Join-Path $fixture $file
        New-Item -ItemType Directory -Force -Path ([IO.Path]::GetDirectoryName($path)) | Out-Null
        [IO.File]::WriteAllText($path, $text)
    }
    Assert-Equal 0 @(Find-MotionCoreHits -Root $fixture).Count 'a read in a policy file is no hit'
    foreach ($file in 'src/Controls/DxUi.ScrollMotion.cpp', 'src/Controls/DxUi.Other.cpp') {
        [IO.File]::WriteAllText((Join-Path $fixture $file), $text)
    }
    $hits = @(Find-MotionCoreHits -Root $fixture)
    Assert-Equal 'src/Controls/DxUi.Other.cpp|Probe|R,src/Controls/DxUi.ScrollMotion.cpp|Probe|R' (@($hits | ForEach-Object { '{0}|{1}|{2}' -f $_.Path, $_.Symbol, $_.Kind }) -join ',') 'a motion core file is scanned as any other'
}

Invoke-TestCase 'a read of reducedMotion needs an entry with a reason that fits it, and an entry without its hit is stale' {
    $read = ReducedMotionHits "void Widget::Tick()`n{`n    Use(theme.reducedMotion);`n}`n"
    $write = ReducedMotionHits "void Widget::Tick()`n{`n    theme.reducedMotion = true;`n}`n"
    $file = 'src/Controls/Probe.cpp'
    Assert-Equal 0 (Findings $read @((Entry $file 'Widget::Tick' 'reducedMotion' 'R' $routed))).Count 'an allowed read passes'
    Assert-Equal 0 (Findings $write @((Entry $file 'Widget::Tick' 'reducedMotion' 'R' 'write: a test seam'))).Count 'an allowed write passes'
    $unlisted = Findings $read @()
    Assert-True ($unlisted.Count -eq 1 -and $unlisted[0] -like '*Widget::Tick*reducedMotion*outside the motion policy and not on the allow list*') "an unlisted read fails: $unlisted"
    foreach ($case in @(@($read, 'write: a test seam'), @($write, $routed))) {
        $findings = Findings $case[0] @((Entry $file 'Widget::Tick' 'reducedMotion' 'R' $case[1]))
        Assert-True ($findings.Count -eq 1 -and $findings[0] -like '*reason*') "refused: '$($case[1])' for the other access: $findings"
    }
    foreach ($reason in '', 'write:', 'later slice: Grid', 'because') {
        Assert-True (@(Findings $read @((Entry $file 'Widget::Tick' 'reducedMotion' 'R' $reason)) | ForEach-Object { $_ } | Where-Object { $_ -like '*reason*' }).Count -ge 1) "refused reason '$reason'"
    }
    $stale = Findings @() @((Entry $file 'Widget::Tick' 'reducedMotion' 'R' $routed))
    Assert-True ($stale.Count -eq 1 -and $stale[0] -like '*Widget::Tick*stale*') "a stale entry fails: $stale"
}

Invoke-TestCase 'the repository reads reducedMotion outside the policy only where the allow list names it' {
    foreach ($entry in (Get-MotionPolicyFiles).GetEnumerator()) {
        Assert-True (-not [string]::IsNullOrWhiteSpace([string] $entry.Value)) "a reason for $($entry.Key)"
        Assert-True (Test-Path -LiteralPath (Join-Path $root $entry.Key) -PathType Leaf) "$($entry.Key) exists"
    }
    $hits = @(Find-MotionCoreHits -Root $root | Where-Object Kind -CEQ 'R')
    $allow = @(Read-MotionCoreAllowList -Path (Join-Path $root 'Tools/MotionCoreAllowList.json') | Where-Object kind -CEQ 'R')
    $findings = Get-MotionCoreFindings -Hits $hits -AllowList $allow
    Assert-Equal 0 @($findings).Count ("`n" + (@($findings) -join "`n"))
    $writes = @($hits | Where-Object Write).Count
    $places = [int] ($hits | Measure-Object -Property Count -Sum).Sum
    Write-Host "Allowed hits of reducedMotion outside the motion policy (kind R): $($hits.Count) functions ($($hits.Count - $writes) read, $writes only write), $places places."
}

Invoke-TestCase 'a second read added to an allowed function is a finding' {
    $hits = ReducedMotionHits "void Widget::Tick()`n{`n    Use(theme.reducedMotion);`n    Use(theme.reducedMotion);`n}`n"
    $findings = Findings $hits @((Entry 'src/Controls/Probe.cpp' 'Widget::Tick' 'reducedMotion' 'R' $routed 1))
    Assert-Equal 1 $findings.Count "one finding: $findings"
    foreach ($part in 'src/Controls/Probe.cpp', 'Widget::Tick', 'allows 1', 'finds 2', 'count is their sum') {
        Assert-True ($findings[0].Contains($part)) "the message names '$part': $($findings[0])"
    }
}

Invoke-TestCase 'a read removed from an allowed function is a finding that says the list is stale' {
    $hits = ReducedMotionHits "void Widget::Tick()`n{`n    Use(theme.reducedMotion);`n}`n"
    $entry = Entry 'src/Controls/Probe.cpp' 'Widget::Tick' 'reducedMotion' 'R' $routed 2
    $findings = Findings $hits @($entry)
    Assert-Equal 1 $findings.Count "one finding: $findings"
    foreach ($part in 'src/Controls/Probe.cpp', 'Widget::Tick', 'allows 2', 'finds 1', 'stale', 'lower the count to 1') {
        Assert-True ($findings[0].Contains($part)) "the message names '$part': $($findings[0])"
    }
    $gone = Findings @() @($entry)
    Assert-True ($gone.Count -eq 1 -and $gone[0] -like '*Widget::Tick*stale*remove the entry*') "no access left: $gone"
}

Invoke-TestCase 'a read inside a function template is given to that function, not to the function before it' {
    $before = "bool Before()`n{`n    return false;`n}`n`n"
    $body = "`n{`n    return theme.reducedMotion;`n}`n"
    $cases = @(
        @('template <typename T> bool Calm(const T& theme)', 'Calm'),
        @("template <typename T>`nbool Calm(const T& theme)", 'Calm'),
        @('template <typename T, bool Wide = (sizeof(T) > 4)> [[nodiscard]] bool Calm(const T& theme) noexcept', 'Calm'),
        @('template <typename T, typename U = std::vector<std::pair<T, T>>> bool Calm(const T& theme)', 'Calm'),
        @('template <typename T> requires std::is_class_v<T> bool Calm(const T& theme)', 'Calm'),
        @("template <typename T>`nrequires (sizeof(T) > 1) && std::is_class_v<T>`nbool Calm(const T& theme)", 'Calm'),
        @("template <typename T>`nrequires requires(T value) { value.reducedMotionTest(); }`nbool Calm(const T& theme)", 'Calm'),
        @("template <typename T>`nbool Calm(const T& theme)`nrequires (sizeof(T) > 1)", 'Calm'),
        @('template <> bool Calm<ThemePalette>(const ThemePalette& theme)', 'Calm'),
        @("template <typename T>`nbool Holder<T>::Calm() const", 'Holder::Calm'),
        @('template <typename T> template <typename U> bool Holder<T>::Calm(const U& theme) const', 'Holder::Calm'))
    foreach ($case in $cases) {
        $hits = ReducedMotionHits ($before + $case[0] + $body)
        Assert-Equal 1 $hits.Count "one hit for: $($case[0])"
        Assert-Equal $case[1] $hits[0].Symbol "the function of: $($case[0])"
    }
    $oneLine = ReducedMotionHits ($before + "template <typename T> bool Calm(const T& theme) { return theme.reducedMotion; }`n")
    Assert-Equal 'Calm' $oneLine[0].Symbol 'a definition on one line'
}

Invoke-TestCase 'a read of reducedMotionForm is a hit, allowed apart from reducedMotion' {
    $hits = ReducedMotionHits "void Widget::Tick()`n{`n    Use(theme.reducedMotion, theme->reducedMotionForm);`n}`n"
    Assert-Equal 'reducedMotion:1,reducedMotionForm:1' (@($hits | ForEach-Object { '{0}:{1}' -f $_.Identifier, $_.Count }) -join ',') 'one hit for each identifier'
    $findings = Findings $hits @((Entry 'src/Controls/Probe.cpp' 'Widget::Tick' 'reducedMotion' 'R' $routed))
    Assert-True ($findings.Count -eq 1 -and $findings[0] -like '*reducedMotionForm (R)*not on the allow list*') "the form needs its own entry: $findings"
    $write = ReducedMotionHits 'theme.reducedMotionForm = MotionMode::Reduce;'
    Assert-True ($write.Count -eq 1 -and $write[0].Write) 'a write of the form is marked as one'
    Assert-Equal 0 (ReducedMotionHits 'MotionMode reducedMotionForm = MotionMode::Remove; theme.reducedMotionFormer = 1;').Count 'a declaration and a longer name are no access'
}

Invoke-TestCase 'a read through a qualified name is a hit' {
    foreach ($read in 'Use(theme.ThemePalette::reducedMotion);', 'Use(theme->DxUi::ThemePalette::reducedMotionForm);') {
        Assert-Equal 1 (ReducedMotionHits $read).Count "one hit for: $read"
    }
}

Invoke-TestCase 'the accesses of two overloads of one name are summed against one entry' {
    $hits = ReducedMotionHits "void Widget::Set(bool value)`n{`n    Use(theme.reducedMotion);`n}`n`nvoid Widget::Set(int value)`n{`n    Use(theme.reducedMotion);`n}`n"
    Assert-Equal 1 $hits.Count 'one hit'
    Assert-Equal 2 $hits[0].Count 'with both accesses'
    $file = 'src/Controls/Probe.cpp'
    Assert-Equal 0 (Findings $hits @((Entry $file 'Widget::Set' 'reducedMotion' 'R' $routed 2))).Count 'the sum is allowed'
    $findings = Findings $hits @((Entry $file 'Widget::Set' 'reducedMotion' 'R' $routed 1))
    Assert-True ($findings.Count -eq 1 -and $findings[0] -like '*Widget::Set*count is their sum*') "one too few allowed: $findings"
}

Invoke-FixtureCase 'the shape of the allow list is checked when it is read, and each error names the entry and the field' {
    param($fixture)
    $path = Join-Path $fixture 'allow.json'
    function ReadError([string] $Json) {
        [IO.File]::WriteAllText($path, $Json)
        try { $null = @(Read-MotionCoreAllowList -Path $path); 'accepted' } catch { $_.Exception.Message }
    }
    $good = '{"file":"src/a.cpp","symbol":"A::B","identifier":"reducedMotion","kind":"R","reason":"write: a seam","count":1}'
    Assert-Equal 'accepted' (ReadError "{`"entries`":[$good]}") 'a good list'
    Assert-Equal 'accepted' (ReadError '{"entries":[]}') 'an empty list'
    $cases = @(
        @('{}', @('entries')),
        @('[]', @('entries')),
        @('{"entries":{}}', @('entries', 'array')),
        @('{"entries":["x"]}', @('entry 1', 'object')),
        @(('{"entries":[' + $good.Replace(',"reason":"write: a seam"', '') + ']}'), @('entry 1', 'A::B', "'reason'")),
        @(('{"entries":[' + $good.Replace('write: a seam', ' ') + ']}'), @('entry 1', "'reason'")),
        @(('{"entries":[' + $good.Replace('"file":"src/a.cpp",', '') + ']}'), @('entry 1', "'file'")),
        @(('{"entries":[' + $good.Replace('"symbol":"A::B",', '') + ']}'), @('entry 1', "'symbol'")),
        @(('{"entries":[' + $good.Replace('"identifier":"reducedMotion",', '') + ']}'), @('entry 1', "'identifier'")),
        @(('{"entries":[' + $good.Replace(',"count":1', '') + ']}'), @('entry 1', 'A::B', "'count'")),
        @(('{"entries":[' + $good.Replace('"count":1', '"count":0') + ']}'), @('entry 1', "'count'")),
        @(('{"entries":[' + $good.Replace('"count":1', '"count":"1"') + ']}'), @('entry 1', "'count'")),
        @(('{"entries":[' + $good.Replace('"count":1', '"count":1.5') + ']}'), @('entry 1', "'count'")),
        @(('{"entries":[' + $good.Replace('"kind":"R"', '"kind":"r"') + ']}'), @('entry 1', "'kind'")),
        @("{`"entries`":[$good,$good]}", @('entry 2', 'A::B', 'twice')))
    foreach ($case in $cases) {
        $message = ReadError $case[0]
        foreach ($part in $case[1]) { Assert-True ($message.Contains($part)) "$($case[0]) -> '$part' in: $message" }
    }
}

Invoke-TestCase 'the counts of the real allow list add up to the accesses the scan finds' {
    $hits = @(Find-MotionCoreHits -Root $root | Where-Object Kind -CEQ 'R')
    $allow = @(Read-MotionCoreAllowList -Path (Join-Path $root 'Tools/MotionCoreAllowList.json') | Where-Object kind -CEQ 'R')
    $findings = Get-MotionCoreFindings -Hits $hits -AllowList $allow
    $allowed = [int] ($allow | Measure-Object -Property count -Sum).Sum
    $found = [int] ($hits | Measure-Object -Property Count -Sum).Sum
    Write-Host "Kind R: $($allow.Count) allow-list entries allow $allowed accesses; the scan finds $found; $(@($findings).Count) findings."
    Assert-Equal 0 @($findings).Count ("`n" + (@($findings) -join "`n"))
    Assert-Equal $found $allowed 'the sum of the counts'
}

Complete-TestRun 'Motion core scan'
