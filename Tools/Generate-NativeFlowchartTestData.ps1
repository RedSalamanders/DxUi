# Original Mermaid examples plus independent expectations for DxUi's subset.
[CmdletBinding()]
param(
    [string] $InputDirectory=(Join-Path $PSScriptRoot '../ThirdParty/Markdown/mermaid-11.4.1'),
    [string] $OutputPath=(Join-Path $PSScriptRoot '../Tests/Support/Support.Tests.NativeFlowchartCorpus.h'),
    [switch] $Check
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$pins=@{
    'collection.json'='157DEAF02EC36597EB5012AF8CE1EDF3CA710281CFC6E3E65493BD74A540799A'
    'syntax-inventory.json'='5CBAD5692330F513128C4D6CAF59A6ACE18A530073DEC9098208FC559FE48231'
    'dxui-flowchart-expectations.json'='17F24BAED9C74798D966BBA0897481144FBC4F9F5CB7296E0557C0B7F53E26FF'
    'dxui-family-matrix.json'='A312541F7BDB570672A6E98AA84339B113BE6DAC56B7AE293B5D4EE48185894B'
}
foreach($name in $pins.Keys){
    if((Get-FileHash -LiteralPath (Join-Path $InputDirectory $name)).Hash -cne $pins[$name]){throw "Pinned native flowchart input differs: $name"}
}
$collection=@(Get-Content -LiteralPath (Join-Path $InputDirectory 'collection.json') -Raw | ConvertFrom-Json)
foreach($entry in $collection){
    if($entry.file -notmatch '^[a-zA-Z0-9_.]+\.txt$' -or
       (Get-FileHash -LiteralPath (Join-Path $InputDirectory $entry.file)).Hash -cne $entry.sha256){throw "Pinned Mermaid reference differs: $($entry.file)"}
}
$pattern='(?ms)^```mermaid(?:-example)?[^\r\n]*\r?\n(.*?)^```[ \t]*\r?$'
$examples=[regex]::Matches([IO.File]::ReadAllText((Join-Path $InputDirectory 'flowchart.md.txt')),$pattern)
$expectations=@(Get-Content -LiteralPath (Join-Path $InputDirectory 'dxui-flowchart-expectations.json') -Raw | ConvertFrom-Json)
$families=@(Get-Content -LiteralPath (Join-Path $InputDirectory 'dxui-family-matrix.json') -Raw | ConvertFrom-Json)
if($collection.Count -ne 24 -or $examples.Count -ne 105 -or $expectations.Count -ne 105 -or $families.Count -ne 22){throw 'Incomplete native Mermaid corpus inventory'}
$familyExamples=@($families | Where-Object { $_.support -in @('unsupported-family','limited-state','limited-class','limited-sequence','limited-pie','limited-er','limited-gantt','limited-mindmap','limited-timeline') })
if($familyExamples.Count -ne 20 -or @($families | Where-Object support -eq 'unsupported-family').Count -ne 12 -or
   @($families | Where-Object support -eq 'limited-state').Count -ne 1 -or @($families | Where-Object support -eq 'limited-class').Count -ne 1 -or
   @($families | Where-Object support -eq 'limited-sequence').Count -ne 1 -or @($families | Where-Object support -eq 'limited-pie').Count -ne 1 -or
   @($families | Where-Object support -eq 'limited-er').Count -ne 1 -or @($families | Where-Object support -eq 'limited-gantt').Count -ne 1 -or @($families | Where-Object support -eq 'limited-mindmap').Count -ne 1 -or
   @($families | Where-Object support -eq 'limited-timeline').Count -ne 1){
    throw 'Invalid native Mermaid family support matrix'
}
foreach($family in $families){
    if($family.support -notin @('unsupported-family','limited-flowchart','limited-state','limited-class','limited-sequence','limited-pie','limited-er','limited-gantt','limited-mindmap','limited-timeline','example-collection')){throw "Unknown Mermaid support value: $($family.support)"}
    if($family.support -in @('unsupported-family','limited-state','limited-class','limited-sequence','limited-pie','limited-er','limited-gantt','limited-mindmap','limited-timeline')){
        $expected=$family.firstExample
        if(!$expected -or $expected.outcome -notin @('Prepared','Unsupported') -or
           $expected.issue -notin @('None','UnsupportedFamily','UnsupportedStatement','UnsupportedEdge') -or
           $expected.direction -notin @('TopBottom','BottomTop','LeftRight','RightLeft') -or
           !$expected.reason -or $expected.nodes -lt 0 -or $expected.edges -lt 0 -or
           ($expected.outcome -eq 'Prepared' -and $expected.issue -cne 'None') -or
           ($expected.outcome -eq 'Unsupported' -and ($expected.nodes -ne 0 -or $expected.edges -ne 0))){throw "Invalid independent first-example expectation: $($family.document)"}
    }elseif($family.PSObject.Properties.Name -contains 'firstExample'){
        throw "Unexpected first-example expectation for non-family document: $($family.document)"
    }
}
function Literal([string]$Text){
    $value=[Text.StringBuilder]::new()
    foreach($unit in $Text.ToCharArray()){[void]$value.Append(('\x{0:X4}' -f [int]$unit))}
    return ('std::wstring_view(L"{0}", {1}u)' -f $value.ToString(),$Text.Length)
}
$output=[Text.StringBuilder]::new()
[void]$output.AppendLine(@'
#pragma once
#include "Controls/DxUi.NativeFlowchart.h"
// Generated offline from pinned Mermaid 11.4.1 MIT documentation. Original
// fence bodies use LF in vectors; the complete original bytes remain pinned.
// Subset expectations are reviewed DxUi data, never owned-parser observations.
namespace NativeFlowchartCorpus
{
// clang-format off
using namespace DxUi::RichText::Detail;
struct Example { std::size_t number; std::wstring_view source; FlowchartOutcome outcome; FlowchartIssue issue; std::size_t nodes, edges; FlowchartDirection direction; std::wstring_view reason; std::size_t diagnosticFirst, diagnosticLast; };
inline constexpr Example flowcharts[] = {
'@)
for($i=0;$i -lt $examples.Count;$i++){
    $expected=$expectations[$i]
    if($expected.id -ne ($i+1) -or $expected.outcome -notin @('Prepared','Unsupported')){throw 'Invalid independent flowchart expectation'}
    $source=$examples[$i].Groups[1].Value.Replace("`r`n","`n")
    if($expected.issue -notin @('None','UnsupportedFamily','UnsupportedConfiguration','UnsupportedStatement','UnsupportedShape','UnsupportedEdge','UnsupportedLabelMarkup') -or
       !$expected.reason -or $expected.diagnosticFirst -lt 0 -or $expected.diagnosticLast -lt $expected.diagnosticFirst -or
       $expected.diagnosticLast -gt $source.Length -or ($expected.outcome -eq 'Prepared' -and ($expected.issue -ne 'None' -or $expected.diagnosticFirst -ne 0 -or $expected.diagnosticLast -ne 0)) -or
       ($expected.outcome -eq 'Unsupported' -and $expected.issue -eq 'None')){throw "Invalid diagnostic expectation: $($expected.id)"}
    [void]$output.AppendLine(('    {{{0}u, {1}, FlowchartOutcome::{2}, FlowchartIssue::{3}, {4}u, {5}u, FlowchartDirection::{6}, {7}, {8}u, {9}u}},' -f $expected.id,(Literal $source),$expected.outcome,$expected.issue,$expected.nodes,$expected.edges,$expected.direction,(Literal $expected.reason),$expected.diagnosticFirst,$expected.diagnosticLast))
}
[void]$output.AppendLine('};')
[void]$output.AppendLine('struct Family { std::wstring_view document, source; FlowchartOutcome outcome; FlowchartIssue issue; std::size_t nodes, edges; FlowchartDirection direction; std::wstring_view reason; };')
[void]$output.AppendLine('inline constexpr Family familyExamples[] = {')
foreach($family in $familyExamples){
    $text=[IO.File]::ReadAllText((Join-Path $InputDirectory $family.file))
    $fences=[regex]::Matches($text,$pattern)
    if(!$fences.Count){throw "Declared diagram family has no original example: $($family.document)"}
    $source=$fences[0].Groups[1].Value.Replace("`r`n","`n")
    # Family dispatch is tested after an original diagram-local YAML header,
    # where present. All 105 flowchart vectors above retain that header intact.
    $source=[regex]::Replace($source,'(?ms)\A---\n.*?^---[ \t]*\n','')
    $expected=$family.firstExample
    [void]$output.AppendLine(('    {{{0}, {1}, FlowchartOutcome::{2}, FlowchartIssue::{3}, {4}u, {5}u, FlowchartDirection::{6}, {7}}},' -f `
        (Literal $family.document),(Literal $source),$expected.outcome,$expected.issue,$expected.nodes,$expected.edges,$expected.direction,(Literal $expected.reason)))
}
[void]$output.AppendLine('};')
[void]$output.AppendLine('// Exhaustive parser safety coverage. Independent subset oracles remain above.')
[void]$output.AppendLine('struct Fence { std::wstring_view document; std::size_t number; std::wstring_view source; };')
[void]$output.AppendLine('inline constexpr Fence allFences[] = {')
$fenceCount=0
foreach($entry in $collection){
    $fences=[regex]::Matches([IO.File]::ReadAllText((Join-Path $InputDirectory $entry.file)),$pattern)
    for($index=0;$index -lt $fences.Count;$index++){
        # No YAML removal or family-dependent preprocessing: every pinned body
        # reaches the parser byte-for-byte apart from the documented LF EOLs.
        $source=$fences[$index].Groups[1].Value.Replace("`r`n","`n")
        [void]$output.AppendLine(('    {{{0}, {1}u, {2}}},' -f (Literal $entry.file),($index+1),(Literal $source)))
        $fenceCount++
    }
}
if($fenceCount -ne 342){throw 'Incomplete pinned Mermaid fence inventory'}
[void]$output.AppendLine(@'
};
// clang-format on
} // namespace NativeFlowchartCorpus
'@)
$expected=$output.ToString().Replace("`r`n","`n").Replace("`n","`r`n")
if($Check){
    if(-not(Test-Path -LiteralPath $OutputPath) -or [IO.File]::ReadAllText($OutputPath) -cne $expected){throw 'Native flowchart corpus output is missing or stale'}
}else{[IO.File]::WriteAllText($OutputPath,$expected,[Text.UTF8Encoding]::new($false))}
$preparedCount = @($expectations | Where-Object outcome -eq 'Prepared').Count
$unsupportedCount = @($expectations | Where-Object outcome -eq 'Unsupported').Count
Write-Host "Native flowchart vectors: $($expectations.Count) independent original examples, $preparedCount admitted graphs, $unsupportedCount unsupported; $($familyExamples.Count) independent family examples; all $fenceCount pinned Mermaid fences for parser safety."
