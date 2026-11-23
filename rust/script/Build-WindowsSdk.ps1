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
Invoke-CMake --build $build --config Release --target musikcore --parallel 6
foreach ($component in 'musikcoreSDK', 'musikcorePlugins') {
    Invoke-CMake --install $build --config Release --prefix $SdkPrefix --component $component
}
& (Join-Path $PSScriptRoot '../../script/Build-Milkdrop.ps1') -CoreSource $source -SdkPrefix $SdkPrefix -MilkdropSource $milkdrop -WorkDirectory $build
Write-Host "Windows SDK with MilkDrop: $((Resolve-Path -LiteralPath $SdkPrefix).Path)"
