[CmdletBinding()]
param(
    [string]$Range = "",

    [switch]$Staged,

    [long]$WarningBytes = 20MB,

    [long]$BlockBytes = 50MB,

    [long]$AbsoluteLimitBytes = 100MB,

    [string]$RepositoryRoot = ""
)

$ErrorActionPreference = "Stop"

if (([string]::IsNullOrWhiteSpace($Range) -and -not $Staged) -or
    (-not [string]::IsNullOrWhiteSpace($Range) -and $Staged)) {
    throw "必须且只能指定 -Staged 或 -Range <git-range>"
}
if ($WarningBytes -le 0 -or $BlockBytes -le $WarningBytes -or
    $AbsoluteLimitBytes -le $BlockBytes) {
    throw "阈值必须满足 0 < WarningBytes < BlockBytes < AbsoluteLimitBytes"
}
if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = Join-Path $PSScriptRoot ".."
}
$repoRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path

function Invoke-Git {
    param([Parameter(Mandatory = $true)][string[]]$Arguments)

    $output = & git -C $repoRoot @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "git $($Arguments -join ' ') 失败，退出码 $LASTEXITCODE"
    }
    return $output
}

function Test-LfsPointer {
    param([Parameter(Mandatory = $true)][string]$ObjectId)

    $size = [long](Invoke-Git -Arguments @("cat-file", "-s", $ObjectId))
    if ($size -gt 1024) {
        return $false
    }
    $lines = @(Invoke-Git -Arguments @("cat-file", "blob", $ObjectId))
    return ($lines.Count -gt 0 -and
        $lines[0] -eq "version https://git-lfs.github.com/spec/v1")
}

function Add-CandidateBlob {
    param(
        [Parameter(Mandatory = $true)]$List,
        [Parameter(Mandatory = $true)][string]$ObjectId,
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Source
    )

    $List.Add([pscustomobject]@{
            ObjectId = $ObjectId
            Path = $Path
            Source = $Source
        })
}

$candidates = [System.Collections.Generic.List[object]]::new()
$objectCache = @{}

if ($Staged) {
    $indexLines = @(Invoke-Git -Arguments @(
            "-c", "core.quotePath=false", "ls-files", "--stage"))
    $indexEntries = @{}
    foreach ($line in $indexLines) {
        if ($line -notmatch '^(\d+) ([0-9a-f]+) (\d)\t(.+)$') {
            throw "无法解析 git ls-files 输出: $line"
        }
        $indexEntries[$Matches[4]] = [pscustomobject]@{
            Mode = [string]$Matches[1]
            ObjectId = [string]$Matches[2]
        }
    }

    $changedPaths = @(Invoke-Git -Arguments @(
            "-c", "core.quotePath=false", "diff", "--cached", "--name-only",
            "--diff-filter=ACMR"))
    foreach ($path in $changedPaths) {
        if ([string]::IsNullOrWhiteSpace($path) -or
            -not $indexEntries.ContainsKey($path)) {
            continue
        }
        $entry = $indexEntries[$path]
        # gitlink（子模块）不是普通 blob，不参与大小门禁。
        if ($entry.Mode -eq "160000") {
            continue
        }
        Add-CandidateBlob -List $candidates -ObjectId $entry.ObjectId `
            -Path $path -Source "staged"
        $size = [long](Invoke-Git -Arguments @(
                "cat-file", "-s", $entry.ObjectId))
        $isLfsPointer = if ($size -ge $WarningBytes) {
            Test-LfsPointer -ObjectId $entry.ObjectId
        }
        else {
            $false
        }
        $objectCache[$entry.ObjectId] = [pscustomobject]@{
            Size = $size
            IsLfsPointer = $isLfsPointer
        }
    }
}
else {
    $objectLines = @(Invoke-Git -Arguments @(
            "rev-list", "--objects", $Range))
    if ($objectLines.Count -eq 0) {
        Write-Output "Repository hygiene passed: range $Range 没有新增对象"
        exit 0
    }
    $batchOutput = @($objectLines | & git -C $repoRoot cat-file `
            --batch-check='%(objecttype) %(objectsize) %(objectname) %(rest)')
    if ($LASTEXITCODE -ne 0) {
        throw "git cat-file --batch-check 失败，退出码 $LASTEXITCODE"
    }
    foreach ($line in $batchOutput) {
        if ($line -notmatch '^blob\s+(\d+)\s+([0-9a-f]{40,64})(?:\s+(.*))?$') {
            continue
        }
        $objectId = [string]$Matches[2]
        $path = if ($Matches.Count -ge 3 -and
            -not [string]::IsNullOrWhiteSpace($Matches[3])) {
            [string]$Matches[3]
        }
        else {
            "(unknown path)"
        }
        $size = [long]$Matches[1]
        $objectCache[$objectId] = [pscustomobject]@{
            Size = $size
            IsLfsPointer = $false
        }
        if ($size -ge $WarningBytes -and
            (Test-LfsPointer -ObjectId $objectId)) {
            $objectCache[$objectId].IsLfsPointer = $true
        }
        Add-CandidateBlob -List $candidates -ObjectId $objectId `
            -Path $path -Source "range $Range"
    }
}

$warningCount = 0
$blockingCount = 0
foreach ($candidate in $candidates) {
    if (-not $objectCache.ContainsKey($candidate.ObjectId)) {
        $size = [long](Invoke-Git -Arguments @(
                "cat-file", "-s", $candidate.ObjectId))
        $objectCache[$candidate.ObjectId] = [pscustomobject]@{
            Size = $size
            IsLfsPointer = $false
        }
        if ($size -ge $WarningBytes -and
            (Test-LfsPointer -ObjectId $candidate.ObjectId)) {
            $objectCache[$candidate.ObjectId].IsLfsPointer = $true
        }
    }
    $info = $objectCache[$candidate.ObjectId]
    if ($info.IsLfsPointer) {
        continue
    }
    if ($info.Size -lt $WarningBytes) {
        continue
    }

    $mib = [math]::Round($info.Size / 1MB, 2)
    $identity = "$($candidate.Source): $($candidate.Path) " +
        "[$($candidate.ObjectId.Substring(0, [Math]::Min(
                    12, $candidate.ObjectId.Length))), $mib MiB]"
    if ($info.Size -ge $AbsoluteLimitBytes) {
        ++$blockingCount
        [Console]::Error.WriteLine(
            "ERROR [100 MiB 绝对门禁] $identity；请改用 Asset Pack，确需 LFS 时必须人工确认精确路径")
    }
    elseif ($info.Size -ge $BlockBytes) {
        ++$blockingCount
        [Console]::Error.WriteLine(
            "ERROR [50 MiB 仓库门禁] $identity；请改用 Asset Pack 或申请精确 LFS 规则")
    }
    else {
        ++$warningCount
        Write-Warning "[20 MiB 提醒] $identity；请确认该二进制有必要进入普通 Git"
    }
}

if ($blockingCount -gt 0) {
    [Console]::Error.WriteLine(
        "Repository hygiene failed: $blockingCount 个阻断项，$warningCount 个提醒")
    exit 1
}

Write-Output (
    "Repository hygiene passed: {0} 个 blob，{1} 个提醒，0 个阻断项" -f
    $candidates.Count, $warningCount)
