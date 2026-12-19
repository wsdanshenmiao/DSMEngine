[CmdletBinding()]
param(
    [string]$RepositoryRoot = "",

    [ValidatePattern("^[A-Za-z0-9_.-]+$")]
    [string]$Project = "PBR",

    [string[]]$Pack = @(),

    [switch]$All,

    [string]$OutputDirectory = "",

    [string]$ContentRoot = "",

    [string]$ManifestPath = ""
)

$ErrorActionPreference = "Stop"

if ($All -and $Pack.Count -gt 0) {
    throw "-All 与 -Pack 不能同时使用"
}
if (-not $All -and $Pack.Count -eq 0) {
    throw "必须指定 -All 或至少一个 -Pack"
}

if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = Join-Path $PSScriptRoot ".."
}
$repoRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path

if ([string]::IsNullOrWhiteSpace($ManifestPath)) {
    $ManifestPath = Join-Path $repoRoot "Projects\$Project\Config\AssetPacks.json"
}
if ([string]::IsNullOrWhiteSpace($ContentRoot)) {
    $ContentRoot = Join-Path $repoRoot "Projects\$Project\Content"
}
if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $repoRoot "artifacts\asset-packs"
}

$manifestFile = (Resolve-Path -LiteralPath $ManifestPath).Path
$contentRootPath = (Resolve-Path -LiteralPath $ContentRoot).Path
$outputRootPath = if ([System.IO.Path]::IsPathRooted($OutputDirectory)) {
    [System.IO.Path]::GetFullPath($OutputDirectory)
}
else {
    [System.IO.Path]::GetFullPath(
        (Join-Path (Get-Location) $OutputDirectory))
}
$manifest = Get-Content -Raw -Encoding utf8 -LiteralPath $manifestFile | ConvertFrom-Json

if ($manifest.schemaVersion -ne 1) {
    throw "不支持的 Asset Pack 清单版本: $($manifest.schemaVersion)"
}
if ([string]$manifest.project -cne $Project) {
    throw "清单项目 $($manifest.project) 与请求项目 $Project 不一致"
}

$availablePacks = @($manifest.packs.PSObject.Properties.Name)
$selectedPacks = if ($All) { $availablePacks } else { @($Pack) }
foreach ($packName in $selectedPacks) {
    if ($availablePacks -cnotcontains $packName) {
        throw "Asset Pack 清单中不存在包: $packName"
    }
}

$utf8NoBom = [System.Text.UTF8Encoding]::new($false)
$fixedTimestamp = [System.DateTimeOffset]::new(
    1980, 1, 1, 0, 0, 0, [System.TimeSpan]::Zero)

function Convert-ToArchivePath {
    param([Parameter(Mandatory = $true)][string]$Value)

    return $Value.Replace('\', '/')
}

function Test-PathWithinRoot {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Root
    )

    $rootPrefix = $Root.TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
    return $Path.StartsWith($rootPrefix, [StringComparison]::OrdinalIgnoreCase)
}

function Write-Utf8FileAtomically {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Text
    )

    $temporaryPath = "$Path.tmp-$PID"
    try {
        [System.IO.File]::WriteAllText($temporaryPath, $Text, $utf8NoBom)
        Move-Item -LiteralPath $temporaryPath -Destination $Path -Force
    }
    finally {
        if (Test-Path -LiteralPath $temporaryPath) {
            Remove-Item -LiteralPath $temporaryPath -Force
        }
    }
}

New-Item -ItemType Directory -Force -Path $outputRootPath | Out-Null

