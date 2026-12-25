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
    if (-not (Test-Path -LiteralPath $full -PathType Leaf)) {
        throw "项目描述不存在: $Value"
    }
    if (-not [string]::Equals(
            [System.IO.Path]::GetExtension($full),
            '.dsmproj',
            [StringComparison]::OrdinalIgnoreCase)) {
        throw "项目描述必须使用 .dsmproj 扩展名: $Value"
    }
    return $full
}

function Get-ProjectPaths {
    $projectPath = Resolve-ProjectPath $ProjectFile
    $projectRoot = Split-Path -Parent $projectPath
    $projectBase = [System.IO.Path]::GetFileNameWithoutExtension($projectPath)
    $projectBinDirectory = Join-Path $projectRoot "Binaries/$configDirectory"
    $runtimeManifest = Join-Path $projectBinDirectory "$projectBase.runtime.json"

    return [pscustomobject]@{
        Path = $projectPath
        Root = $projectRoot
        RuntimeManifest = $runtimeManifest
        ProjectBinDirectory = $projectBinDirectory
    }
}

function Invoke-Check($Context, [switch]$SkipRuntimeManifest) {
    $verifyScript = Join-Path $PSScriptRoot "VerifyModuleGraph.ps1"
    $verifyArguments = @{
        ProjectFile = $Context.Path
        ConfigurationDirectory = $configDirectory
        SkipRuntimeManifest = $SkipRuntimeManifest
    }
    $projectManifest = Join-Path $repoRoot "build/cmake/project/generated/dsm_modules.json"
    if (Test-Path -LiteralPath $projectManifest -PathType Leaf) {
        $verifyArguments.Manifest = $projectManifest
    }
    & $verifyScript @verifyArguments
    if (-not $?) { throw "模块图检查失败" }
    & (Join-Path $PSScriptRoot "CheckShaderIncludes.ps1")
    if (-not $?) { throw "Shader include 检查失败" }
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

function Invoke-Configure($Context) {
    $cmake = Find-CMake
    $streamline = if ($Capture) { "OFF" } else { "ON" }
    $configureArguments = @(
        "--preset", "project",
        "-DDSM_PROJECT_FILE=$($Context.Path)",
        "-DDSM_ENABLE_STREAMLINE=$streamline"
    )
    & $cmake @configureArguments
    Assert-ExitCode $LASTEXITCODE "CMake 配置失败: project"
}

function Invoke-Build($Context) {
    Invoke-Configure $Context
    Invoke-Check $Context -SkipRuntimeManifest
    $buildPreset = if ($Configuration -eq "Debug") {
        "project-debug"
    } else {
        "project-release"
    }
    $cmake = Find-CMake
    & $cmake --build --preset $buildPreset
    Assert-ExitCode $LASTEXITCODE "CMake 构建失败: $buildPreset"
    Invoke-Check $Context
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

function Invoke-PluginValidation {
    if ([string]::IsNullOrWhiteSpace($PluginId)) {
        throw "plugin 命令需要 -PluginId"
    }
    if (-not (Test-Path -LiteralPath $editorHost -PathType Leaf)) {
        throw "DSMEditorHost.exe 不存在: $editorHost"
    }
    $root = $PluginRoot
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
if ($Command -ne "plugin") {
    $context = Get-ProjectPaths
}

switch ($Command) {
    "check" {
        Invoke-Configure $context
        Invoke-Check $context -SkipRuntimeManifest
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
        Invoke-Configure $context
        Invoke-Check $context
        Invoke-RuntimeHost $context $true
        Invoke-EditorHost $context $true
    }
    "plugin" {
        Invoke-PluginValidation
    }
}
