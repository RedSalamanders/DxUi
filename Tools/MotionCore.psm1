<#
.SYNOPSIS
Finds motion code outside the motion core (performance and motion plan W5.4, gate: "a tooling test finds 0 transition fields or
EvaluateEasing calls outside the motion core").

.DESCRIPTION
Two kinds of hit, in every C/C++ source and header under src and include except the motion core files:
  E  a call (or declaration) of EvaluateEasing(, the easing function a control used to time its own transition.
  T  a transition field, one of
       - a duration constant: k<Name> that names a Transition, Animation, Fade, Hover, Slide, Expand, Collapse, Marquee, Spinner,
         Cycle or Blink and ends in Ms, Seconds or Duration (kSortGlyphTransitionDurationMs);
       - a transition member: _<name> that names a Transition or Animation, except a clock (Tick, Clock, Timeline, Subscription, Suspend), a pause flag, a brush pool (Brush) or an
         identity (Key) (_treeExpansionAnimation, _sortGlyphTransition);
       - a duration or target setter: Set or DebugSet ... Transition or Animation followed by Duration or Target
         (SetTransitionDuration);
       - an animation-progress probe: DebugGet ... Transition or Animation followed by Progress
         (DebugGetHoverAnimationProgress).
Comments, string literals and character literals are ignored (the same reader as Tools/CountedCreation.psm1). A hit is reported
by file, enclosing symbol and identifier, never by line: the symbol is the class of the nearest definition above (the class of a
header member, the class part of Class::Function), the free function's own name, or the constant's own name. The same
identifier twice in one symbol is one hit. The allow list (Tools/MotionCoreAllowList.json) holds every hit that is allowed
today, each with a reason; an entry that matches no hit is stale, so the list can only shrink.

A third kind of hit, for the motion policy (part 2 of the plan, W5.14, gate: "0 direct reads outside the policy"):
  R  a member access of reducedMotion or reducedMotionForm (after . or ->, the name qualified or not), in every file except the
     policy files below. The motion core files are scanned too. A declaration, a parameter, a longer name and a comment are no
     member access. A plain assignment (= after the name, a designated initialiser included) is a write, a hit as well but marked
     as one; any other access is a read. The symbol is the whole function name (Class::Function; a function template and a
     specialization by their own name), so a new read in another function of a listed class is a new hit; a function with both a
     read and a write is a read. An allow-list reason that begins with "write: " fits a write only.
     Each entry of this kind holds the exact count of accesses of one identifier in one function of one file: more accesses are a
     finding, and fewer make the entry stale, so the list can only shrink. Overloads and same-named functions of one file share
     one entry, and the count is their sum.
The scan of kind R CANNOT see:
  - an unqualified read in a type derived from the palette;
  - a macro that pastes the name together from tokens;
  - a line splice (a backslash at the end of a line) between the . or -> and the name, or inside the name;
  - a structured binding;
  - a pointer to the member (&ThemePalette::reducedMotion) and an access through it;
  - where a copy is read: a copy into a local or a member is reported where it is made only.
It can also give an access to the wrong name: inside an operator function (to the function before it), after a return type that
holds parentheses between < and > (to the word before them), and in a member defined inside its class (to the class).
#>
Set-StrictMode -Version Latest

Import-Module (Join-Path $PSScriptRoot 'CountedCreation.psm1') -Force

# The shared implementation of motion: files the scan skips, each with its reason (decided from the file's own first lines).
$script:CoreFiles = [ordered]@{
    'src/Support/Motion.h'                     = 'the motion core: MotionValue, springs, curves, the motion policy (plan W5.1)'
    'src/Foundation/Motion.cpp'                = 'the implementation of the motion core (plan W5.1)'
    'src/Controls/DxUi.AnimatedAssignment.h'   = 'AnimatedFloat, AnimatedColor and AssignAnimated over the motion core (plan W5.2)'
    'src/Controls/DxUi.AnimatedAssignment.cpp' = 'the per-control style mixes of AssignAnimated (plan W5.2)'
    'src/Controls/DxUi.ControlMotion.h'        = 'the animated fields of the library controls and their paint helpers (plan W5.4)'
    'src/Controls/DxUi.PageTransition.h'       = 'the PageHost transition drawn from content (plan W5.6): the shared page motion'
    'src/Controls/DxUi.PageTransition.cpp'     = 'the implementation of the PageHost transition (plan W5.6)'
    'src/Controls/DxUi.ScrollMotion.h'         = 'scrolling feel: wheel, pan, fling, rubber band, settle (plan W5.7): the shared scroll motion'
    'src/Controls/DxUi.ScrollMotion.cpp'       = 'the implementation of the scroll motion (plan W5.7)'
}

function Get-MotionCoreFiles { $script:CoreFiles }

# The motion policy: the files where a read of reducedMotion is the policy itself (kind R skips these and no others).
$script:PolicyFiles = [ordered]@{
    'include/DxUi/FrameRuntime.h'      = 'MotionPolicy: the declaration of the modes and of the flag that turns reduction on'
    'src/Foundation/FrameRuntime.cpp'  = 'MotionPolicy: the implementation of the mode and of what it allows'
    'src/Controls/DxUi.MotionPolicy.h' = 'ThemeMotionPolicy, the one place that builds a policy from a theme'
}

function Get-MotionPolicyFiles { $script:PolicyFiles }

$script:CommonStart = '(?<![A-Za-z0-9_])'
$script:CommonEnd = '(?![A-Za-z0-9_])'
$script:CallPattern = [regex]::new($script:CommonStart + '(?<id>EvaluateEasing)\s*\(', 'CultureInvariant')
$script:CallAtLineEnd = [regex]::new($script:CommonStart + '(?<id>EvaluateEasing)\s*$', 'CultureInvariant')
$script:ConstantPattern = [regex]::new(
    $script:CommonStart + '(?<id>k(?=[A-Z])[A-Za-z0-9]*?(?:Transition|Animation|Fade|Hover|Slide|Expand|Collapse|Marquee|Spinner|Cycle|Blink)[A-Za-z0-9]*(?:Ms|Seconds|Duration)[A-Za-z0-9]*)' + $script:CommonEnd, 'CultureInvariant')
$script:MemberPattern = [regex]::new(
    $script:CommonStart + '(?<id>_(?=[A-Za-z])[A-Za-z0-9]*?(?i:transition|animation)[A-Za-z0-9]*)' + $script:CommonEnd, 'CultureInvariant')
$script:MemberExclusion = [regex]::new('Tick|Brush|Key|Clock|Timeline|Subscription|Suspend|Paused', 'CultureInvariant')
$script:SetterPattern = [regex]::new(
    $script:CommonStart + '(?<id>(?:Debug)?Set[A-Za-z0-9]*(?:Transition|Animation)(?:Duration|Target)[A-Za-z0-9]*)' + $script:CommonEnd, 'CultureInvariant')
$script:ProbePattern = [regex]::new(
    $script:CommonStart + '(?<id>DebugGet[A-Za-z0-9]*(?:Transition|Animation)Progress[A-Za-z0-9]*)' + $script:CommonEnd, 'CultureInvariant')

$script:ReducedMotionPattern = [regex]::new(
    '(?:\.|->)\s*(?:[A-Za-z_]\w*\s*::\s*)*(?<id>reducedMotion(?:Form)?)(?![A-Za-z0-9_])(?<write>\s*=(?!=))?', 'CultureInvariant')

# A definition at column 0: a class or struct, or the start of a function (a name before the first parenthesis; a line that
# ends in a semicolon is a declaration or a statement and is a definition only when it is the hit's own line).
$script:ClassStart = [regex]::new('^(?:class|struct)\s+(?:alignas\([^)]*\)\s*)?(?<name>[A-Za-z_]\w*)\b', 'CultureInvariant')
$script:FunctionStart = [regex]::new(
    '^(?![\s#{}])(?!(?:namespace|class|struct|enum|union|using|typedef|template|extern|static_assert|return|if|for|while|switch|else|case)\b)[^;(=]*?(?<name>(?:[A-Za-z_]\w*::)*~?[A-Za-z_]\w*)\s*\(',
    'CultureInvariant')

# Class::Function is its class; a free function is its own name.
function Get-ClassOfName([string] $Name) {
    $cut = $Name.LastIndexOf('::')
    if ($cut -gt 0) { $Name.Substring(0, $cut) } else { $Name }
}

# The index after the bracket that closes the one at Start, or -1. Between < and > the parentheses are skipped whole, so a
# comparison in a default argument closes nothing.
function Get-AfterClosing([string] $Line, [int] $Start, [char] $Open, [char] $Close) {
    $depth = 0
    $round = 0
    for ($i = $Start; $i -lt $Line.Length; $i++) {
        $c = $Line[$i]
        if ($Open -eq '<' -and $c -eq '(') { $round++ }
        elseif ($Open -eq '<' -and $c -eq ')') { $round-- }
        elseif ($round -eq 0 -and $c -eq $Open) { $depth++ }
        elseif ($round -eq 0 -and $c -eq $Close -and --$depth -eq 0) { return $i + 1 }
    }
    -1
}

# A definition line without its template <...> heads, its leading requires clause and the template arguments of its names, so
# that the name of a function template can be read from it. Empty when nothing of a definition is left on the line.
function Remove-TemplateSyntax([string] $Line) {
    $rest = $Line.TrimEnd()
    while ($rest -cmatch '^template\s*(?=<)') {
        $end = Get-AfterClosing $rest $Matches[0].Length '<' '>'
        if ($end -lt 0) { return '' }
        $rest = $rest.Substring($end).TrimStart()
    }
    if ($rest -cmatch '^requires(?!\w)\s*') {
        $rest = $rest.Substring($Matches[0].Length)
        while ($true) {
            # One operand: (...), requires (...) {...}, or a name with its template arguments.
            if ($rest -cmatch '^!?\s*(?:requires(?!\w)\s*)?(?=[({])') {
                $rest = $rest.Substring($Matches[0].Length)
                if ($rest.StartsWith('(')) {
                    $end = Get-AfterClosing $rest 0 '(' ')'
                    if ($end -lt 0) { return '' }
                    $rest = $rest.Substring($end).TrimStart()
                }
                if ($rest.StartsWith('{')) {
                    $end = Get-AfterClosing $rest 0 '{' '}'
                    if ($end -lt 0) { return '' }
                    $rest = $rest.Substring($end).TrimStart()
                }
            }
            elseif ($rest -cmatch '^!?\s*(?:::\s*)?[A-Za-z_]\w*(?:\s*::\s*[A-Za-z_]\w*)*\s*') {
                $rest = $rest.Substring($Matches[0].Length)
                if ($rest.StartsWith('<')) {
                    $end = Get-AfterClosing $rest 0 '<' '>'
                    if ($end -lt 0) { return '' }
                    $rest = $rest.Substring($end).TrimStart() -creplace '^::\s*[A-Za-z_]\w*\s*', ''
                }
            }
            else { return '' }
            if ($rest -cnotmatch '^(?:&&|\|\|)\s*') { break }
            $rest = $rest.Substring($Matches[0].Length)
        }
    }
    do {
        $before = $rest
        $rest = $rest -creplace '(?<!operator\s*)<[^<>;(){}=]*>', ''
    } while ($rest -cne $before)
    $rest
}

# With WholeName a function is its whole name, Class::Function, and template syntax is read through (kind R).
function Get-EnclosingSymbol([string[]] $Lines, [int] $Index, [switch] $WholeName) {
    $own = $script:FunctionStart.Match(($WholeName ? (Remove-TemplateSyntax $Lines[$Index]) : $Lines[$Index]))
    if ($own.Success) { return $WholeName ? $own.Groups['name'].Value : (Get-ClassOfName $own.Groups['name'].Value) }
    for ($i = $Index; $i -ge 0; $i--) {
        $line = $Lines[$i].TrimEnd()
        if ($line.Length -eq 0 -or [char]::IsWhiteSpace($line[0])) { continue }
        if ($line.EndsWith(';')) { continue }
        if ($WholeName) { $line = Remove-TemplateSyntax $line }
        $class = $script:ClassStart.Match($line)
        if ($class.Success) { return $class.Groups['name'].Value }
        $function = $script:FunctionStart.Match($line)
        if ($function.Success) { return $WholeName ? $function.Groups['name'].Value : (Get-ClassOfName $function.Groups['name'].Value) }
    }
    '(file scope)'
}

# The hits of one source text. RelativePath uses '/'. A motion core path is not skipped here (the caller skips it).
function Find-MotionCoreHitsInText([Parameter(Mandatory)][string] $RelativePath, [Parameter(Mandatory)][AllowEmptyString()][string] $Text) {
    $code = Remove-CppCommentsAndLiterals $Text
    $lines = $code -split "`n"
    $hits = [Collections.Generic.List[object]]::new()
    $seen = [Collections.Generic.HashSet[string]]::new()
    for ($index = 0; $index -lt $lines.Count; $index++) {
        $line = $lines[$index]
        $found = [Collections.Generic.List[object]]::new()
        foreach ($match in $script:CallPattern.Matches($line)) { $found.Add(@('E', $match.Groups['id'].Value, $false)) }
        foreach ($match in $script:CallAtLineEnd.Matches($line.TrimEnd("`r"))) { $found.Add(@('E', $match.Groups['id'].Value, $false)) }
        foreach ($match in $script:ConstantPattern.Matches($line)) { $found.Add(@('T', $match.Groups['id'].Value, $true)) }
        foreach ($match in $script:MemberPattern.Matches($line)) {
            if (-not $script:MemberExclusion.IsMatch($match.Groups['id'].Value)) { $found.Add(@('T', $match.Groups['id'].Value, $false)) }
        }
        foreach ($match in $script:SetterPattern.Matches($line)) { $found.Add(@('T', $match.Groups['id'].Value, $false)) }
        foreach ($match in $script:ProbePattern.Matches($line)) { $found.Add(@('T', $match.Groups['id'].Value, $false)) }
        foreach ($item in $found) {
            $kind = $item[0]; $identifier = $item[1]
            $symbol = if ($item[2]) { $identifier } else { Get-EnclosingSymbol $lines $index }
            $key = "$kind|$symbol|$identifier"
            if ($seen.Add($key)) {
                $hits.Add([pscustomobject]@{ Path = $RelativePath; Symbol = $symbol; Identifier = $identifier; Kind = $kind })
            }
        }
    }
    $hits.ToArray()
}

# The accesses of reducedMotion and reducedMotionForm in one source text (kind R): one hit for each function and identifier,
# Write when every access in it is a write, Count the number of accesses. A policy file is not skipped here (the caller skips it).
function Find-ReducedMotionHitsInText([Parameter(Mandatory)][string] $RelativePath, [Parameter(Mandatory)][AllowEmptyString()][string] $Text) {
    if (-not $Text.Contains('reducedMotion', [StringComparison]::Ordinal)) { return @() }
    $code = Remove-CppCommentsAndLiterals $Text
    $lines = $code -split "`n"
    $hits = [ordered]@{}
    foreach ($access in $script:ReducedMotionPattern.Matches($code)) {
        $index = [regex]::Matches($code.Substring(0, $access.Index), "`n").Count
        $symbol = Get-EnclosingSymbol $lines $index -WholeName
        $write = $access.Groups['write'].Success
        $identifier = $access.Groups['id'].Value
        $key = "$symbol|$identifier"
        if ($hits.Contains($key)) {
            $hits[$key].Write = $hits[$key].Write -and $write
            $hits[$key].Count++
        }
        else {
            $hits[$key] = [pscustomobject]@{
                Path = $RelativePath; Symbol = $symbol; Identifier = $identifier; Kind = 'R'; Write = $write; Count = 1
            }
        }
    }
    @($hits.Values)
}

# The hits of every C/C++ source and header under <Root>/src and <Root>/include: kinds E and T except in the motion core files,
# kind R except in the motion policy files.
function Find-MotionCoreHits([Parameter(Mandatory)][string] $Root) {
    $rootPath = (Resolve-Path -LiteralPath $Root).ProviderPath.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    $hits = [Collections.Generic.List[object]]::new()
    foreach ($directory in 'src', 'include') {
        $folder = Join-Path $Root $directory
        if (-not (Test-Path -LiteralPath $folder -PathType Container)) { continue }
        foreach ($file in Get-ChildItem -LiteralPath $folder -Recurse -File -Include '*.h', '*.hpp', '*.cpp', '*.inl' | Sort-Object FullName) {
            $relative = $file.FullName.Substring($rootPath.Length).Replace('\', '/')
            $text = [IO.File]::ReadAllText($file.FullName)
            if (-not $script:CoreFiles.Contains($relative)) {
                foreach ($hit in Find-MotionCoreHitsInText $relative $text) { $hits.Add($hit) }
            }
            if (-not $script:PolicyFiles.Contains($relative)) {
                foreach ($hit in Find-ReducedMotionHitsInText $relative $text) { $hits.Add($hit) }
            }
        }
    }
    $hits.ToArray()
}

# The allow list: a JSON object whose "entries" array holds { file, symbol, identifier, kind, reason }, and for kind R a count
# of 1 or more. The shape is checked here: the first fault is an error that names the entry and the field.
function Read-MotionCoreAllowList([Parameter(Mandatory)][string] $Path) {
    $document = Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json -NoEnumerate
    if ($document -isnot [pscustomobject] -or -not $document.PSObject.Properties['entries']) { throw "allow list ${Path}: 'entries' is missing" }
    if ($document.entries -isnot [array]) { throw "allow list ${Path}: 'entries' is not an array" }
    $keys = [Collections.Generic.HashSet[string]]::new()
    $number = 0
    foreach ($entry in $document.entries) {
        $number++
        if ($entry -isnot [pscustomobject]) { throw "allow list ${Path}: entry $number is not an object" }
        $values = @{}
        foreach ($field in 'file', 'symbol', 'identifier', 'kind', 'reason') {
            $property = $entry.PSObject.Properties[$field]
            $values[$field] = if ($property -and $property.Value -is [string]) { $property.Value } else { '' }
        }
        $name = "entry $number ($($values.file) $($values.symbol) $($values.identifier) $($values.kind))"
        foreach ($field in 'file', 'symbol', 'identifier', 'kind', 'reason') {
            if ([string]::IsNullOrWhiteSpace($values[$field])) { throw "allow list ${Path}: ${name}: '$field' is missing or empty" }
        }
        if ($values.kind -cnotin 'E', 'T', 'R') { throw "allow list ${Path}: ${name}: 'kind' is not E, T or R" }
        if ($values.kind -ceq 'R') {
            $count = $entry.PSObject.Properties['count']
            if (-not $count -or ($count.Value -isnot [long] -and $count.Value -isnot [int]) -or $count.Value -lt 1) {
                throw "allow list ${Path}: ${name}: 'count' is not an integer of 1 or more"
            }
        }
        if (-not $keys.Add(('{0}|{1}|{2}|{3}' -f $values.file, $values.symbol, $values.identifier, $values.kind))) {
            throw "allow list ${Path}: ${name}: appears twice (file, symbol, identifier and kind)"
        }
    }
    @($document.entries)
}

# The findings (strings) of the hits against the allow list: a hit that is not listed, a stale or malformed or repeated entry, a
# function with more or fewer accesses than its kind-R entry counts, and (with Root) a motion core file that does not exist.
function Get-MotionCoreFindings(
    [Parameter(Mandatory)][AllowEmptyCollection()][object[]] $Hits,
    [Parameter(Mandatory)][AllowEmptyCollection()][object[]] $AllowList,
    [string] $Root) {
    $findings = [Collections.Generic.List[string]]::new()
    $listed = [Collections.Generic.HashSet[string]]::new()
    $entryKeys = [Collections.Generic.HashSet[string]]::new()
    foreach ($entry in $AllowList) {
        $name = '{0} {1} {2} ({3})' -f $entry.file, $entry.symbol, $entry.identifier, $entry.kind
        if ($entry.kind -cnotin 'E', 'T', 'R') { $findings.Add("allow-list entry $name has no valid kind (E, T or R)") }
        if ($entry.kind -ceq 'R') {
            if ($entry.reason -cnotmatch '^(?:write: \S|routed through the policy in a later change of W5\.14$)') {
                $findings.Add("allow-list entry $name has no reason of the form 'write: ...' or 'routed through the policy in a later change of W5.14'")
            }
        }
        elseif ($entry.reason -cnotmatch '^(?:later slice|kept public member|not a transition): \S') {
            $findings.Add("allow-list entry $name has no reason of the form 'later slice: ...', 'kept public member: ...' or 'not a transition: ...'")
        }
        $key = '{0}|{1}|{2}|{3}' -f $entry.file, $entry.symbol, $entry.identifier, $entry.kind
        if (-not $entryKeys.Add($key)) { $findings.Add("allow-list entry $name appears twice") }
        $listed.Add($key) | Out-Null
    }
    $hitKeys = [Collections.Generic.HashSet[string]]::new()
    foreach ($hit in $Hits) {
        $key = '{0}|{1}|{2}|{3}' -f $hit.Path, $hit.Symbol, $hit.Identifier, $hit.Kind
        $hitKeys.Add($key) | Out-Null
        if ($hit.Kind -ceq 'R') {
            $allowed = $AllowList | Where-Object { $_.file -ceq $hit.Path -and $_.symbol -ceq $hit.Symbol -and $_.identifier -ceq $hit.Identifier -and $_.kind -ceq 'R' } |
                Select-Object -First 1
            $reason = if ($allowed) { $allowed.reason }
            if ($allowed -and $hit.Count -ne $allowed.count) {
                $shared = 'overloads and same-named functions of one file share this entry, and the count is their sum'
                if ($hit.Count -gt $allowed.count) {
                    $findings.Add(('{0} {1} {2} (R): the allow list allows {3}, the scan finds {4}; route the new access through the motion policy ({5})' -f
                            $hit.Path, $hit.Symbol, $hit.Identifier, $allowed.count, $hit.Count, $shared))
                }
                else {
                    $findings.Add(('allow-list entry {0} {1} {2} (R) is stale: it allows {3}, the scan finds {4}; lower the count to {4} ({5})' -f
                            $hit.Path, $hit.Symbol, $hit.Identifier, $allowed.count, $hit.Count, $shared))
                }
            }
            if ($reason -and $reason.StartsWith('write: ', [StringComparison]::Ordinal) -ne $hit.Write) {
                $findings.Add(('allow-list entry {0} {1} {2} (R): its reason must begin with "write: " exactly when the function only writes the member' -f $hit.Path, $hit.Symbol, $hit.Identifier))
            }
        }
        if (-not $listed.Contains($key)) {
            $area = if ($hit.Kind -ceq 'R') { 'motion policy' } else { 'motion core' }
            $findings.Add(('{0} {1} {2} ({3}): outside the {4} and not on the allow list' -f $hit.Path, $hit.Symbol, $hit.Identifier, $hit.Kind, $area))
        }
    }
    foreach ($entry in $AllowList) {
        $key = '{0}|{1}|{2}|{3}' -f $entry.file, $entry.symbol, $entry.identifier, $entry.kind
        if (-not $hitKeys.Contains($key)) {
            $remove = if ($entry.kind -ceq 'R') { 'remove the entry' } else { 'remove it' }
            $findings.Add(('allow-list entry {0} {1} {2} ({3}) is stale: the scan finds no such hit; {4}' -f $entry.file, $entry.symbol, $entry.identifier, $entry.kind, $remove))
        }
    }
    if ($Root) {
        foreach ($core in $script:CoreFiles.Keys) {
            if (-not (Test-Path -LiteralPath (Join-Path $Root $core) -PathType Leaf)) { $findings.Add("motion core file $core does not exist") }
        }
        foreach ($policy in $script:PolicyFiles.Keys) {
            if (-not (Test-Path -LiteralPath (Join-Path $Root $policy) -PathType Leaf)) { $findings.Add("motion policy file $policy does not exist") }
        }
    }
    $findings.ToArray()
}

Export-ModuleMember -Function Get-MotionCoreFiles, Get-MotionPolicyFiles, Find-MotionCoreHitsInText, Find-ReducedMotionHitsInText, Find-MotionCoreHits, Read-MotionCoreAllowList, Get-MotionCoreFindings