foreach ($packName in $selectedPacks) {
    $packConfig = $manifest.packs.PSObject.Properties[$packName].Value
    if ([string]::IsNullOrWhiteSpace([string]$packConfig.archive) -or
        [System.IO.Path]::GetFileName([string]$packConfig.archive) -ne
        [string]$packConfig.archive) {
        throw "$packName 的 archive 必须是不含目录的文件名"
    }

    $entries = [System.Collections.Generic.List[object]]::new()
    $entryPaths = [System.Collections.Generic.HashSet[string]]::new(
        [System.StringComparer]::OrdinalIgnoreCase)

    function Add-ArchiveEntry {
        param(
            [Parameter(Mandatory = $true)][string]$ArchivePath,
            [string]$SourcePath = "",
            [byte[]]$ContentBytes = $null
        )

        if ([string]::IsNullOrWhiteSpace($ArchivePath) -or
            $ArchivePath.StartsWith('/') -or
            $ArchivePath.Contains(':') -or
            @($ArchivePath.Split('/') | Where-Object {
                    [string]::IsNullOrEmpty($_) -or $_ -eq '.' -or $_ -eq '..'
                }).Count -gt 0) {
            throw "$packName 包含非法归档路径: $ArchivePath"
        }
        if (-not $entryPaths.Add($ArchivePath)) {
            throw "$packName 的归档路径重复: $ArchivePath"
        }

        $entries.Add([pscustomobject]@{
                ArchivePath = $ArchivePath
                SourcePath = $SourcePath
                ContentBytes = $ContentBytes
            })
    }

    foreach ($payloadValue in @($packConfig.payload)) {
        $payload = [string]$payloadValue
        if ([string]::IsNullOrWhiteSpace($payload)) {
            throw "$packName 的 payload 不能为空"
        }
        $sourcePath = [System.IO.Path]::GetFullPath(
            (Join-Path $contentRootPath $payload))
        if (-not (Test-Path -LiteralPath $sourcePath)) {
            throw "$packName 的 payload 不存在: $sourcePath；请先安装原始素材"
        }
        if (-not (Test-PathWithinRoot -Path $sourcePath -Root $contentRootPath)) {
            throw "$packName 的 payload 越出 Content 根: $payload"
        }

        $sourceItem = Get-Item -LiteralPath $sourcePath -Force
        if ($sourceItem.PSIsContainer) {
            $files = @(Get-ChildItem -LiteralPath $sourcePath -Recurse -File -Force |
                    Sort-Object -Property FullName)
            if ($files.Count -eq 0) {
                throw "$packName 的 payload 目录为空: $sourcePath"
            }
            foreach ($file in $files) {
                $relative = [System.IO.Path]::GetRelativePath(
                    $contentRootPath, $file.FullName)
                Add-ArchiveEntry -ArchivePath (Convert-ToArchivePath $relative) `
                    -SourcePath $file.FullName
            }
        }
        else {
            $relative = [System.IO.Path]::GetRelativePath(
                $contentRootPath, $sourceItem.FullName)
            Add-ArchiveEntry -ArchivePath (Convert-ToArchivePath $relative) `
                -SourcePath $sourceItem.FullName
        }
    }

    $noticeArchivePath = "External/ASSET-PACK-NOTICES/$packName.txt"
    $documentLines = @($packConfig.documents | ForEach-Object {
            "  - $_"
        })
    $noticeText = @(
        "DSMEngine Asset Pack Notice"
        "==========================="
        ""
        "Pack: $packName"
        "Version: $($packConfig.version)"
        "Archive: $($packConfig.archive)"
        "Project: $($manifest.project)"
        "Source: $($packConfig.source)"
        "Source URL: $($packConfig.sourceUrl)"
        "License: $($packConfig.license)"
        ""
        "Documents / attribution files:"
    ) + $documentLines + @(
        ""
        "This archive is a local reproducibility bundle. Publishing or redistributing"
        "requires separate review of every upstream license and dataset term."
    )
    Add-ArchiveEntry -ArchivePath $noticeArchivePath `
        -ContentBytes ($utf8NoBom.GetBytes(($noticeText -join "`n") + "`n"))

    foreach ($documentValue in @($packConfig.documents)) {
        $document = [string]$documentValue
        if (-not $entryPaths.Contains($document)) {
            throw "$packName 声明的许可或来源文件不在归档中: $document"
        }
    }

    $sortedEntries = @($entries | Sort-Object -Property ArchivePath -CaseSensitive)
    $archivePath = Join-Path $outputRootPath ([string]$packConfig.archive)
    $temporaryArchivePath = "$archivePath.tmp-$PID"
    $fileStream = $null
    $zipArchive = $null
    try {
        $fileStream = [System.IO.File]::Open(
            $temporaryArchivePath,
            [System.IO.FileMode]::Create,
            [System.IO.FileAccess]::Write,
            [System.IO.FileShare]::None)
        $zipArchive = [System.IO.Compression.ZipArchive]::new(
            $fileStream,
            [System.IO.Compression.ZipArchiveMode]::Create,
            $false)

        foreach ($entry in $sortedEntries) {
            $zipEntry = $zipArchive.CreateEntry(
                $entry.ArchivePath,
                [System.IO.Compression.CompressionLevel]::Optimal)
            $zipEntry.LastWriteTime = $fixedTimestamp

            $entryStream = $zipEntry.Open()
            try {
                if ($null -ne $entry.ContentBytes) {
                    $entryStream.Write(
                        $entry.ContentBytes, 0, $entry.ContentBytes.Length)
                }
                else {
                    $sourceStream = [System.IO.File]::OpenRead($entry.SourcePath)
                    try {
                        $sourceStream.CopyTo($entryStream)
                    }
                    finally {
                        $sourceStream.Dispose()
                    }
                }
            }
            finally {
                $entryStream.Dispose()
            }
        }

        $zipArchive.Dispose()
        $zipArchive = $null
        $fileStream.Dispose()
        $fileStream = $null
        Move-Item -LiteralPath $temporaryArchivePath -Destination $archivePath -Force
    }
    finally {
        if ($null -ne $zipArchive) {
            $zipArchive.Dispose()
        }
        if ($null -ne $fileStream) {
            $fileStream.Dispose()
        }
        if (Test-Path -LiteralPath $temporaryArchivePath) {
            Remove-Item -LiteralPath $temporaryArchivePath -Force
        }
    }

    $archiveItem = Get-Item -LiteralPath $archivePath
    $archiveHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $archivePath).
        Hash.ToLowerInvariant()
    $packConfig.size = [long]$archiveItem.Length
    $packConfig.sha256 = $archiveHash

    Write-Output ("已生成 {0}: {1} 字节, SHA-256 {2}, {3} 个文件" -f
        $packConfig.archive, $archiveItem.Length, $archiveHash, $sortedEntries.Count)
}

$checksumLines = [System.Collections.Generic.List[string]]::new()
foreach ($packProperty in $manifest.packs.PSObject.Properties) {
    $archiveName = [string]$packProperty.Value.archive
    $archivePath = Join-Path $outputRootPath $archiveName
    if (Test-Path -LiteralPath $archivePath -PathType Leaf) {
        $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $archivePath).
            Hash.ToLowerInvariant()
        $checksumLines.Add("$hash  $archiveName")
    }
}
if ($checksumLines.Count -gt 0) {
    $checksumPath = Join-Path $outputRootPath "SHA256SUMS.txt"
    Write-Utf8FileAtomically -Path $checksumPath `
        -Text (($checksumLines -join "`n") + "`n")
}

$manifestJson = ($manifest | ConvertTo-Json -Depth 20) + [Environment]::NewLine
Write-Utf8FileAtomically -Path $manifestFile -Text $manifestJson

Write-Output "已更新清单: $manifestFile"
