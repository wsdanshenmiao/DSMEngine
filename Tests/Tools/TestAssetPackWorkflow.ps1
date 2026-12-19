[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.IO.Compression.FileSystem

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$verificationRoot = Join-Path $repoRoot "build\verification"
$testRoot = Join-Path $verificationRoot (
    "asset-pack-workflow-" + [Guid]::NewGuid().ToString("N"))
$utf8NoBom = [System.Text.UTF8Encoding]::new($false)

function Assert-True {
    param(
        [Parameter(Mandatory = $true)][bool]$Condition,
        [Parameter(Mandatory = $true)][string]$Message
    )

    if (-not $Condition) {
        throw "断言失败: $Message"
    }
}

function Invoke-PwshScript {
    param(
        [Parameter(Mandatory = $true)][string]$ScriptPath,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )

    $lines = & pwsh -NoLogo -NoProfile -File $ScriptPath @Arguments 2>&1
    $exitCode = $LASTEXITCODE
    return [pscustomobject]@{
        ExitCode = $exitCode
        Output = ($lines | Out-String)
    }
}

function Write-Utf8Text {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Text
    )

    $parent = Split-Path -Parent $Path
    New-Item -ItemType Directory -Force -Path $parent | Out-Null
    [System.IO.File]::WriteAllText($Path, $Text, $utf8NoBom)
}

function Get-FileSha256 {
    param([Parameter(Mandatory = $true)][string]$Path)

    return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).
        Hash.ToLowerInvariant()
}

function Set-ManifestArchiveFacts {
    param(
        [Parameter(Mandatory = $true)][string]$ManifestPath,
        [Parameter(Mandatory = $true)][string]$ArchivePath
    )

    $manifest = Get-Content -Raw -Encoding utf8 -LiteralPath $ManifestPath |
        ConvertFrom-Json
    $manifest.packs.bistro.size = [long](Get-Item -LiteralPath $ArchivePath).Length
    $manifest.packs.bistro.sha256 = Get-FileSha256 -Path $ArchivePath
    Write-Utf8Text -Path $ManifestPath `
        -Text (($manifest | ConvertTo-Json -Depth 20) + "`n")
}

