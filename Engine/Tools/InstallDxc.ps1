param(
    [string]$Root = "",
    [string]$Version = "1.8.2405",
    [string]$Destination = "",
    [switch]$Force
)

$ErrorActionPreference = "Stop"
if (-not $Root) {
    $Root = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
}
$repoRoot = (Resolve-Path -LiteralPath $Root).Path

$releases = @{
    "1.8.2405" = [ordered]@{
        url = "https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2405/dxc_2024_05_24.zip"
        sha256 = "8d2656e9523e7b3b7c41159237d74f89cc98034056f61f568b8841da0449c965"
    }
}
if (-not $releases.ContainsKey($Version)) {
    throw "不支持的 DXC 版本: $Version"
}
$release = $releases[$Version]
if (-not $Destination) {
    $Destination = Join-Path $repoRoot "build/dependencies/dxc-$Version"
}
$destinationFull = [System.IO.Path]::GetFullPath($Destination)
$required = @(
    "include/dxcapi.h",
    "lib/dxcompiler.lib",
    "bin/dxcompiler.dll",
    "bin/dxil.dll"
)
$complete = $true
foreach ($relative in $required) {
    if (-not (Test-Path -LiteralPath (Join-Path $destinationFull $relative) -PathType Leaf)) {
        $complete = $false
        break
    }
}
if ($complete -and -not $Force) {
    Write-Output "DXC $Version 已就绪: $destinationFull"
    exit 0
}

$downloadRoot = Join-Path $repoRoot "build/downloads"
$dependencyRoot = Join-Path $repoRoot "build/dependencies"
New-Item -ItemType Directory -Force -Path $downloadRoot | Out-Null
New-Item -ItemType Directory -Force -Path $dependencyRoot | Out-Null
$archive = Join-Path $downloadRoot "dxc-$Version.zip"
if (-not (Test-Path -LiteralPath $archive -PathType Leaf) -or $Force) {
    Invoke-WebRequest -Uri $release.url -OutFile $archive
}
$actualHash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
if ($actualHash -ne $release.sha256) {
    throw "DXC 压缩包校验失败: expected=$($release.sha256) actual=$actualHash"
}

$extractRoot = Join-Path $dependencyRoot (".dxc-extract-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $extractRoot | Out-Null
try {
    Expand-Archive -LiteralPath $archive -DestinationPath $extractRoot -Force
    $compiler = Get-ChildItem -LiteralPath $extractRoot -Recurse -Filter "dxcompiler.dll" -File |
        Where-Object { $_.Directory.Name -eq "bin" } |
        Select-Object -First 1
    if (-not $compiler) {
        throw "DXC 压缩包中没有 bin/dxcompiler.dll"
    }
    $kitRoot = Split-Path -Parent $compiler.Directory.FullName
    if (Test-Path -LiteralPath $destinationFull) {
        $dependencyPrefix = [System.IO.Path]::GetFullPath($dependencyRoot).TrimEnd('\', '/') +
            [System.IO.Path]::DirectorySeparatorChar
        if (-not $destinationFull.StartsWith($dependencyPrefix, [StringComparison]::OrdinalIgnoreCase)) {
            throw "拒绝覆盖 build/dependencies 之外的 DXC 目录: $destinationFull"
        }
        Remove-Item -LiteralPath $destinationFull -Recurse -Force
    }
    New-Item -ItemType Directory -Force -Path $destinationFull | Out-Null
    foreach ($child in Get-ChildItem -LiteralPath $kitRoot -Force) {
        Copy-Item -LiteralPath $child.FullName -Destination (Join-Path $destinationFull $child.Name) -Recurse -Force
    }
    $metadata = [ordered]@{
        version = $Version
        sha256 = $release.sha256
        source = $release.url
    }
    [System.IO.File]::WriteAllText(
        (Join-Path $destinationFull "dxc.json"),
        (($metadata | ConvertTo-Json) + "`n"),
        [System.Text.UTF8Encoding]::new($false))
    Write-Output "DXC $Version 已安装: $destinationFull"
}
finally {
    $extractFull = [System.IO.Path]::GetFullPath($extractRoot)
    $dependencyPrefix = [System.IO.Path]::GetFullPath($dependencyRoot).TrimEnd('\', '/') +
        [System.IO.Path]::DirectorySeparatorChar
    if ($extractFull.StartsWith($dependencyPrefix, [StringComparison]::OrdinalIgnoreCase) -and
        (Test-Path -LiteralPath $extractFull)) {
        Remove-Item -LiteralPath $extractFull -Recurse -Force
    }
}
