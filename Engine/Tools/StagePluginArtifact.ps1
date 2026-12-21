param(
    [Parameter(Mandatory = $true)]
    [string]$Target,
    [Parameter(Mandatory = $true)]
    [string]$ModulePath,
    [Parameter(Mandatory = $true)]
    [string]$SourceManifest,
    [Parameter(Mandatory = $true)]
    [string[]]$OutputDirectories,
    [string]$BuildId = "development"
)

$ErrorActionPreference = "Stop"
if (-not (Test-Path -LiteralPath $ModulePath -PathType Leaf)) {
    throw "插件模块不存在: $ModulePath"
}
if (-not (Test-Path -LiteralPath $SourceManifest -PathType Leaf)) {
    throw "插件源码 manifest 不存在: $SourceManifest"
}

$module = Get-Item -LiteralPath $ModulePath
$pdbPath = [System.IO.Path]::ChangeExtension($module.FullName, ".pdb")
$generator = Join-Path $PSScriptRoot "GeneratePluginManifest.ps1"
if (-not (Test-Path -LiteralPath $generator -PathType Leaf)) {
    throw "缺少插件 manifest 生成器: $generator"
}

foreach ($directory in $OutputDirectories) {
    if ([string]::IsNullOrWhiteSpace($directory)) {
        throw "插件输出目录不能为空: $Target"
    }
    $outputDirectory = [System.IO.Path]::GetFullPath($directory)
    [void](New-Item -ItemType Directory -Force -Path $outputDirectory)
    $stagedModule = Join-Path $outputDirectory $module.Name
    $sameFile = [string]::Equals(
        [System.IO.Path]::GetFullPath($module.FullName),
        [System.IO.Path]::GetFullPath($stagedModule),
        [StringComparison]::OrdinalIgnoreCase)
    if (-not $sameFile) {
        Copy-Item -LiteralPath $module.FullName -Destination $stagedModule -Force
    }
    if (Test-Path -LiteralPath $pdbPath -PathType Leaf) {
        $stagedPdb = Join-Path $outputDirectory ([System.IO.Path]::GetFileName($pdbPath))
        if (-not [string]::Equals(
                [System.IO.Path]::GetFullPath($pdbPath),
                [System.IO.Path]::GetFullPath($stagedPdb),
                [StringComparison]::OrdinalIgnoreCase)) {
            Copy-Item -LiteralPath $pdbPath -Destination $stagedPdb -Force
        }
    }
    $manifestOutput = Join-Path $outputDirectory "$Target.dsmplugin.json"
    $generatorArguments = @{
        SourceManifest = $SourceManifest
        ModulePath = $stagedModule
        OutputPath = $manifestOutput
        BuildId = $BuildId
    }
    & $generator @generatorArguments

    foreach ($sidecarName in @(
            "$Target.lib",
            "$Target.exp",
            "$Target.ilk",
            "compile.$Target.pdb")) {
        $sidecarPath = Join-Path $outputDirectory $sidecarName
        if (Test-Path -LiteralPath $sidecarPath -PathType Leaf) {
            Remove-Item -LiteralPath $sidecarPath -Force
        }
    }
}
