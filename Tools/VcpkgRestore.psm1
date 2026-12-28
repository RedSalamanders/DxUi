# vcpkg's checkout/bootstrap is shared; its install trees are platform-private.
Set-StrictMode -Version Latest

function Initialize-DxUiVcpkgToolSource {
    # Called under the managed output's exclusive tool lease. Keep the final path absent until Git verifies the pin.
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$BuildRoot, [Parameter(Mandatory)][string]$Repository,
          [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{40}$')][string]$Commit)

    $build = [IO.Path]::GetFullPath($BuildRoot)
    $destination = Join-Path $build 'vcpkg-tool'
    for ($cursor = $destination; $cursor; $cursor = [IO.Path]::GetDirectoryName($cursor)) {
        try { $attributes = [IO.File]::GetAttributes($cursor) }
        catch [IO.FileNotFoundException] { continue }
        catch [IO.DirectoryNotFoundException] { continue }
        if ($attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse path refused: $cursor" }
    }
    if (Test-Path -LiteralPath $destination) { throw "The managed vcpkg path exists but is not a Git checkout: $destination" }
    $stage = Join-Path $build ('~' + [guid]::NewGuid().ToString('N').Substring(0,12))
    [void](New-Item -ItemType Directory -Path $stage -ErrorAction Stop)
    try {
        # Versioned ports must be locally readable by Git without a network or inherited system environment.
        & git.exe -c core.longpaths=true clone -c core.longpaths=true --no-checkout $Repository $stage
        if ($LASTEXITCODE -ne 0) { throw "git clone failed with exit code $LASTEXITCODE." }
        if (-not (& git.exe -C $stage rev-parse --verify --quiet "$Commit^{commit}")) {
            & git.exe -C $stage fetch origin $Commit
            if ($LASTEXITCODE -ne 0) { throw "Unable to fetch pinned vcpkg commit $Commit." }
        }
        & git.exe -C $stage checkout --detach $Commit
        if ($LASTEXITCODE -ne 0) { throw "Unable to check out pinned vcpkg commit $Commit." }
        $head = & git.exe -C $stage rev-parse HEAD
        if ($LASTEXITCODE -ne 0 -or $head -cne $Commit) { throw 'The staged vcpkg checkout has the wrong commit.' }
        $dirty = & git.exe -C $stage --no-optional-locks status --porcelain
        if ($LASTEXITCODE -ne 0 -or $dirty) { throw 'The staged vcpkg checkout could not be verified clean.' }
        for ($attempt = 1; ; $attempt++) {
            try { [IO.Directory]::Move($stage, $destination); $stage = $null; break }
            catch [IO.IOException] {
                if ($attempt -ge 10 -or ($_.Exception.GetBaseException().HResult -band 0xffff) -notin @(32, 33)) { throw }
                Start-Sleep -Milliseconds 100
            }
        }
    } finally {
        if ($stage -and (Test-Path -LiteralPath $stage)) {
            if ([IO.File]::GetAttributes($stage) -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse path refused: $stage" }
            Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction Stop
        }
    }
}

function Open-DxUiVcpkgFileLease {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$Path,[switch]$Shared,
          [ValidateRange(0,3600)][int]$TimeoutSeconds=900)
    $elapsed=[Diagnostics.Stopwatch]::StartNew()
    $wait=[Threading.ManualResetEventSlim]::new($false)
    $announced=$false
    try {
        while($true){
            try {
                $access=if($Shared){[IO.FileAccess]::Read}else{[IO.FileAccess]::ReadWrite}
                $share=if($Shared){[IO.FileShare]::Read}else{[IO.FileShare]::None}
                # Keep the lock file's identity stable. Delete-on-close permits a
                # waiter to open a different inode while another reader holds it.
                return [IO.File]::Open($Path,[IO.FileMode]::OpenOrCreate,$access,$share)
            }catch [IO.IOException]{
                if(($_.Exception.HResult -band 0xffff) -notin @(32,33)){throw}
                if($elapsed.Elapsed.TotalSeconds -ge $TimeoutSeconds){throw "Timed out waiting for the vcpkg lease '$Path'; its owner was not terminated."}
                if(-not $announced){Write-Host "Waiting for the vcpkg lease '$Path'.";$announced=$true}
                [void]$wait.Wait(100)
            }
        }
    }finally{$wait.Dispose()}
}

function Enter-DxUiVcpkgToolReadLease {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$BuildRoot,
          [Parameter(Mandatory)][scriptblock]$IsCurrent,
          [Parameter(Mandatory)][scriptblock]$Initialize,
          [ValidateRange(0,3600)][int]$TimeoutSeconds=900)
    $path=Join-Path $BuildRoot '.vcpkg-tool.lock'
    while($true){
        $reader=Open-DxUiVcpkgFileLease -Path $path -Shared -TimeoutSeconds $TimeoutSeconds
        $accepted=$false
        try {
            if(& $IsCurrent){$accepted=$true;return $reader}
        }finally{if(-not $accepted){$reader.Dispose()}}
        $writer=Open-DxUiVcpkgFileLease -Path $path -TimeoutSeconds $TimeoutSeconds
        try {
            # Another initializer may have completed while this writer waited.
            if(-not (& $IsCurrent)){& $Initialize | Out-Host}
            if(-not (& $IsCurrent)){throw 'vcpkg initialization did not establish the requested pinned tooling.'}
        }finally{$writer.Dispose()}
        # Reacquire and verify under a shared lease before use. No unprotected
        # gap between a successful identity check and the caller's install.
    }
}

function Enter-DxUiVcpkgPlatformLease {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$BuildRoot,
          [Parameter(Mandatory)][ValidateSet('x64','ARM64')][string]$Platform,
          [ValidateRange(0,3600)][int]$TimeoutSeconds=900)
    Open-DxUiVcpkgFileLease -Path (Join-Path $BuildRoot ('.vcpkg-install.'+$Platform.ToLowerInvariant()+'.lock')) -TimeoutSeconds $TimeoutSeconds
}

Export-ModuleMember -Function Enter-DxUiVcpkgToolReadLease,Enter-DxUiVcpkgPlatformLease,Initialize-DxUiVcpkgToolSource