try {
    $tempRepo = Join-Path $testRoot "repo"
    $toolsDirectory = Join-Path $tempRepo "Tools"
    $projectDirectory = Join-Path $tempRepo "Projects\PBR"
    $contentDirectory = Join-Path $projectDirectory "Content"
    $configDirectory = Join-Path $projectDirectory "Config"
    New-Item -ItemType Directory -Force -Path $toolsDirectory | Out-Null
    Copy-Item -LiteralPath (Join-Path $repoRoot "Tools\PackAssets.ps1") `
        -Destination (Join-Path $toolsDirectory "PackAssets.ps1")
    Copy-Item -LiteralPath (Join-Path $repoRoot "Tools\FetchAssets.ps1") `
        -Destination (Join-Path $toolsDirectory "FetchAssets.ps1")
    Copy-Item -LiteralPath (Join-Path $repoRoot "Tools\dsm.ps1") `
        -Destination (Join-Path $toolsDirectory "dsm.ps1")

    $projectPath = Join-Path $projectDirectory "PBR.dsmproj"
    Write-Utf8Text -Path $projectPath -Text @"
{
  "schemaVersion": 2,
  "name": "PBR"
}
"@
    Write-Utf8Text -Path (Join-Path $contentDirectory "External\Bistro\LICENSE.txt") `
        -Text "Synthetic test license"
    Write-Utf8Text -Path (Join-Path $contentDirectory "External\Bistro\Models\sample mesh.bin") `
        -Text "synthetic-payload"
    $sceneContent = '{"name":"Stress_Bistro","objects":[]}'
    Write-Utf8Text -Path (Join-Path $contentDirectory "Scenes\Stress_Bistro.dsmscene") `
        -Text $sceneContent

    $manifestPath = Join-Path $configDirectory "AssetPacks.json"
    $manifest = [ordered]@{
        schemaVersion = 1
        project = "PBR"
        packs = [ordered]@{
            bistro = [ordered]@{
                version = "5.2.0"
                url = "http://127.0.0.1:1/never-download.zip"
                archive = "dsm-pbr-bistro-test.zip"
                size = 0
                sha256 = ("0" * 64)
                installRoot = "Projects/PBR/Content"
                required = $false
                scenes = @("/Game/Scenes/Stress_Bistro.dsmscene")
                payload = @(
                    "External/Bistro",
                    "Scenes/Stress_Bistro.dsmscene"
                )
                source = "Synthetic test fixture"
                sourceUrl = "https://example.invalid/test"
                license = "Test-only fixture"
                documents = @(
                    "External/Bistro/LICENSE.txt"
                )
            }
        }
    }
    Write-Utf8Text -Path $manifestPath `
        -Text (($manifest | ConvertTo-Json -Depth 20) + "`n")

    $packScript = Join-Path $toolsDirectory "PackAssets.ps1"
    $fetchScript = Join-Path $toolsDirectory "FetchAssets.ps1"
    $dsmScript = Join-Path $toolsDirectory "dsm.ps1"
    $packResult = Invoke-PwshScript -ScriptPath $packScript -Arguments @(
        "-RepositoryRoot", $tempRepo, "-All")
    Assert-True ($packResult.ExitCode -eq 0) "PackAssets 应成功: $($packResult.Output)"

    $archivePath = Join-Path $tempRepo "artifacts\asset-packs\dsm-pbr-bistro-test.zip"
    Assert-True (Test-Path -LiteralPath $archivePath -PathType Leaf) `
        "资产包应生成到 artifacts/asset-packs"
    $firstHash = Get-FileSha256 -Path $archivePath
    $packedManifest = Get-Content -Raw -Encoding utf8 -LiteralPath $manifestPath |
        ConvertFrom-Json
    Assert-True ([long]$packedManifest.packs.bistro.size -eq
        [long](Get-Item -LiteralPath $archivePath).Length) `
        "清单大小应回写为真实大小"
    Assert-True ([string]$packedManifest.packs.bistro.sha256 -eq $firstHash) `
        "清单哈希应回写为真实 SHA-256"

    $zip = [System.IO.Compression.ZipFile]::OpenRead($archivePath)
    try {
        $entryNames = @($zip.Entries | ForEach-Object FullName)
        Assert-True ($entryNames -contains "Scenes/Stress_Bistro.dsmscene") `
            "包内应包含压力场景"
        Assert-True ($entryNames -contains "External/Bistro/LICENSE.txt") `
            "包内应包含许可证"
        Assert-True ($entryNames -contains "External/ASSET-PACK-NOTICES/bistro.txt") `
            "包内应包含生成的可追溯说明"
    }
    finally {
        $zip.Dispose()
    }

    $repackResult = Invoke-PwshScript -ScriptPath $packScript -Arguments @(
        "-RepositoryRoot", $tempRepo, "-Pack", "bistro")
    Assert-True ($repackResult.ExitCode -eq 0) "重复打包应成功: $($repackResult.Output)"
    Assert-True ((Get-FileSha256 -Path $archivePath) -eq $firstHash) `
        "相同输入重复打包必须产生相同字节"

    $statusResult = Invoke-PwshScript -ScriptPath $dsmScript -Arguments @(
        "assets", "status")
    Assert-True ($statusResult.ExitCode -eq 0 -and
        $statusResult.Output -match "bistro.*未安装") `
        "dsm assets status 应报告未安装状态: $($statusResult.Output)"

    # 后续只验证安装侧行为，移除打包源夹具以得到干净目标目录。
    Remove-Item -LiteralPath (Join-Path $contentDirectory "External\Bistro") `
        -Recurse -Force
    Remove-Item -LiteralPath (Join-Path $contentDirectory (
            "Scenes\Stress_Bistro.dsmscene")) -Force

    $tamperedPath = Join-Path $testRoot "tampered.zip"
    Copy-Item -LiteralPath $archivePath -Destination $tamperedPath
    $stream = [System.IO.File]::Open(
        $tamperedPath,
        [System.IO.FileMode]::Open,
        [System.IO.FileAccess]::ReadWrite,
        [System.IO.FileShare]::None)
    try {
        $middle = [long]($stream.Length / 2)
        [void]$stream.Seek($middle, [System.IO.SeekOrigin]::Begin)
        $value = $stream.ReadByte()
        [void]$stream.Seek($middle, [System.IO.SeekOrigin]::Begin)
        $stream.WriteByte([byte]($value -bxor 0x5a))
    }
    finally {
        $stream.Dispose()
    }
    $tamperedResult = Invoke-PwshScript -ScriptPath $fetchScript -Arguments @(
        "-Project", $projectPath, "-Pack", "bistro",
        "-Archive", $tamperedPath)
    Assert-True ($tamperedResult.ExitCode -ne 0) "篡改归档必须失败"
    Assert-True ($tamperedResult.Output -match "SHA-256") `
        "篡改归档错误应明确指出 SHA-256: $($tamperedResult.Output)"
    Assert-True (-not (Test-Path -LiteralPath (
                Join-Path $contentDirectory "External\Bistro\Models\sample mesh.bin"))) `
        "校验失败的归档不得写入目标目录"

    $maliciousPath = Join-Path $testRoot "malicious.zip"
    $maliciousZip = [System.IO.Compression.ZipFile]::Open(
        $maliciousPath,
        [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        $badEntry = $maliciousZip.CreateEntry("../escaped.txt")
        $writer = [System.IO.StreamWriter]::new(
            $badEntry.Open(), $utf8NoBom)
        try {
            $writer.Write("escape")
        }
        finally {
            $writer.Dispose()
        }
    }
    finally {
        $maliciousZip.Dispose()
    }
    Set-ManifestArchiveFacts -ManifestPath $manifestPath `
        -ArchivePath $maliciousPath
    $maliciousResult = Invoke-PwshScript -ScriptPath $fetchScript -Arguments @(
        "-Project", $projectPath, "-Pack", "bistro",
        "-Archive", $maliciousPath)
    Assert-True ($maliciousResult.ExitCode -ne 0) "越界 entry 归档必须失败"
    Assert-True ($maliciousResult.Output -match "非法路径段|越出") `
        "越界错误应说明路径被拒绝: $($maliciousResult.Output)"
    Assert-True (-not (Test-Path -LiteralPath (
                Join-Path $contentDirectory "External\Bistro\Models\sample mesh.bin"))) `
        "拒绝恶意归档时不得安装任何目标文件"
    Assert-True (-not (Test-Path -LiteralPath (
                Join-Path $testRoot "escaped.txt"))) `
        "恶意 entry 不得写到暂存区之外"

    Set-ManifestArchiveFacts -ManifestPath $manifestPath -ArchivePath $archivePath
    $offlineResult = Invoke-PwshScript -ScriptPath $fetchScript -Arguments @(
        "-Project", $projectPath, "-Pack", "bistro",
        "-Archive", $archivePath)
    Assert-True ($offlineResult.ExitCode -eq 0) `
        "离线本地归档应安装成功: $($offlineResult.Output)"
    $installedPayload = Join-Path $contentDirectory (
        "External\Bistro\Models\sample mesh.bin")
    Assert-True ((Get-Content -Raw -LiteralPath $installedPayload) -eq "synthetic-payload") `
        "安装后文件内容应匹配"
    $installedPath = Join-Path $projectDirectory "Saved\AssetPacks\installed.json"
    $installedState = Get-Content -Raw -Encoding utf8 -LiteralPath $installedPath |
        ConvertFrom-Json
    Assert-True ([string]$installedState.packs.bistro.sha256 -eq $firstHash) `
        "安装记录应包含校验通过的 SHA-256"

    $skipResult = Invoke-PwshScript -ScriptPath $fetchScript -Arguments @(
        "-Project", $projectPath, "-Pack", "bistro",
        "-Archive", $archivePath)
    Assert-True ($skipResult.ExitCode -eq 0 -and
        $skipResult.Output -match "跳过") `
        "哈希一致的重复安装应跳过: $($skipResult.Output)"

    $dsmSkipResult = Invoke-PwshScript -ScriptPath $dsmScript -Arguments @(
        "assets", "fetch", "-Pack", "bistro")
    Assert-True ($dsmSkipResult.ExitCode -eq 0 -and
        $dsmSkipResult.Output -match "跳过") `
        "dsm assets fetch 应复用已安装状态: $($dsmSkipResult.Output)"

    Write-Utf8Text -Path $installedPayload -Text "corrupted"
    $forceResult = Invoke-PwshScript -ScriptPath $fetchScript -Arguments @(
        "-Project", $projectPath, "-Pack", "bistro",
        "-Archive", $archivePath, "-Force")
    Assert-True ($forceResult.ExitCode -eq 0) `
        "-Force 应允许覆盖: $($forceResult.Output)"
    Assert-True ((Get-Content -Raw -LiteralPath $installedPayload) -eq "synthetic-payload") `
        "-Force 应恢复正确文件内容"

    $dryRunResult = Invoke-PwshScript -ScriptPath $fetchScript -Arguments @(
        "-Project", $projectPath, "-Pack", "bistro", "-DryRun")
    Assert-True ($dryRunResult.ExitCode -eq 0 -and
        $dryRunResult.Output -match "已安装") `
        "DryRun 应报告已安装状态: $($dryRunResult.Output)"

    Remove-Item -LiteralPath $installedPath -Force
    Remove-Item -LiteralPath (Join-Path $contentDirectory "External\Bistro") `
        -Recurse -Force
    Remove-Item -LiteralPath (Join-Path $contentDirectory (
            "Scenes\Stress_Bistro.dsmscene")) -Force
    $missingResult = Invoke-PwshScript -ScriptPath $fetchScript -Arguments @(
        "-Project", $projectPath, "-Pack", "bistro")
    Assert-True ($missingResult.ExitCode -ne 0) "下载失败时应返回非零退出码"
    Assert-True ($missingResult.Output -match "-Archive") `
        "下载失败信息应给出可直接执行的本地安装命令: $($missingResult.Output)"

    Write-Output "Asset Pack 工具测试通过"
}
finally {
    $resolvedVerification = [System.IO.Path]::GetFullPath($verificationRoot).
        TrimEnd('\') + [System.IO.Path]::DirectorySeparatorChar
    $resolvedTestRoot = [System.IO.Path]::GetFullPath($testRoot)
    if ($resolvedTestRoot.StartsWith(
            $resolvedVerification, [StringComparison]::OrdinalIgnoreCase) -and
        (Test-Path -LiteralPath $resolvedTestRoot)) {
        Remove-Item -LiteralPath $resolvedTestRoot -Recurse -Force
    }
}
