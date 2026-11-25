param(
    [Parameter(Mandatory)][string]$CoreSource,
    [Parameter(Mandatory)][string]$SdkPrefix,
    [Parameter(Mandatory)][string]$MilkdropSource,
    [Parameter(Mandatory)][string]$WorkDirectory
)
$ErrorActionPreference = 'Stop'
$milkdropSourcePath = (Resolve-Path -LiteralPath $MilkdropSource).Path
$bin = Join-Path (Resolve-Path -LiteralPath $SdkPrefix).Path 'bin'
$include = Join-Path (Resolve-Path -LiteralPath $SdkPrefix).Path 'include'
$patch = Join-Path $PSScriptRoot '../dotnet/example/Milkdrop-relative-resources.patch'

function Invoke-Checked {
    param([string]$Program, [Parameter(ValueFromRemainingArguments)][string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with $LASTEXITCODE" }
}

function Test-RelativeResources([string]$Source) {
    $renderer = Join-Path $Source 'vis_milk2/plugin.cpp'
    $window = Join-Path $Source 'vis_milk2/Milkdrop2PcmVisualizer.cpp'
    (Select-String -Quiet -SimpleMatch -LiteralPath $renderer 'GetPluginsDirPath(), SUBDIR') -and
        (Select-String -Quiet -SimpleMatch -LiteralPath $window 'PluginPreInitialize(nullptr, instance)')
}

$milkdropBuildSource = $milkdropSourcePath
if (!(Test-RelativeResources $milkdropSourcePath)) {
    $revision = & git -C $milkdropSourcePath rev-parse HEAD
    if ($LASTEXITCODE -ne 0) { throw 'Cannot resolve the MilkDrop checkout revision' }
    New-Item -ItemType Directory -Path $WorkDirectory -Force | Out-Null
    $milkdropBuildSource = Join-Path $WorkDirectory "milkdrop-$revision"
    if (!(Test-Path (Join-Path $milkdropBuildSource '.git'))) {
        Invoke-Checked git clone --local --no-checkout $milkdropSourcePath $milkdropBuildSource
        Invoke-Checked git -C $milkdropBuildSource checkout --detach $revision
    }
    if (!(Test-RelativeResources $milkdropBuildSource)) {
        Invoke-Checked git -C $milkdropBuildSource apply --unidiff-zero $patch
    }
}

$vswhere = Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -requires Microsoft.Component.MSBuild -property installationPath
if (!$vs) { throw 'Visual Studio MSBuild is required to build MilkDrop.' }
$msbuild = Join-Path $vs 'MSBuild/Current/Bin/amd64/MSBuild.exe'
$solution = Join-Path $milkdropBuildSource 'milkdrop2-musikcube.sln'
$previousCompilerOptions = $env:CL
try {
    $env:CL = '/I"{0}" {1}' -f $include, $previousCompilerOptions
    Invoke-Checked $msbuild $solution /restore /p:RestorePackagesConfig=true /m /nologo /verbosity:minimal /p:Configuration=Release /p:Platform=x64 "/p:MusikcubeOutput=$bin/" "/p:MusikcoreSdk=$((Resolve-Path -LiteralPath $SdkPrefix).Path)"
} finally {
    $env:CL = $previousCompilerOptions
}
foreach ($asset in 'plugins/milkdrop2.dll', 'plugins/Milkdrop2', 'D3DX9_43.dll', 'D3DCompiler_43.dll') {
    if (!(Test-Path -LiteralPath (Join-Path $bin $asset))) {
        throw "MilkDrop build did not stage $asset under $bin"
    }
}
