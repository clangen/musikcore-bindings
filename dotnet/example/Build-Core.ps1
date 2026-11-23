param(
    [string]$CoreSource = 'https://github.com/clangen/musikcube.git',
    [string]$VendorDirectory,
    [string]$MilkdropSource
)
$ErrorActionPreference = 'Stop'
$pin = '0f64e26d853f641bbd30c5e803722183e449573d'
$work = Join-Path $PSScriptRoot '.work'
$source = Join-Path $work 'core'
$build = Join-Path $work 'core-build'
$stage = Join-Path $work 'native'
function Invoke-Checked {
    param([string]$Program, [Parameter(ValueFromRemainingArguments)][string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with $LASTEXITCODE" }
}

New-Item -ItemType Directory -Path $work -Force | Out-Null
if (!(Test-Path (Join-Path $source '.git'))) {
    Invoke-Checked git -C $work init core
}
Invoke-Checked git -C $source fetch --no-tags $CoreSource $pin
Invoke-Checked git -C $source checkout --detach $pin
Invoke-Checked git -C $source submodule update --init --recursive
if ($VendorDirectory) {
    $vendor = (Resolve-Path -LiteralPath $VendorDirectory).Path
    $targetVendor = Join-Path $source 'vendor'
    New-Item -ItemType Directory -Path $targetVendor -Force | Out-Null
    foreach ($part in 'include', 'win64') {
        Copy-Item -LiteralPath (Join-Path $vendor $part) -Destination $targetVendor -Recurse -Force
    }
} elseif (!(Test-Path (Join-Path $source 'vendor/win64/dll'))) {
    Invoke-Checked node (Join-Path $source 'script/build-vendor-libraries-windows.js')
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -property installationPath
$cmake = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmake) {
    $cmakeExe = $cmake.Source
} else {
    $cmakeExe = Join-Path $vs 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
}
Invoke-Checked $cmakeExe --preset windows-x64 -S $source -B $build '-DBUILD_TESTING=OFF' "-DMUSIKCUBE_RUNTIME_OUTPUT_DIRECTORY=$work/core-output"
Invoke-Checked $cmakeExe --build $build --config Release --target musikcore --parallel 6
$prefix = Join-Path $work 'core-install'
Invoke-Checked $cmakeExe --install $build --config Release --prefix $prefix --component musikcoreSDK
Invoke-Checked $cmakeExe --install $build --config Release --prefix $prefix --component musikcorePlugins
if (!$MilkdropSource) {
    $sibling = Join-Path $PSScriptRoot '../../../milkdrop2-musikcube'
    if (Test-Path (Join-Path $sibling 'milkdrop2-musikcube.sln')) {
        $MilkdropSource = $sibling
    }
}
if ($MilkdropSource) {
    $milkdropSourcePath = (Resolve-Path -LiteralPath $MilkdropSource).Path
    $milkdropRevision = (& git -C $milkdropSourcePath rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0) { throw "Cannot resolve the MilkDrop checkout revision" }
    $milkdropBuildSource = Join-Path $work "milkdrop-$milkdropRevision"
    if (!(Test-Path (Join-Path $milkdropBuildSource '.git'))) {
        Invoke-Checked git clone --local --no-checkout $milkdropSourcePath $milkdropBuildSource
        Invoke-Checked git -C $milkdropBuildSource checkout --detach $milkdropRevision
    }
    $patch = Join-Path $PSScriptRoot 'Milkdrop-relative-resources.patch'
    $renderer = Join-Path $milkdropBuildSource 'vis_milk2/plugin.cpp'
    if (!(Select-String -Quiet -SimpleMatch -LiteralPath $renderer 'GetPluginsDirPath(), SUBDIR')) {
        Invoke-Checked git -C $milkdropBuildSource apply --unidiff-zero $patch
    }
    $milkdrop = Join-Path $milkdropBuildSource 'milkdrop2-musikcube.sln'
    $msbuild = Join-Path $vs 'MSBuild/Current/Bin/amd64/MSBuild.exe'
    $previousCompilerOptions = $env:CL
    try {
        $env:CL = '/I"{0}" {1}' -f (Join-Path $source 'src'), $previousCompilerOptions
        Invoke-Checked $msbuild $milkdrop /restore /p:RestorePackagesConfig=true /m /nologo /verbosity:minimal /p:Configuration=Release /p:Platform=x64 "/p:MusikcubeOutput=$prefix/bin/"
    } finally {
        $env:CL = $previousCompilerOptions
    }
}

New-Item -ItemType Directory -Path $stage -Force | Out-Null
Get-ChildItem -LiteralPath (Join-Path $prefix 'bin') | Copy-Item -Destination $stage -Recurse -Force
Write-Host "Staged the native stack in $stage"
