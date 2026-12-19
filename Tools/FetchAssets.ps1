[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$Project,

    [string]$Pack = "",

    [switch]$All,

    [string]$Archive = "",

    [switch]$Force,

    [switch]$DryRun,

    [switch]$NoExtract,

    [string]$RepositoryRoot = ""
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.IO.Compression.FileSystem

if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = Join-Path $PSScriptRoot ".."
}
$repoRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path

function Resolve-InputPath {
    param(
        [Parameter(Mandatory = $true)][string]$Value,
        [switch]$AllowRepositoryRelative
    )

    $candidates = [System.Collections.Generic.List[string]]::new()
    if ([System.IO.Path]::IsPathRooted($Value)) {
        $candidates.Add([System.IO.Path]::GetFullPath($Value))
    }
    else {
        $candidates.Add([System.IO.Path]::GetFullPath(
                (Join-Path (Get-Location) $Value)))
        if ($AllowRepositoryRelative) {
            $candidates.Add([System.IO.Path]::GetFullPath(
                    (Join-Path $repoRoot $Value)))
        }
    }
    foreach ($candidate in $candidates) {
        if (Test-Path -LiteralPath $candidate -PathType Leaf) {
            return (Resolve-Path -LiteralPath $candidate).Path
        }
    }
    throw "文件不存在: $Value"
}

function Resolve-RepositoryPath {
    param(
        [Parameter(Mandatory = $true)][string]$RelativePath,
        [Parameter(Mandatory = $true)][string]$Root
    )

    if ([string]::IsNullOrWhiteSpace($RelativePath) -or
        [System.IO.Path]::IsPathRooted($RelativePath)) {
        throw "清单路径必须是仓库相对路径: $RelativePath"
    }
    $fullPath = [System.IO.Path]::GetFullPath(
        (Join-Path $Root $RelativePath))
    $rootPrefix = $Root.TrimEnd('\', '/') +
        [System.IO.Path]::DirectorySeparatorChar
    if (-not $fullPath.StartsWith(
            $rootPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "清单路径越出仓库根: $RelativePath"
    }
    return $fullPath
}

function Get-Sha256 {
    param([Parameter(Mandatory = $true)][string]$Path)

    return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).
        Hash.ToLowerInvariant()
}

function Test-ArchiveMatchesManifest {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)]$PackConfig,
        [switch]$Detailed
    )

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return $false
    }
    $item = Get-Item -LiteralPath $Path
    if ([long]$item.Length -ne [long]$PackConfig.size) {
        if ($Detailed) {
            throw "归档大小不匹配: 期望 $($PackConfig.size)，实际 $($item.Length)"
        }
        return $false
    }
    $actualHash = Get-Sha256 -Path $Path
    $expectedHash = ([string]$PackConfig.sha256).ToLowerInvariant()
    if ($expectedHash -notmatch '^[0-9a-f]{64}$') {
        throw "包 $Pack 的清单 SHA-256 无效: $expectedHash"
    }
    if ($actualHash -cne $expectedHash) {
        if ($Detailed) {
            throw "归档 SHA-256 不匹配: 期望 $expectedHash，实际 $actualHash"
        }
        return $false
    }
    return $true
}

function Read-InstalledState {
    param([Parameter(Mandatory = $true)][string]$Path)

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return [ordered]@{
            schemaVersion = 1
            project = [string]$manifest.project
            packs = [ordered]@{}
        }
    }
    $state = Get-Content -Raw -Encoding utf8 -LiteralPath $Path |
        ConvertFrom-Json -AsHashtable
    if ($null -eq $state -or
        $state.schemaVersion -ne 1 -or
        $null -eq $state.packs) {
        throw "安装记录格式无效: $Path"
    }
    return $state
}

function Write-InstalledState {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)]$State
    )

    $directory = Split-Path -Parent $Path
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    $temporaryPath = "$Path.tmp-$PID"
    $utf8NoBom = [System.Text.UTF8Encoding]::new($false)
    try {
        $json = ($State | ConvertTo-Json -Depth 20) + [Environment]::NewLine
        [System.IO.File]::WriteAllText($temporaryPath, $json, $utf8NoBom)
        Move-Item -LiteralPath $temporaryPath -Destination $Path -Force
    }
    finally {
        if (Test-Path -LiteralPath $temporaryPath) {
            Remove-Item -LiteralPath $temporaryPath -Force
        }
    }
}

