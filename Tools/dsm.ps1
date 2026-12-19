[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [ValidateSet("check", "build", "run", "assets")]
    [string]$Command,

    [Parameter(Position = 1)]
    [string]$ProjectFile = "",

    [ValidateSet("xmake", "cmake")]
    [string]$BuildSystem = "xmake",

    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",

    [string]$Project = "",

    [string]$Pack = "",

    [switch]$All,

    [string]$Archive = "",

    [switch]$Force,

    [switch]$DryRun,

    [switch]$NoExtract
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path

if ($Command -eq "assets") {
    if ($ProjectFile -notin @("status", "fetch")) {
        throw "assets 子命令必须是 status 或 fetch"
    }
    $assetProject = if ([string]::IsNullOrWhiteSpace($Project)) {
        Join-Path $repoRoot "Projects\PBR\PBR.dsmproj"
    }
    else {
        $Project
    }
    $fetchParameters = @{
        Project = $assetProject
        Archive = $Archive
        Force = $Force
        DryRun = $DryRun
        NoExtract = $NoExtract
    }
    if ($ProjectFile -eq "status") {
        $fetchParameters.DryRun = $true
        if ([string]::IsNullOrWhiteSpace($Pack)) {
            $fetchParameters.All = $true
        }
        else {
            $fetchParameters.Pack = $Pack
        }
    }
    elseif ($All) {
        $fetchParameters.All = $true
    }
    elseif (-not [string]::IsNullOrWhiteSpace($Pack)) {
        $fetchParameters.Pack = $Pack
    }
    else {
        throw "assets fetch 需要 -Pack <name> 或 -All"
    }

    & (Join-Path $PSScriptRoot "FetchAssets.ps1") @fetchParameters
    exit $LASTEXITCODE
}

if ([string]::IsNullOrWhiteSpace($ProjectFile)) {
    throw "$Command 需要项目描述文件路径"
}

$engineDescriptorPath = Join-Path $repoRoot "Engine\Engine.dsmengine.json"
if (-not (Test-Path -LiteralPath $engineDescriptorPath -PathType Leaf)) {
    throw "Engine descriptor 不存在: $engineDescriptorPath"
}
$descriptorPath = (Resolve-Path (Join-Path (Get-Location) $ProjectFile)).Path
$descriptor = Get-Content -Raw -LiteralPath $descriptorPath | ConvertFrom-Json
$projectRoot = Split-Path -Parent $descriptorPath
$projectName = [string]$descriptor.name
$targetName = [string]$descriptor.startupTarget

if ([string]::IsNullOrWhiteSpace($projectName) -or [string]::IsNullOrWhiteSpace($targetName)) {
    throw "项目描述必须包含 name 和 startupTarget: $descriptorPath"
}
if ($descriptor.schemaVersion -ne 2) {
    throw "不支持的 .dsmproj schemaVersion=$($descriptor.schemaVersion)，当前只支持 2"
}
if ([string]$descriptor.engine -ne "DSMEngine") {
    throw "项目使用了不支持的 Engine: $($descriptor.engine)"
}

function Resolve-GamePath([string]$value) {
    if ([string]::IsNullOrWhiteSpace($value)) { return $null }
    if (-not $value.StartsWith('/Game/', [StringComparison]::Ordinal)) {
        throw "项目资产路径必须使用 /Game/ 虚拟根: $value"
    }
    $segments = $value.Substring(6).Split('/')
    if ($segments.Count -eq 0 -or ($segments | Where-Object {
            [string]::IsNullOrEmpty($_) -or $_ -eq '.' -or $_ -eq '..'
        }).Count -gt 0) {
        throw "项目虚拟路径包含非法路径段: $value"
    }
    $relative = [string]::Join([System.IO.Path]::DirectorySeparatorChar, $segments)
    $contentRoot = Join-Path $projectRoot 'Content'
    $resolved = [System.IO.Path]::GetFullPath((Join-Path $contentRoot $relative))
    $relativeToContent = [System.IO.Path]::GetRelativePath($contentRoot, $resolved)
    if ($relativeToContent -eq '..' -or $relativeToContent.StartsWith('..' + [System.IO.Path]::DirectorySeparatorChar)) {
        throw "项目虚拟路径越出 Content 根: $value"
    }
    return $resolved
}

$sceneVirtualPath = [string]$descriptor.startupScene
if (-not $sceneVirtualPath.EndsWith('.dsmscene', [StringComparison]::OrdinalIgnoreCase)) {
    throw "startupScene 必须是 .dsmscene: $sceneVirtualPath"
}
$scenePath = Resolve-GamePath $sceneVirtualPath
if (-not (Test-Path -LiteralPath $scenePath -PathType Leaf)) {
    throw "startupScene 不存在: $scenePath"
}

foreach ($root in @('Content', 'Shaders')) {
    $rootPath = Join-Path $projectRoot $root
    if (-not (Test-Path -LiteralPath $rootPath -PathType Container)) {
        throw "项目目录缺少 $root : $rootPath"
    }
}

& (Join-Path $PSScriptRoot "CheckShaderIncludes.ps1")

if ($Command -eq "check") {
    Write-Output ("项目检查通过: {0}`n项目根: {1}`n目标: {2}`n启动场景: {3}" -f
        $descriptorPath, $projectRoot, $targetName, $descriptor.startupScene)
    exit 0
}

Push-Location $repoRoot
try {
    if ($BuildSystem -eq "xmake") {
        & xmake f -m $Configuration.ToLowerInvariant()
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & xmake build $targetName
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    else {
        # CMakePresets 使用 Visual Studio 18 生成器；优先选择 VS 自带 CMake，
        # 避免 PATH 中较旧的 CMake 不识别该生成器。
        $vsCMakeCandidates = @(
            (Join-Path $env:ProgramFiles "Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"),
            (Join-Path $env:ProgramFiles "Microsoft Visual Studio\18\Professional\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"),
            (Join-Path $env:ProgramFiles "Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe")
        )
        $cmakePath = $vsCMakeCandidates |
            Where-Object { Test-Path -LiteralPath $_ } |
            Select-Object -First 1
        if ([string]::IsNullOrWhiteSpace($cmakePath)) {
            $cmakeCommand = Get-Command cmake -ErrorAction SilentlyContinue
            if ($null -eq $cmakeCommand) {
                throw "未找到支持 Visual Studio 18 的 CMake。请安装 Visual Studio CMake 工具。"
            }
            $cmakePath = $cmakeCommand.Source
        }
        $preset = switch ($targetName) {
            "PBR" { "pbr" }
            "RayTracing" { "raytracing" }
            "GaussianSplatting" { "gaussiansplatting" }
            default { throw "没有为目标 $targetName 配置 CMake preset" }
        }
        & $cmakePath --preset $preset
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        $buildDir = Join-Path $repoRoot "build\cmake\$preset"
        & $cmakePath --build $buildDir --config $Configuration --target $targetName --parallel
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    if ($Command -eq "build") { exit 0 }

    $binary = Join-Path $projectRoot ("Binaries\{0}\{1}.exe" -f $Configuration, $targetName)
    if (-not (Test-Path -LiteralPath $binary -PathType Leaf)) {
        throw "目标构建后仍不存在: $binary"
    }
    Push-Location $projectRoot
    try {
        & $binary --project $descriptorPath
        $result = $LASTEXITCODE
    }
    finally {
        Pop-Location
    }
    exit $result
}
finally {
    Pop-Location
}
