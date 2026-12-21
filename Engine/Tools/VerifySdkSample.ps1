param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",
    [switch]$Capture
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
$configDirectory = $Configuration + $(if ($Capture) { "-Capture" } else { "" })
$sdkRoot = Join-Path $repoRoot "Engine/Binaries/$configDirectory/Sdk"
$sampleRoot = Join-Path $sdkRoot "Samples/SamplePlugin"
$includeRoot = Join-Path $sdkRoot "Include"
$verificationRoot = Join-Path $repoRoot "build/verification"
$outputRoot = Join-Path $verificationRoot "sdk-sample/$configDirectory"

if (-not (Test-Path -LiteralPath (Join-Path $includeRoot "DSM/PluginApi/DSMPluginApi.h") -PathType Leaf)) {
    throw "SDK 尚未 staging，请先运行 Engine/Tools/StageSdk.ps1 -Configuration $Configuration"
}
if (-not (Test-Path -LiteralPath (Join-Path $sampleRoot "SamplePlugin.cpp") -PathType Leaf)) {
    throw "SDK 样例源码不存在: $sampleRoot"
}

$verificationFull = [System.IO.Path]::GetFullPath($verificationRoot).TrimEnd('\', '/') +
    [System.IO.Path]::DirectorySeparatorChar
$outputFull = [System.IO.Path]::GetFullPath($outputRoot)
if (-not $outputFull.StartsWith($verificationFull, [StringComparison]::OrdinalIgnoreCase)) {
    throw "SDK 样例输出目录越出 build/verification: $outputFull"
}
if (Test-Path -LiteralPath $outputFull) {
    Remove-Item -LiteralPath $outputFull -Recurse -Force
}
[void](New-Item -ItemType Directory -Force -Path $outputFull)

$sourceFile = Join-Path $sampleRoot "SamplePlugin.cpp"
$sourceManifest = Join-Path $sampleRoot "SamplePlugin.dsmplugin.json"
$moduleFile = Join-Path $outputFull "DSMSamplePlugin.dll"
$pdbFile = Join-Path $outputFull "DSMSamplePlugin.pdb"
$implibFile = Join-Path $outputFull "DSMSamplePlugin.lib"

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio/Installer/vswhere.exe"
    if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
        throw "未找到 vswhere.exe，无法初始化 MSVC 环境"
    }
    $vswhereArguments = @(
        "-latest",
        "-products",
        "*",
        "-requires",
        "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
        "-property",
        "installationPath"
    )
    $installation = & $vswhere @vswhereArguments
    if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($installation)) {
        throw "未找到带 MSVC x64 工具链的 Visual Studio 安装"
    }
    $devShell = Join-Path ([string]$installation).Trim() "Common7/Tools/Launch-VsDevShell.ps1"
    if (-not (Test-Path -LiteralPath $devShell -PathType Leaf)) {
        throw "缺少 Launch-VsDevShell.ps1: $devShell"
    }
    & $devShell -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
}

$cl = (Get-Command cl.exe -ErrorAction Stop).Source
$clArguments = @(
    "/nologo",
    "/std:c++latest",
    "/EHsc",
    "/utf-8",
    "/LD",
    "/DDSM_PLUGIN_BUILD",
    "/I$includeRoot",
    "/Fo$outputFull\",
    "/Fe$moduleFile",
    $sourceFile,
    "/link",
    "/DEBUG",
    "/PDB:$pdbFile",
    "/IMPLIB:$implibFile"
)
& $cl @clArguments
if ($LASTEXITCODE -ne 0) {
    throw "SDK 样例独立编译失败，退出码 $LASTEXITCODE"
}

$stageArguments = @{
    Target = "DSMSamplePlugin"
    ModulePath = $moduleFile
    SourceManifest = $sourceManifest
    OutputDirectories = @($outputFull)
    BuildId = "development"
}
& (Join-Path $PSScriptRoot "StagePluginArtifact.ps1") @stageArguments

$dumpbin = (Get-Command dumpbin.exe -ErrorAction Stop).Source
$dependencies = & $dumpbin /nologo /dependents $moduleFile
if ($LASTEXITCODE -ne 0) {
    throw "dumpbin 检查失败，退出码 $LASTEXITCODE"
}
$dependencyText = $dependencies -join "`n"
foreach ($forbidden in @("DSMEditor.dll", "DSMImGui.dll", "DSMEngineRuntime.dll")) {
    if ($dependencyText -match [regex]::Escape($forbidden)) {
        throw "SDK 样例不得依赖 $forbidden"
    }
}

$hostExecutable = Join-Path $repoRoot "Engine/Binaries/$configDirectory/DSMEditorHost.exe"
if (-not (Test-Path -LiteralPath $hostExecutable -PathType Leaf)) {
    throw "DSMEditorHost.exe 不存在: $hostExecutable"
}
& $hostExecutable --headless --plugin-root $outputFull --validate-plugin dsm.sample-plugin
if ($LASTEXITCODE -ne 0) {
    throw "SDK 样例加载验证失败，退出码 $LASTEXITCODE"
}

Write-Output "SDK 样例验证通过：$moduleFile"