function Test-InstalledPack {
    param(
        [Parameter(Mandatory = $true)]$State,
        [Parameter(Mandatory = $true)][string]$PackName,
        [Parameter(Mandatory = $true)]$PackConfig,
        [Parameter(Mandatory = $true)][string]$InstallRootPath
    )

    if (-not $State.packs.Contains($PackName)) {
        return $false
    }
    $record = $State.packs[$PackName]
    if ([string]$record.sha256 -cne [string]$PackConfig.sha256 -or
        [long]$record.size -ne [long]$PackConfig.size -or
        [string]$record.version -cne [string]$PackConfig.version) {
        return $false
    }
    foreach ($payload in @($PackConfig.payload)) {
        $target = Join-Path $InstallRootPath ([string]$payload)
        if (-not (Test-Path -LiteralPath $target)) {
            return $false
        }
    }
    $notice = Join-Path $InstallRootPath "External\ASSET-PACK-NOTICES\$PackName.txt"
    return (Test-Path -LiteralPath $notice -PathType Leaf)
}

function Get-ManualInstallCommand {
    param(
        [Parameter(Mandatory = $true)][string]$ProjectPath,
        [Parameter(Mandatory = $true)][string]$PackName,
        [Parameter(Mandatory = $true)][string]$ArchiveName
    )

    return ".\Tools\FetchAssets.ps1 -Project `"$ProjectPath`" -Pack $PackName -Archive .\artifacts\asset-packs\$ArchiveName"
}

$projectPath = Resolve-InputPath -Value $Project -AllowRepositoryRelative
$descriptor = Get-Content -Raw -Encoding utf8 -LiteralPath $projectPath |
    ConvertFrom-Json
if ($descriptor.schemaVersion -ne 2 -or
    [string]::IsNullOrWhiteSpace([string]$descriptor.name)) {
    throw "项目描述无效: $projectPath"
}
$projectName = [string]$descriptor.name
$projectRoot = Split-Path -Parent $projectPath
$expectedContentRoot = [System.IO.Path]::GetFullPath(
    (Join-Path $projectRoot "Content"))

$manifestPath = Join-Path $projectRoot "Config\AssetPacks.json"
if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) {
    throw "Asset Pack 清单不存在: $manifestPath"
}
$manifest = Get-Content -Raw -Encoding utf8 -LiteralPath $manifestPath |
    ConvertFrom-Json
if ($manifest.schemaVersion -ne 1) {
    throw "不支持的 Asset Pack 清单版本: $($manifest.schemaVersion)"
}
if ([string]$manifest.project -cne $projectName) {
    throw "清单项目 $($manifest.project) 与项目描述 $projectName 不一致"
}

$availablePacks = @($manifest.packs.PSObject.Properties.Name)
if ($All -and -not [string]::IsNullOrWhiteSpace($Pack)) {
    throw "-All 与 -Pack 不能同时使用"
}
if (-not $All -and [string]::IsNullOrWhiteSpace($Pack)) {
    throw "必须指定 -Pack 或 -All"
}
if (-not [string]::IsNullOrWhiteSpace($Archive) -and $All) {
    throw "-Archive 只能与单个 -Pack 一起使用"
}
if (-not [string]::IsNullOrWhiteSpace($Pack) -and
    $availablePacks -cnotcontains $Pack) {
    throw "Asset Pack 清单中不存在包: $Pack"
}

$packNames = if ($All) { $availablePacks } else { @($Pack) }
$localArchivePath = if ([string]::IsNullOrWhiteSpace($Archive)) {
    ""
}
else {
    Resolve-InputPath -Value $Archive
}
$cacheRoot = Join-Path $repoRoot ".cache\assets"
$installedPath = Join-Path $projectRoot "Saved\AssetPacks\installed.json"
$installedState = Read-InstalledState -Path $installedPath
$failures = [System.Collections.Generic.List[string]]::new()

foreach ($packName in $packNames) {
    $packConfig = $manifest.packs.PSObject.Properties[$packName].Value
    $archiveName = [string]$packConfig.archive
    if ([string]::IsNullOrWhiteSpace($archiveName) -or
        [System.IO.Path]::GetFileName($archiveName) -ne $archiveName) {
        throw "$packName 的 archive 必须是不含目录的文件名"
    }
    $installRootPath = Resolve-RepositoryPath -RelativePath (
        [string]$packConfig.installRoot) -Root $repoRoot
    if (-not [string]::Equals(
            $installRootPath.TrimEnd('\'),
            $expectedContentRoot.TrimEnd('\'),
            [StringComparison]::OrdinalIgnoreCase)) {
        throw "$packName 的 installRoot 必须等于项目 Content 目录: $($packConfig.installRoot)"
    }

    $isInstalled = Test-InstalledPack -State $installedState -PackName $packName `
        -PackConfig $packConfig -InstallRootPath $installRootPath
    $cacheArchive = Join-Path $cacheRoot $archiveName
    $manualCommand = Get-ManualInstallCommand -ProjectPath $projectPath `
        -PackName $packName -ArchiveName $archiveName

    if ($DryRun) {
        if ($isInstalled) {
            Write-Output "$packName`: 已安装，SHA-256 $($packConfig.sha256)"
        }
        elseif (-not [string]::IsNullOrWhiteSpace($localArchivePath)) {
            Write-Output "$packName`: 未安装；将使用本地归档 $localArchivePath"
        }
        elseif (Test-Path -LiteralPath $cacheArchive -PathType Leaf) {
            Write-Output "$packName`: 未安装；缓存归档位于 $cacheArchive"
        }
        else {
            Write-Output "$packName`: 未安装；将从 $($packConfig.url) 下载到 $cacheArchive"
        }
        continue
    }

    if (-not $NoExtract -and $isInstalled -and -not $Force) {
        Write-Output "$packName`: 已安装且哈希一致，跳过"
        continue
    }
    if (-not $NoExtract -and -not $isInstalled -and
        $installedState.packs.Contains($packName) -and -not $Force) {
        throw "$packName 已安装但版本、哈希或文件不匹配；使用 -Force 覆盖安装"
    }

    try {
        $sourceArchivePath = $localArchivePath
        if ([string]::IsNullOrWhiteSpace($sourceArchivePath)) {
            New-Item -ItemType Directory -Force -Path $cacheRoot | Out-Null
            if (Test-Path -LiteralPath $cacheArchive -PathType Leaf) {
                try {
                    [void](Test-ArchiveMatchesManifest -Path $cacheArchive `
                            -PackConfig $packConfig -Detailed)
                }
                catch {
                    if (-not $Force) {
                        throw "缓存归档校验失败，请使用 -Force 重新下载。$($_.Exception.Message)"
                    }
                    Remove-Item -LiteralPath $cacheArchive -Force
                }
            }

            if (-not (Test-Path -LiteralPath $cacheArchive -PathType Leaf)) {
                if ([string]::IsNullOrWhiteSpace([string]$packConfig.url)) {
                    throw "缺少下载 URL；请使用本地归档离线安装"
                }
                $temporaryDownload = "$cacheArchive.download-$PID"
                try {
                    Invoke-WebRequest -Uri ([string]$packConfig.url) `
                        -OutFile $temporaryDownload
                    [void](Test-ArchiveMatchesManifest -Path $temporaryDownload `
                            -PackConfig $packConfig -Detailed)
                    Move-Item -LiteralPath $temporaryDownload `
                        -Destination $cacheArchive -Force
                }
                catch {
                    throw "下载或校验失败: $($_.Exception.Message)`n可改用本地归档: $manualCommand"
                }
                finally {
                    if (Test-Path -LiteralPath $temporaryDownload) {
                        Remove-Item -LiteralPath $temporaryDownload -Force
                    }
                }
            }
            $sourceArchivePath = $cacheArchive
        }
        else {
            [void](Test-ArchiveMatchesManifest -Path $sourceArchivePath `
                    -PackConfig $packConfig -Detailed)
        }

        Write-Output "$packName`: 归档大小与 SHA-256 校验通过"
        if ($NoExtract) {
            continue
        }

        New-Item -ItemType Directory -Force -Path $cacheRoot | Out-Null
        $stagingRoot = Join-Path $cacheRoot (
            ".extract-$packName-$PID-" + [Guid]::NewGuid().ToString("N"))
        $stagingRoot = [System.IO.Path]::GetFullPath($stagingRoot)
        $cachePrefix = [System.IO.Path]::GetFullPath($cacheRoot).
            TrimEnd('\') + [System.IO.Path]::DirectorySeparatorChar
        if (-not $stagingRoot.StartsWith(
                $cachePrefix, [StringComparison]::OrdinalIgnoreCase)) {
            throw "临时解压目录越出资产缓存根: $stagingRoot"
        }
        $installPrefix = $installRootPath.TrimEnd('\') +
            [System.IO.Path]::DirectorySeparatorChar
        $seenEntries = [System.Collections.Generic.HashSet[string]]::new(
            [System.StringComparer]::OrdinalIgnoreCase)
        $validatedEntries = [System.Collections.Generic.List[object]]::new()
        $stagedFiles = [System.Collections.Generic.List[object]]::new()
        $zipArchive = $null
        try {
            New-Item -ItemType Directory -Force -Path $stagingRoot | Out-Null
            $zipArchive = [System.IO.Compression.ZipFile]::OpenRead(
                $sourceArchivePath)

            # 先完整校验所有 entry，再向隔离暂存目录写出任何文件。
            foreach ($entry in $zipArchive.Entries) {
                $rawName = $entry.FullName
                if ([string]::IsNullOrEmpty($rawName)) {
                    throw "归档包含空路径 entry"
                }
                if ($rawName.StartsWith('/') -or
                    $rawName.StartsWith('\') -or
                    $rawName -match '^[A-Za-z]:') {
                    throw "归档包含绝对路径 entry: $rawName"
                }
                $normalized = $rawName.Replace('\', '/')
                $segments = $normalized.Split('/')
                $isDirectory = $normalized.EndsWith(
                    '/', [StringComparison]::Ordinal)
                if ($isDirectory) {
                    $segments = $segments[0..($segments.Count - 2)]
                }
                if ($segments.Count -eq 0 -or
                    @($segments | Where-Object {
                            [string]::IsNullOrEmpty($_) -or
                            $_ -eq '.' -or $_ -eq '..' -or
                            $_.Contains(':') -or
                            $_.IndexOfAny(
                                [System.IO.Path]::GetInvalidFileNameChars()) -ge 0
                        }).Count -gt 0) {
                    throw "归档 entry 包含非法路径段: $rawName"
                }
                $relativePath = $segments -join '/'
                if (-not $seenEntries.Add($relativePath)) {
                    throw "归档包含重复或大小写冲突 entry: $relativePath"
                }
                $destination = [System.IO.Path]::GetFullPath(
                    (Join-Path $installRootPath (
                            $segments -join [System.IO.Path]::DirectorySeparatorChar)))
                if (-not $destination.StartsWith(
                        $installPrefix, [StringComparison]::OrdinalIgnoreCase)) {
                    throw "归档 entry 越出 install root: $rawName"
                }
                $validatedEntries.Add([pscustomobject]@{
                        Entry = $entry
                        RawName = $rawName
                        Segments = $segments
                        IsDirectory = $isDirectory
                        DestinationPath = $destination
                    })
            }

            foreach ($validated in $validatedEntries) {
                $segments = $validated.Segments
                $stagedPath = Join-Path $stagingRoot (
                    $segments -join [System.IO.Path]::DirectorySeparatorChar)
                if ($validated.IsDirectory) {
                    New-Item -ItemType Directory -Force -Path $stagedPath |
                        Out-Null
                    continue
                }
                $parent = Split-Path -Parent $stagedPath
                New-Item -ItemType Directory -Force -Path $parent | Out-Null
                $sourceStream = $validated.Entry.Open()
                $targetStream = [System.IO.File]::Open(
                    $stagedPath,
                    [System.IO.FileMode]::Create,
                    [System.IO.FileAccess]::Write,
                    [System.IO.FileShare]::None)
                try {
                    $sourceStream.CopyTo($targetStream)
                }
                finally {
                    $targetStream.Dispose()
                    $sourceStream.Dispose()
                }
                $stagedFiles.Add([pscustomobject]@{
                        StagedPath = $stagedPath
                        DestinationPath = $validated.DestinationPath
                    })
            }
            $zipArchive.Dispose()
            $zipArchive = $null

            if ($stagedFiles.Count -eq 0) {
                throw "归档不包含任何文件: $sourceArchivePath"
            }
            if (-not $Force) {
                $conflict = $stagedFiles |
                    Where-Object {
                        Test-Path -LiteralPath $_.DestinationPath -PathType Leaf
                    } |
                    Select-Object -First 1
                if ($null -ne $conflict) {
                    throw "目标文件已存在且没有匹配的安装记录: $($conflict.DestinationPath)；使用 -Force 覆盖"
                }
            }

            foreach ($stagedFile in $stagedFiles) {
                $destinationDirectory = Split-Path -Parent (
                    $stagedFile.DestinationPath)
                New-Item -ItemType Directory -Force `
                    -Path $destinationDirectory | Out-Null
                [System.IO.File]::Move(
                    $stagedFile.StagedPath,
                    $stagedFile.DestinationPath,
                    $Force.IsPresent)
            }
        }
        finally {
            if ($null -ne $zipArchive) {
                $zipArchive.Dispose()
            }
            if (Test-Path -LiteralPath $stagingRoot) {
                Remove-Item -LiteralPath $stagingRoot -Recurse -Force
            }
        }

        $record = [ordered]@{
            version = [string]$packConfig.version
            archive = $archiveName
            size = [long]$packConfig.size
            sha256 = ([string]$packConfig.sha256).ToLowerInvariant()
            installRoot = [string]$packConfig.installRoot
            installedAtUtc = [DateTime]::UtcNow.ToString("o")
            scenes = @($packConfig.scenes)
            payload = @($packConfig.payload)
        }
        $installedState.packs[$packName] = $record
        Write-InstalledState -Path $installedPath -State $installedState
        Write-Output "$packName`: 安装完成，记录已写入 $installedPath"
    }
    catch {
        $message = "$packName`: $($_.Exception.Message)"
        $failures.Add($message)
        if (-not $All) {
            throw $message
        }
        [Console]::Error.WriteLine($message)
    }
}

if ($failures.Count -gt 0) {
    throw "有 $($failures.Count) 个 Asset Pack 处理失败"
}
