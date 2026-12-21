param(
    [Parameter(Mandatory = $true)]
    [string]$ProjectFile,
    [Parameter(Mandatory = $true)]
    [string]$ModulePath,
    [string]$ModuleId = "",
    [Parameter(Mandatory = $true)]
    [string]$OutputPath,
    [string]$BuildId = "development"
)

$ErrorActionPreference = "Stop"
if (-not (Test-Path -LiteralPath $ProjectFile -PathType Leaf)) {
    throw "项目描述不存在: $ProjectFile"
}
if (-not (Test-Path -LiteralPath $ModulePath -PathType Leaf)) {
    throw "项目模块不存在: $ModulePath"
}

$project = Get-Content -Raw -Encoding UTF8 -LiteralPath $ProjectFile | ConvertFrom-Json
$projectId = if ($project.PSObject.Properties.Name -contains "projectId") {
    [string]$project.projectId
} else {
    [string]$project.name
}
if (-not $projectId) {
    throw "项目描述缺少 projectId: $ProjectFile"
}
$runtimeModules = @($project.runtime.modules)
if ($runtimeModules.Count -eq 0) {
    throw "项目描述缺少 runtime.modules: $ProjectFile"
}
if (-not $ModuleId) {
    $ModuleId = [string]$runtimeModules[0].id
}
if (@($runtimeModules | Where-Object { [string]$_.id -eq $ModuleId }).Count -eq 0) {
    throw "项目描述未声明 runtime module id [$ModuleId]: $ProjectFile"
}

$outputDirectory = Split-Path -Parent $OutputPath
if ($outputDirectory) {
    New-Item -ItemType Directory -Force -Path $outputDirectory | Out-Null
}
$outputFull = [System.IO.Path]::GetFullPath($OutputPath)
$outputDirectoryFull = Split-Path -Parent $outputFull
$moduleFile = Get-Item -LiteralPath $ModulePath
$outputPrefix = [System.IO.Path]::GetFullPath($outputDirectoryFull).TrimEnd('\', '/') +
    [System.IO.Path]::DirectorySeparatorChar
$moduleFullPath = [System.IO.Path]::GetFullPath($moduleFile.FullName)
if (-not $moduleFullPath.StartsWith($outputPrefix, [StringComparison]::OrdinalIgnoreCase)) {
    throw "Runtime 模块必须位于 runtime manifest 所在目录或其子目录: $ModulePath"
}
$relativeModulePath = $moduleFullPath.Substring($outputPrefix.Length).Replace('\', '/')

$existingModules = @()
if (Test-Path -LiteralPath $outputFull -PathType Leaf) {
    try {
        $existing = Get-Content -Raw -Encoding UTF8 -LiteralPath $outputFull | ConvertFrom-Json
        if ($existing.schemaVersion -eq 1 -and [string]$existing.projectId -eq $projectId) {
            $existingModules = @($existing.modules | Where-Object { [string]$_.id -ne $ModuleId })
        }
    } catch {
        $existingModules = @()
    }
}
$currentModule = [ordered]@{
    id = $ModuleId
    path = $relativeModulePath
    entry = "DSM_ProjectModule_GetApi"
    abiMajor = 1
    abiMinor = 0
}
$mergedModules = @($existingModules) + @($currentModule)
$manifestModules = @(
    foreach ($declared in $runtimeModules) {
        $declaredId = [string]$declared.id
        $entry = $mergedModules | Where-Object { [string]$_.id -eq $declaredId } | Select-Object -First 1
        if ($entry) { $entry }
    }
)
$manifest = [ordered]@{
    schemaVersion = 1
    projectId = $projectId
    target = [ordered]@{
        os = "windows"
        architecture = "x64"
    }
    engineApi = 1
    engineBuildId = $BuildId
    modules = @($manifestModules)
}

$manifest | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 -LiteralPath $outputFull

$moduleBase = $moduleFile.BaseName
foreach ($sidecarName in @(
        "$moduleBase.lib",
        "$moduleBase.exp",
        "$moduleBase.ilk",
        "compile.$moduleBase.pdb")) {
    $sidecarPath = Join-Path $outputDirectoryFull $sidecarName
    if (Test-Path -LiteralPath $sidecarPath -PathType Leaf) {
        Remove-Item -LiteralPath $sidecarPath -Force
    }
}
