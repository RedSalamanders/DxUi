<#
.SYNOPSIS
Restores the pinned DxUi build dependencies for one architecture.
.PARAMETER Platform
x64 or ARM64 target architecture.
.PARAMETER Configuration
Selects Debug, Release, or ASan Debug. All three profiles share the platform's WIL installation. Defaults to Debug.
.PARAMETER OutputRoot
Managed dependency output directory. Defaults to the checkout's .build directory.
.PARAMETER SourceRoot
Separate DxUi source checkout whose pinned dependencies to restore into its default .build directory.
.EXAMPLE
./restore.ps1 -Platform ARM64 -Configuration Release
#>
#Requires -Version 7.0
[CmdletBinding()]
param(
    [ValidateSet('x64','ARM64')][string]$Platform='x64',
    [ValidateSet('Debug','Release','ASan Debug')][string]$Configuration='Debug',
    [string]$OutputRoot='',
    [string]$SourceRoot=''
)

Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$restoreRoot = $PSScriptRoot
if ($SourceRoot) {
    if ($OutputRoot) { throw '-SourceRoot uses the source checkout default output.' }
    $restoreRoot = [IO.Path]::GetFullPath($SourceRoot).TrimEnd('\','/')
    if (-not (Test-Path -LiteralPath (Join-Path $restoreRoot '.git')) -or
        -not (Test-Path -LiteralPath (Join-Path $restoreRoot 'DxUi.sln') -PathType Leaf)) {
        throw 'SourceRoot requires a complete DxUi Git checkout.'
    }
}
$binarySources=$env:VCPKG_BINARY_SOURCES
try {
    $env:VCPKG_BINARY_SOURCES='clear'
    & (Join-Path $restoreRoot 'vcpkg-install.ps1') -Platform $Platform -OutputRoot $OutputRoot
} finally {
    $env:VCPKG_BINARY_SOURCES=$binarySources
}
