<#
.SYNOPSIS
执行白名单验证 gate，保存完整日志和 status.raw.json，只输出简短摘要。
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [ValidateSet(
        "docs",
        "shader-includes",
        "module-graph",
        "project-check",
        "project-build",
        "project-validate",
        "sdk-sample",
        "cmake-build"
    )]
    [string]$Gate,

    [string]$Target,

    [string]$ProjectFile,

    [string]$Preset = "engine",

    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",

    [string]$Task = "manual",

    [string]$OutputRoot = ".tmp/verification",

    [string]$RepositoryRoot
)

$ErrorActionPreference = "Stop"
$utf8NoBom = [System.Text.UTF8Encoding]::new($false)
if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
}
else {
    $RepositoryRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path
}

function Assert-SafeName {
    param(
        [Parameter(Mandatory = $true)][string]$Value,
        [Parameter(Mandatory = $true)][string]$Label
    )

    if ($Value -notmatch '^[A-Za-z0-9_.-]+$') {
        throw "$Label 只允许字母、数字、点、下划线和连字符: $Value"
    }
}

function ConvertTo-Slug {
    param(
        [Parameter(Mandatory = $true)][string]$Value,
        [Parameter(Mandatory = $true)][string]$Fallback
    )

    $slug = ($Value.ToLowerInvariant() -replace '[^a-z0-9._-]+', '-').Trim('-')
    if ([string]::IsNullOrWhiteSpace($slug)) {
        return $Fallback
    }
    return $slug
}

