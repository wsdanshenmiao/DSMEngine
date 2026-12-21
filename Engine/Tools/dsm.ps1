[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [ValidateSet("check", "build", "run", "editor", "validate", "plugin")]
    [string]$Command,

    [Parameter(Position = 1)]
    [string]$ProjectFile = "",

    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",

    [switch]$Capture,
    [string]$PluginId = "",
    [string]$PluginRoot = "",
    [string]$Scene = "",
    [switch]$Deferred,
    [switch]$DebugLayer,
    [switch]$Headless,

    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$ForwardArguments = @()
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
$configDirectory = $Configuration + $(if ($Capture) { "-Capture" } else { "" })
$engineBinDirectory = Join-Path $repoRoot "Engine/Binaries/$configDirectory"
$runtimeHost = Join-Path $engineBinDirectory "DSMEngine.exe"
$editorHost = Join-Path $engineBinDirectory "DSMEditorHost.exe"

function Assert-ExitCode([int]$Code, [string]$Message) {
    if ($Code -ne 0) {
        throw "$Message (exit=$Code)"
    }
}

function Resolve-ProjectPath([string]$Value) {
    if ([string]::IsNullOrWhiteSpace($Value)) {
        throw "命令 $Command 需要项目描述文件"
    }
    $candidate = if ([System.IO.Path]::IsPathRooted($Value)) {
        $Value
    } elseif (Test-Path -LiteralPath $Value -PathType Leaf) {
        (Resolve-Path -LiteralPath $Value).Path
    } else {
        Join-Path $repoRoot $Value
    }
    $full = [System.IO.Path]::GetFullPath($candidate)
    $repoPrefix = [System.IO.Path]::GetFullPath($repoRoot).TrimEnd('\', '/') +
        [System.IO.Path]::DirectorySeparatorChar
    if (-not $full.StartsWith($repoPrefix, [StringComparison]::OrdinalIgnoreCase) -or
        -not (Test-Path -LiteralPath $full -PathType Leaf)) {
        throw "项目描述不存在或越出仓库: $Value"
    }
    return $full
}

function Get-ProjectContext {
    $projectPath = Resolve-ProjectPath $ProjectFile
    $descriptor = Get-Content -Raw -Encoding UTF8 -LiteralPath $projectPath | ConvertFrom-Json
    if ($descriptor.schemaVersion -ne 1 -or
        [string]::IsNullOrWhiteSpace([string]$descriptor.projectId) -or
        -not $descriptor.runtime -or -not $descriptor.runtime.modules) {
        throw "项目描述必须使用 schemaVersion=1 并提供 projectId/runtime.modules: $projectPath"
    }
    $projectRoot = Split-Path -Parent $projectPath
    $projectBase = [System.IO.Path]::GetFileNameWithoutExtension($projectPath)
    $projectBinDirectory = Join-Path $projectRoot "Binaries/$configDirectory"
    $runtimeManifest = Join-Path $projectBinDirectory "$projectBase.runtime.json"
    $moduleTargets = @(
        $descriptor.runtime.modules | ForEach-Object { [string]$_.target }
    )

    $declaredPluginIds = @()
    if ($descriptor.editor -and $descriptor.editor.plugins) {
        $declaredPluginIds = @(
            $descriptor.editor.plugins | ForEach-Object { [string]$_.id }
        )
    }
    $pluginEntries = @()
    $pluginSourceRoot = Join-Path $projectRoot "Plugins"
    if (Test-Path -LiteralPath $pluginSourceRoot -PathType Container) {
        foreach ($manifestFile in @(
                Get-ChildItem -LiteralPath $pluginSourceRoot -Recurse -Filter "*.dsmplugin.json" -File |
                    Sort-Object FullName)) {
            $manifest = Get-Content -Raw -Encoding UTF8 -LiteralPath $manifestFile.FullName | ConvertFrom-Json
            $id = [string]$manifest.id
            if ($declaredPluginIds -contains $id) {
                $pluginEntries += [pscustomobject]@{
                    Id = $id
                    Target = [string]$manifest.buildTarget
                    Folder = $manifestFile.Directory.Name
                    Directory = Join-Path $projectBinDirectory "EditorPlugins/$($manifestFile.Directory.Name)"
                }
            }
        }
    }
    foreach ($declaredId in $declaredPluginIds) {
        if (@($pluginEntries | Where-Object { $_.Id -eq $declaredId }).Count -eq 0) {
            throw "项目声明的 Editor 插件没有源码 manifest: $declaredId"
        }
    }

    return [pscustomobject]@{
        Path = $projectPath
        Root = $projectRoot
        Descriptor = $descriptor
        RuntimeManifest = $runtimeManifest
        ModuleTargets = $moduleTargets
        Plugins = $pluginEntries
        ProjectBinDirectory = $projectBinDirectory
    }
}

function Invoke-Check($Context) {
    $verifyScript = Join-Path $PSScriptRoot "VerifyModuleGraph.ps1"
    & $verifyScript -ProjectFile $Context.Path
    Assert-ExitCode $LASTEXITCODE "模块图检查失败"
    & (Join-Path $PSScriptRoot "CheckShaderIncludes.ps1")
    Assert-ExitCode $LASTEXITCODE "Shader include 检查失败"
    $contentRoot = Join-Path $Context.Root ([string]$Context.Descriptor.runtime.contentRoot)
    if (-not (Test-Path -LiteralPath $contentRoot -PathType Container)) {
        throw "项目 Content 根不存在: $contentRoot"
    }
    $startupScene = [string]$Context.Descriptor.runtime.startupScene
    if ($startupScene) {
        if (-not $startupScene.StartsWith("/Game/", [StringComparison]::Ordinal) -or
            -not $startupScene.EndsWith(".dsmscene", [StringComparison]::OrdinalIgnoreCase)) {
            throw "startupScene 必须使用 /Game/ 下的 .dsmscene: $startupScene"
        }
        $scenePath = Join-Path $contentRoot (
            ($startupScene.Substring(6) -replace '/', [System.IO.Path]::DirectorySeparatorChar))
        if (-not (Test-Path -LiteralPath $scenePath -PathType Leaf)) {
            throw "startupScene 不存在: $scenePath"
        }
    }
    Write-Output "项目检查通过: $($Context.Path)"
}

function Find-CMake {
    $candidates = @(
        (Join-Path $env:ProgramFiles "Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"),
        (Join-Path $env:ProgramFiles "Microsoft Visual Studio/18/Professional/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"),
        (Join-Path $env:ProgramFiles "Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe")
    )
    $path = $candidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
        Select-Object -First 1
    if (-not $path) {
        $command = Get-Command cmake -ErrorAction Stop
        $path = $command.Source
    }
    return $path
}

function Invoke-Build($Context) {
    Invoke-Check $Context
    $targets = @("DSMEngineHost", "DSMEditorHost") +
        @($Context.ModuleTargets) + @($Context.Plugins | ForEach-Object { $_.Target })
    $presetBase = $Context.Descriptor.displayName.ToLowerInvariant()
    if ($Context.Root -like '*GaussianSplatting') { $presetBase = "gaussiansplatting" }
    $preset = $presetBase + $(if ($Capture) { "-capture" } else { "" })
    $cmake = Find-CMake
    & $cmake --preset $preset
    Assert-ExitCode $LASTEXITCODE "CMake 配置失败: $preset"
    $buildDirectory = Join-Path $repoRoot "build/cmake/$preset"
    $buildArguments = @(
        "--build", $buildDirectory,
        "--config", $Configuration,
        "--target"
    ) + @($targets) + @("--parallel")
    & $cmake @buildArguments
    Assert-ExitCode $LASTEXITCODE "CMake 构建失败: $($targets -join ', ')"
}

function Assert-RuntimeArtifacts($Context) {
    foreach ($artifact in @($runtimeHost, $editorHost, $Context.RuntimeManifest)) {
        if (-not (Test-Path -LiteralPath $artifact -PathType Leaf)) {
            throw "运行产物不存在，请先构建项目: $artifact"
        }
    }
}

function Invoke-RuntimeHost($Context, [bool]$ValidateOnly) {
    Assert-RuntimeArtifacts $Context
    $arguments = @(
        "--project", $Context.Path,
        "--runtime-manifest", $Context.RuntimeManifest
    )
    if ($Capture) { $arguments += "--no-streamline" }
    if ($Deferred) { $arguments += "--deferred" }
    if ($DebugLayer) { $arguments += "--debug-layer" }
    if ($Scene) { $arguments += @("--scene", $Scene) }
    if ($ValidateOnly) { $arguments += "--validate-runtime" }
    $arguments += @($ForwardArguments)
    & $runtimeHost @arguments
    Assert-ExitCode $LASTEXITCODE "Runtime Host 执行失败"
}

function Invoke-EditorHost($Context, [bool]$ValidateOnly) {
    Assert-RuntimeArtifacts $Context
    $arguments = @(
        "--project", $Context.Path,
        "--runtime-manifest", $Context.RuntimeManifest
    )
    if ($ValidateOnly -or $Headless) { $arguments += "--headless" }
    if ($ValidateOnly) { $arguments += "--validate-project" }
    if ($Scene) { $arguments += @("--scene", $Scene) }
    $arguments += @($ForwardArguments)
    & $editorHost @arguments
    Assert-ExitCode $LASTEXITCODE "Editor Host 执行失败"
}

function Invoke-PluginValidation($Context) {
    if ([string]::IsNullOrWhiteSpace($PluginId)) {
        throw "plugin 命令需要 -PluginId"
    }
    if (-not (Test-Path -LiteralPath $editorHost -PathType Leaf)) {
        throw "DSMEditorHost.exe 不存在: $editorHost"
    }
    $root = $PluginRoot
    if (-not $root -and $Context) {
        $entry = $Context.Plugins | Where-Object { $_.Id -eq $PluginId } |
            Select-Object -First 1
        if ($entry) { $root = $entry.Directory }
    }
    if (-not $root) {
        $root = Join-Path $engineBinDirectory "EditorPlugins"
    }
    $rootFull = if ([System.IO.Path]::IsPathRooted($root)) {
        [System.IO.Path]::GetFullPath($root)
    } else {
        [System.IO.Path]::GetFullPath((Join-Path $repoRoot $root))
    }
    & $editorHost --headless --plugin-root $rootFull --validate-plugin $PluginId
    Assert-ExitCode $LASTEXITCODE "插件验证失败: $PluginId"
}

$context = $null
if ($Command -ne "plugin" -or $ProjectFile) {
    $context = Get-ProjectContext
}

switch ($Command) {
    "check" {
        Invoke-Check $context
    }
    "build" {
        Invoke-Build $context
    }
    "run" {
        Invoke-RuntimeHost $context $false
    }
    "editor" {
        Invoke-EditorHost $context $false
    }
    "validate" {
        Invoke-Check $context
        Invoke-RuntimeHost $context $true
        Invoke-EditorHost $context $true
        foreach ($plugin in $context.Plugins) {
            $savedPluginId = $PluginId
            $PluginId = $plugin.Id
            Invoke-PluginValidation $context
            $PluginId = $savedPluginId
        }
    }
    "plugin" {
        Invoke-PluginValidation $context
    }
}
