param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",
    [switch]$Capture
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
$configDirectory = $Configuration + $(if ($Capture) { "-Capture" } else { "" })
$binaryRoot = Join-Path $repoRoot "Engine/Binaries"
$configRoot = Join-Path $binaryRoot $configDirectory
$sdkRoot = Join-Path $configRoot "Sdk"
$includeRoot = Join-Path $sdkRoot "Include"
$dsmIncludeRoot = Join-Path $includeRoot "DSM"
$schemaRoot = Join-Path $sdkRoot "Schema"
$sampleRoot = Join-Path $sdkRoot "Samples/SamplePlugin"
$importRoot = Join-Path $configRoot "ImportLibs"

$binaryRootFull = [System.IO.Path]::GetFullPath($binaryRoot).TrimEnd('\', '/')
$configRootFull = [System.IO.Path]::GetFullPath($configRoot).TrimEnd('\', '/')
$configPrefix = $configRootFull + [System.IO.Path]::DirectorySeparatorChar
if (-not $configRootFull.StartsWith($binaryRootFull + [System.IO.Path]::DirectorySeparatorChar,
        [StringComparison]::OrdinalIgnoreCase)) {
    throw "SDK 配置目录越出 Engine/Binaries: $configRootFull"
}
foreach ($generatedDirectory in @($sdkRoot, $importRoot)) {
    $full = [System.IO.Path]::GetFullPath($generatedDirectory)
    if (-not $full.StartsWith($configPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "拒绝清理越界 SDK 路径: $full"
    }
    if (Test-Path -LiteralPath $full) {
        Remove-Item -LiteralPath $full -Recurse -Force
    }
}

foreach ($path in @($dsmIncludeRoot, $schemaRoot, $sampleRoot, $importRoot)) {
    New-Item -ItemType Directory -Force -Path $path | Out-Null
}

$includeFiles = @(
    "DSM/Engine/ModuleExport.h",
    "DSM/Engine/DSMEngineRuntimeApi.h",
    "DSM/ProjectModuleApi/DSMProjectModuleApi.h",
    "DSM/PluginApi/DSMPluginApi.h"
)
foreach ($relativeFile in $includeFiles) {
    $source = Join-Path $repoRoot "Engine/Source/Contracts/$relativeFile"
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        throw "SDK 公共头不存在: $source"
    }
    $destination = Join-Path $includeRoot $relativeFile
    $destinationDirectory = Split-Path -Parent $destination
    New-Item -ItemType Directory -Force -Path $destinationDirectory | Out-Null
    Copy-Item -LiteralPath $source -Destination $destination -Force
}

$moduleHeaderGroups = @(
    @{ Source = "Engine/Source/Runtime/Math/Public"; Destination = "Runtime/Math" },
    @{ Source = "Engine/Source/Runtime/Core/Public"; Destination = "Runtime/Core" },
    @{ Source = "Engine/Source/Runtime/Scene/Public"; Destination = "Runtime/Scene" },
    @{ Source = "Engine/Source/Runtime/EngineRuntime/Public"; Destination = "Runtime/EngineRuntime" }
)
foreach ($group in $moduleHeaderGroups) {
    $sourceRoot = Join-Path $repoRoot $group.Source
    $destinationRoot = Join-Path $includeRoot $group.Destination
    foreach ($header in @(Get-ChildItem -LiteralPath $sourceRoot -Recurse -File |
            Sort-Object FullName)) {
        $relative = [System.IO.Path]::GetRelativePath($sourceRoot, $header.FullName)
        $destination = Join-Path $destinationRoot $relative
        $destinationDirectory = Split-Path -Parent $destination
        New-Item -ItemType Directory -Force -Path $destinationDirectory | Out-Null
        Copy-Item -LiteralPath $header.FullName -Destination $destination -Force
    }
}

$schemaSourceRoot = Join-Path $repoRoot "Engine/Source/Contracts/DSM/Schema"
foreach ($schemaFile in @(Get-ChildItem -LiteralPath $schemaSourceRoot -Filter "*.schema.json" -File |
        Sort-Object Name)) {
    Copy-Item -LiteralPath $schemaFile.FullName -Destination $schemaRoot -Force
}

$sampleSource = Join-Path $repoRoot "Engine/Plugins/SamplePlugin"
foreach ($sampleFile in @(Get-ChildItem -LiteralPath $sampleSource -File |
        Sort-Object Name)) {
    Copy-Item -LiteralPath $sampleFile.FullName -Destination $sampleRoot -Force
}

$requiredImports = @("DSMEngineRuntime.lib", "DSMEditor.lib", "DSMImGui.lib")
foreach ($libraryName in $requiredImports) {
    $library = Join-Path $configRoot $libraryName
    if (-not (Test-Path -LiteralPath $library -PathType Leaf)) {
        throw "构建产物缺少 SDK 导入库: $library"
    }
    Copy-Item -LiteralPath $library -Destination (Join-Path $importRoot $libraryName) -Force
}

function Get-Sha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

$sdkFiles = @(
    Get-ChildItem -LiteralPath $sdkRoot -Recurse -File |
        Where-Object { $_.Name -ne "sdk.json" } |
        Sort-Object FullName |
        ForEach-Object {
            [ordered]@{
                path = ([System.IO.Path]::GetRelativePath($sdkRoot, $_.FullName) -replace '\\', '/')
                sha256 = Get-Sha256 $_.FullName
            }
        }
)
$importFiles = @(
    Get-ChildItem -LiteralPath $importRoot -File |
        Sort-Object Name |
        ForEach-Object {
            [ordered]@{
                path = $_.Name
                sha256 = Get-Sha256 $_.FullName
            }
        }
)
$manifest = [ordered]@{
    schemaVersion = 1
    configuration = $configDirectory
    include = @($sdkFiles)
    importLibs = @($importFiles)
}
[System.IO.File]::WriteAllText(
    (Join-Path $sdkRoot "sdk.json"),
    (($manifest | ConvertTo-Json -Depth 8) + "`n"),
    [System.Text.UTF8Encoding]::new($false))

Write-Output "SDK staged: $sdkRoot"
