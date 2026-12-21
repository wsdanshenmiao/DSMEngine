[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
$engineShaderRoot = Join-Path $repoRoot "Engine\Shaders"
$errors = [System.Collections.Generic.List[string]]::new()

function Test-VirtualInclude {
    param(
        [string]$IncludePath,
        [string]$ProjectRoot,
        [bool]$IsEngineShader,
        [string]$SourceFile,
        [int]$LineNumber
    )

    $mountRoot = $null
    $relative = $null
    if ($IncludePath.StartsWith("/EngineShaders/", [StringComparison]::Ordinal)) {
        $mountRoot = $engineShaderRoot
        $relative = $IncludePath.Substring("/EngineShaders/".Length)
    }
    elseif (-not $IsEngineShader -and
        $IncludePath.StartsWith("/GameShaders/", [StringComparison]::Ordinal)) {
        $mountRoot = Join-Path $ProjectRoot "Shaders"
        $relative = $IncludePath.Substring("/GameShaders/".Length)
    }
    else {
        $expected = if ($IsEngineShader) {
            "/EngineShaders/"
        }
        else {
            "/GameShaders/ or /EngineShaders/"
        }
        $errors.Add(
            "${SourceFile}:${LineNumber}: include must use $expected, actual: $IncludePath")
        return
    }

    $segments = $relative.Split('/')
    if ($segments.Count -eq 0 -or ($segments | Where-Object {
            [string]::IsNullOrEmpty($_) -or $_ -eq "." -or $_ -eq ".."
        }).Count -gt 0) {
        $errors.Add("${SourceFile}:${LineNumber}: include contains invalid path segment: $IncludePath")
        return
    }

    $candidate = [System.IO.Path]::GetFullPath(
        (Join-Path $mountRoot ([string]::Join([System.IO.Path]::DirectorySeparatorChar, $segments))))
    $mountPrefix = [System.IO.Path]::GetFullPath($mountRoot).TrimEnd('\', '/') +
        [System.IO.Path]::DirectorySeparatorChar
    if (-not $candidate.StartsWith($mountPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        $errors.Add("${SourceFile}:${LineNumber}: include escapes virtual mount root: $IncludePath")
        return
    }
    if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) {
        $errors.Add("${SourceFile}:${LineNumber}: include file not found: $IncludePath")
    }
}

function Test-ShaderTree {
    param(
        [string]$ShaderRoot,
        [string]$ProjectRoot,
        [bool]$IsEngineShader
    )

    if (-not (Test-Path -LiteralPath $ShaderRoot -PathType Container)) {
        $errors.Add("Shader directory not found: $ShaderRoot")
        return
    }

    $files = Get-ChildItem $ShaderRoot -Recurse -File -Include "*.hlsl", "*.hlsli", "*.h"
    foreach ($file in $files) {
        $sourceFile = $file.FullName
        $lineNumber = 0
        foreach ($line in Get-Content -LiteralPath $file.FullName -Encoding utf8) {
            ++$lineNumber
            $match = [regex]::Match($line, '^\s*#include\s+["<]([^">]+)[">]')
            if (-not $match.Success) {
                continue
            }
            Test-VirtualInclude -IncludePath $match.Groups[1].Value `
                -ProjectRoot $ProjectRoot -IsEngineShader $IsEngineShader `
                -SourceFile $sourceFile -LineNumber $lineNumber
        }
    }
}

Test-ShaderTree -ShaderRoot $engineShaderRoot -ProjectRoot $null -IsEngineShader $true
$projectDirectories = Get-ChildItem (Join-Path $repoRoot "Projects") -Directory
foreach ($projectDirectory in $projectDirectories) {
    Test-ShaderTree -ShaderRoot (Join-Path $projectDirectory.FullName "Shaders") `
        -ProjectRoot $projectDirectory.FullName -IsEngineShader $false
}

if ($errors.Count -gt 0) {
    foreach ($errorMessage in $errors) {
        [Console]::Error.WriteLine($errorMessage)
    }
    throw "Shader include validation failed"
}

Write-Output "Shader include validation passed"
