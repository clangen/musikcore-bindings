param(
    [string]$CoreSource = (Join-Path $PSScriptRoot '../../../musikcube'),
    [string]$MilkdropSource = (Join-Path $PSScriptRoot '../../../milkdrop2-musikcube'),
    [string]$BuildDirectory = (Join-Path $PSScriptRoot '../build/core-windows'),
    [string]$SdkPrefix = (Join-Path $PSScriptRoot '../sdk')
)
$ErrorActionPreference = 'Stop'

function Invoke-CMake {
    & cmake @args
    if ($LASTEXITCODE -ne 0) { throw "CMake exited with $LASTEXITCODE" }
}

$source = (Resolve-Path -LiteralPath $CoreSource).Path
$milkdrop = (Resolve-Path -LiteralPath $MilkdropSource).Path
$build = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildDirectory)
Invoke-CMake --preset windows-x64 -S $source -B $build '-DBUILD_TESTING=OFF' "-DMUSIKCUBE_RUNTIME_OUTPUT_DIRECTORY=$build/runtime"
Invoke-CMake --build $build --config Release --target musikcore musikcube_runtime --parallel 6
foreach ($component in 'musikcoreSDK', 'musikcorePlugins') {
    Invoke-CMake --install $build --config Release --prefix $SdkPrefix --component $component
}
& (Join-Path $PSScriptRoot '../../script/Build-Milkdrop.ps1') -CoreSource $source -SdkPrefix $SdkPrefix -MilkdropSource $milkdrop -WorkDirectory $build
$versionParts = foreach ($part in 'MAJOR', 'MINOR', 'PATCH') {
    $line = Select-String -LiteralPath (Join-Path $source 'CMakeLists.txt') -Pattern "^set \(musikcube_VERSION_$part ([0-9]+)\)"
    if (!$line) { throw "Cannot read musikcube version $part" }
    $line.Matches[0].Groups[1].Value
}
$revision = & git -C $source rev-parse HEAD
if ($LASTEXITCODE -ne 0) { throw 'Cannot read the musikcore revision' }
$changes = @(& git -C $source status --porcelain)
if ($LASTEXITCODE -ne 0) { throw 'Cannot read the musikcore working-tree status' }
$manifest = @{
    version = $versionParts -join '.'
    sourceCommit = $revision.Trim()
    sourceModified = $changes.Count -gt 0
    platform = 'win32'
    architecture = 'x64'
    configuration = 'Release'
} | ConvertTo-Json
[IO.File]::WriteAllText((Join-Path $SdkPrefix 'build-info.json'), $manifest + "`n", [Text.UTF8Encoding]::new($false))
Write-Host "Windows SDK with MilkDrop: $((Resolve-Path -LiteralPath $SdkPrefix).Path)"