function Assert-PathWithinRoot {
    param(
        [Parameter(Mandatory = $true)][string]$Root,
        [Parameter(Mandatory = $true)][string]$Candidate,
        [Parameter(Mandatory = $true)][string]$Label
    )

    $rootFull = [System.IO.Path]::GetFullPath($Root).TrimEnd('\', '/')
    $candidateFull = [System.IO.Path]::GetFullPath($Candidate)
    $prefix = $rootFull + [System.IO.Path]::DirectorySeparatorChar
    if ($candidateFull -eq $rootFull -or
        -not $candidateFull.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "$Label 必须位于仓库目录内且不能是仓库根目录: $candidateFull"
    }
    return $candidateFull
}

function Resolve-ProjectFile {
    param([Parameter(Mandatory = $true)][string]$Value)

    $candidate = if ([System.IO.Path]::IsPathRooted($Value)) {
        $Value
    }
    else {
        Join-Path $RepositoryRoot $Value
    }
    $fullPath = Assert-PathWithinRoot -Root $RepositoryRoot -Candidate $candidate `
        -Label "ProjectFile"
    if (-not (Test-Path -LiteralPath $fullPath -PathType Leaf)) {
        throw "项目描述不存在: $fullPath"
    }
    return $fullPath
}

function Get-CommandExecutable {
    param([Parameter(Mandatory = $true)][string]$Name)

    if ([System.IO.Path]::IsPathRooted($Name)) {
        if (-not (Test-Path -LiteralPath $Name -PathType Leaf)) {
            return $null
        }
        return $Name
    }
    $command = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($null -eq $command) {
        return $null
    }
    return $command.Source
}

function Format-CommandArgument {
    param([Parameter(Mandatory = $true)][string]$Value)

    if ($Value -notmatch '[\s"]') {
        return $Value
    }
    return '"' + ($Value -replace '"', '\"') + '"'
}

function Get-RepoRelativePath {
    param([Parameter(Mandatory = $true)][string]$Path)

    return ([System.IO.Path]::GetRelativePath($RepositoryRoot, $Path) -replace '\\', '/')
}

function Find-CMakeExecutable {
    $candidates = @(
        (Join-Path $env:ProgramFiles "Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"),
        (Join-Path $env:ProgramFiles "Microsoft Visual Studio/18/Professional/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"),
        (Join-Path $env:ProgramFiles "Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe")
    )
    foreach ($candidate in $candidates) {
        if (Test-Path -LiteralPath $candidate -PathType Leaf) {
            return $candidate
        }
    }
    $command = Get-Command cmake -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($null -eq $command) {
        return "cmake"
    }
    return $command.Source
}

function Get-KeyDiagnostics {
    param(
        [Parameter(Mandatory = $true)][string[]]$LogPaths,
        [int]$Limit = 8
    )

    $results = [System.Collections.Generic.List[string]]::new()
    $seen = [System.Collections.Generic.HashSet[string]]::new(
        [StringComparer]::Ordinal)
    $pattern = '(?i)(error|fatal|failed|failure|exception|LNK\d{4}|\bC\d{4}\b)'

    foreach ($logPath in $LogPaths) {
        if (-not (Test-Path -LiteralPath $logPath -PathType Leaf)) {
            continue
        }
        $matches = Select-String -LiteralPath $logPath -Pattern $pattern `
            -Encoding utf8 | Select-Object -First $Limit
        foreach ($match in $matches) {
            $line = $match.Line.Trim()
            if (-not [string]::IsNullOrWhiteSpace($line) -and $seen.Add($line)) {
                $results.Add($line)
                if ($results.Count -ge $Limit) {
                    return @($results)
                }
            }
        }
    }

    foreach ($logPath in $LogPaths) {
        if (-not (Test-Path -LiteralPath $logPath -PathType Leaf)) {
            continue
        }
        $tail = Get-Content -LiteralPath $logPath -Encoding utf8 `
            -Tail $Limit -ErrorAction SilentlyContinue
        foreach ($rawLine in @($tail)) {
            $line = ([string]$rawLine).Trim()
            if (-not [string]::IsNullOrWhiteSpace($line) -and $seen.Add($line)) {
                $results.Add($line)
                if ($results.Count -ge $Limit) {
                    return @($results)
                }
            }
        }
    }
    return @($results)
}

$currentPowerShell = (Get-Process -Id $PID).Path
if ([string]::IsNullOrWhiteSpace($currentPowerShell)) {
    throw "无法确定当前 PowerShell 可执行文件路径"
}

$gateLabel = $Gate
$commandSpec = $null
switch ($Gate) {
    "docs" {
        $commandSpec = @{
            FileName = "git"
            Arguments = @("-C", $RepositoryRoot, "diff", "--check")
        }
    }
    "shader-includes" {
        $scriptPath = Join-Path $RepositoryRoot "Engine\Tools\CheckShaderIncludes.ps1"
        if (-not (Test-Path -LiteralPath $scriptPath -PathType Leaf)) {
            throw "缺少 Shader 检查脚本: $scriptPath"
        }
        $commandSpec = @{
            FileName = $currentPowerShell
            DisplayName = "pwsh"
            Arguments = @(
                "-NoLogo", "-NoProfile", "-NonInteractive",
                "-File", $scriptPath
            )
        }
    }
    "module-graph" {
        $scriptPath = Join-Path $RepositoryRoot "Engine\Tools\VerifyModuleGraph.ps1"
        $arguments = @(
            "-NoLogo", "-NoProfile", "-NonInteractive",
            "-File", $scriptPath
        )
        if (-not [string]::IsNullOrWhiteSpace($ProjectFile)) {
            $resolvedProject = Resolve-ProjectFile $ProjectFile
            $arguments += @("-ProjectFile", $resolvedProject)
        }
        $commandSpec = @{
            FileName = $currentPowerShell
            DisplayName = "pwsh"
            Arguments = $arguments
        }
    }
    "project-check" {
        if ([string]::IsNullOrWhiteSpace($ProjectFile)) {
            throw "Gate project-check 需要 -ProjectFile"
        }
        $resolvedProject = Resolve-ProjectFile $ProjectFile
        $relativeProject = [System.IO.Path]::GetRelativePath(
            $RepositoryRoot, $resolvedProject)
        $scriptPath = Join-Path $RepositoryRoot "Engine\Tools\dsm.ps1"
        $gateLabel = "project-check:" + (Split-Path $resolvedProject -LeafBase)
        $commandSpec = @{
            FileName = $currentPowerShell
            DisplayName = "pwsh"
            Arguments = @(
                "-NoLogo", "-NoProfile", "-NonInteractive",
                "-File", $scriptPath, "check", $relativeProject
            )
        }
    }
    "project-build" {
        if ([string]::IsNullOrWhiteSpace($ProjectFile)) {
            throw "Gate project-build 需要 -ProjectFile"
        }
        $resolvedProject = Resolve-ProjectFile $ProjectFile
        $relativeProject = [System.IO.Path]::GetRelativePath(
            $RepositoryRoot, $resolvedProject)
        $scriptPath = Join-Path $RepositoryRoot "Engine\Tools\dsm.ps1"
        $projectBaseName = Split-Path $resolvedProject -LeafBase
        $gateLabel = "project-build:${projectBaseName}:${Configuration}"
        $commandSpec = @{
            FileName = $currentPowerShell
            DisplayName = "pwsh"
            Arguments = @(
                "-NoLogo", "-NoProfile", "-NonInteractive",
                "-File", $scriptPath, "build", $relativeProject,
                "-Configuration", $Configuration
            )
        }
    }
    "project-validate" {
        if ([string]::IsNullOrWhiteSpace($ProjectFile)) {
            throw "Gate project-validate 需要 -ProjectFile"
        }
        $resolvedProject = Resolve-ProjectFile $ProjectFile
        $relativeProject = [System.IO.Path]::GetRelativePath(
            $RepositoryRoot, $resolvedProject)
        $scriptPath = Join-Path $RepositoryRoot "Engine\Tools\dsm.ps1"
        $gateLabel = "project-validate:" + (Split-Path $resolvedProject -LeafBase)
        $commandSpec = @{
            FileName = $currentPowerShell
            DisplayName = "pwsh"
            Arguments = @(
                "-NoLogo", "-NoProfile", "-NonInteractive",
                "-File", $scriptPath, "validate", $relativeProject,
                "-Configuration", $Configuration
            )
        }
    }
    "sdk-sample" {
        $scriptPath = Join-Path $RepositoryRoot "Engine\Tools\VerifySdkSample.ps1"
        $gateLabel = "sdk-sample:${Configuration}"
        $commandSpec = @{
            FileName = $currentPowerShell
            DisplayName = "pwsh"
            Arguments = @(
                "-NoLogo", "-NoProfile", "-NonInteractive",
                "-File", $scriptPath,
                "-Configuration", $Configuration
            )
        }
    }
    "cmake-build" {
        if ([string]::IsNullOrWhiteSpace($Target)) {
            throw "Gate cmake-build 需要 -Target"
        }
        Assert-SafeName -Value $Target -Label "Target"
        Assert-SafeName -Value $Preset -Label "Preset"
        $buildDirectory = Join-Path $RepositoryRoot "build\cmake\$Preset"
        $gateLabel = "cmake-build:${Preset}:${Target}:${Configuration}"
        $commandSpec = @{
            FileName = (Find-CMakeExecutable)
            Arguments = @(
                "--build", $buildDirectory,
                "--config", $Configuration,
                "--target", $Target,
                "--parallel"
            )
        }
    }
}

$outputCandidate = if ([System.IO.Path]::IsPathRooted($OutputRoot)) {
    $OutputRoot
}
else {
    Join-Path $RepositoryRoot $OutputRoot
}
$outputFull = Assert-PathWithinRoot -Root $RepositoryRoot `
    -Candidate $outputCandidate -Label "OutputRoot"
$taskSlug = ConvertTo-Slug -Value $Task -Fallback "manual"
$gateSlug = ConvertTo-Slug -Value $gateLabel -Fallback $Gate
$runId = (Get-Date -Format "yyyyMMdd-HHmmss") + "-" +
    [Guid]::NewGuid().ToString("N").Substring(0, 8)
$runDirectory = Join-Path $outputFull (Join-Path $taskSlug (Join-Path $gateSlug $runId))
[void](New-Item -ItemType Directory -Force -Path $runDirectory)

$stdoutLog = Join-Path $runDirectory "stdout.log"
$stderrLog = Join-Path $runDirectory "stderr.log"
$statusPath = Join-Path $runDirectory "status.raw.json"
[System.IO.File]::WriteAllText($stdoutLog, "", $utf8NoBom)
[System.IO.File]::WriteAllText($stderrLog, "", $utf8NoBom)

$displayExecutable = if ($commandSpec.ContainsKey("DisplayName")) {
    $commandSpec.DisplayName
}
else {
    $commandSpec.FileName
}
$displayCommand = @(
    $displayExecutable
    $commandSpec.Arguments | ForEach-Object { Format-CommandArgument ([string]$_) }
) -join " "
$startedAt = [DateTimeOffset]::UtcNow
$stopwatch = [System.Diagnostics.Stopwatch]::StartNew()
$processExitCode = 0
$status = "pass"
$scriptExitCode = 0
$diagnostics = [System.Collections.Generic.List[string]]::new()

try {
    $executable = Get-CommandExecutable $commandSpec.FileName
    if ([string]::IsNullOrWhiteSpace($executable)) {
        $status = "blocked"
        $scriptExitCode = 2
        $processExitCode = 2
        $diagnostics.Add("未找到命令: $($commandSpec.FileName)")
    }
    else {
        $startInfo = [System.Diagnostics.ProcessStartInfo]::new()
        $startInfo.FileName = $executable
        $startInfo.WorkingDirectory = $RepositoryRoot
        $startInfo.UseShellExecute = $false
        $startInfo.RedirectStandardOutput = $true
        $startInfo.RedirectStandardError = $true
        foreach ($argument in $commandSpec.Arguments) {
            [void]$startInfo.ArgumentList.Add([string]$argument)
        }

        $process = [System.Diagnostics.Process]::new()
        $process.StartInfo = $startInfo
        $stdoutStream = [System.IO.File]::Open(
            $stdoutLog,
            [System.IO.FileMode]::Truncate,
            [System.IO.FileAccess]::Write,
            [System.IO.FileShare]::Read)
        $stderrStream = [System.IO.File]::Open(
            $stderrLog,
            [System.IO.FileMode]::Truncate,
            [System.IO.FileAccess]::Write,
            [System.IO.FileShare]::Read)
        try {
            if (-not $process.Start()) {
                throw "无法启动命令: $displayCommand"
            }
            $stdoutCopy = $process.StandardOutput.BaseStream.CopyToAsync($stdoutStream)
            $stderrCopy = $process.StandardError.BaseStream.CopyToAsync($stderrStream)
            $process.WaitForExit()
            [void]$stdoutCopy.GetAwaiter().GetResult()
            [void]$stderrCopy.GetAwaiter().GetResult()
            $processExitCode = $process.ExitCode
        }
        finally {
            $stdoutStream.Dispose()
            $stderrStream.Dispose()
            $process.Dispose()
        }

        if ($processExitCode -ne 0) {
            $status = "fail"
            $scriptExitCode = 1
            $diagnostics.AddRange(
                [string[]](Get-KeyDiagnostics -LogPaths @($stderrLog, $stdoutLog)))
        }
    }
}
catch {
    $status = "blocked"
    $scriptExitCode = 2
    $processExitCode = 2
    $diagnostics.Add($_.Exception.Message)
}
finally {
    $stopwatch.Stop()
}

$endedAt = [DateTimeOffset]::UtcNow
$statusDocument = [ordered]@{
    gate = $gateLabel
    status = $status
    cwd = $RepositoryRoot
    command = $displayCommand
    started_at = $startedAt.ToString("o")
    ended_at = $endedAt.ToString("o")
    exit_code = $processExitCode
    artifacts = @(
        Get-RepoRelativePath $stdoutLog
        Get-RepoRelativePath $stderrLog
    )
    diagnostics = @($diagnostics)
}
[System.IO.File]::WriteAllText(
    $statusPath,
    (($statusDocument | ConvertTo-Json -Depth 6) + "`n"),
    $utf8NoBom)

Write-Output ("[{0}] {1} (exit={2}, {3:n2}s)" -f
    $status.ToUpperInvariant(), $gateLabel, $processExitCode,
    $stopwatch.Elapsed.TotalSeconds)
Write-Output ("status: {0}" -f (Get-RepoRelativePath $statusPath))
Write-Output ("stdout: {0}" -f (Get-RepoRelativePath $stdoutLog))
Write-Output ("stderr: {0}" -f (Get-RepoRelativePath $stderrLog))
if ($status -ne "pass" -and $diagnostics.Count -gt 0) {
    Write-Output "diagnostics:"
    foreach ($diagnostic in $diagnostics) {
        Write-Output ("  - {0}" -f $diagnostic)
    }
}
exit $scriptExitCode
