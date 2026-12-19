[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$hygieneScript = Join-Path $repoRoot "Tools\CheckRepositoryHygiene.ps1"
$verificationRoot = Join-Path $repoRoot "build\verification"
$testRoot = Join-Path $verificationRoot (
    "repository-hygiene-" + [Guid]::NewGuid().ToString("N"))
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

function Invoke-GitChecked {
    param(
        [Parameter(Mandatory = $true)][string]$Repository,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )

    $output = & git -C $Repository @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "git $($Arguments -join ' ') 失败: $($output -join "`n")"
    }
    return $output
}

function New-TestRepository {
    param([Parameter(Mandatory = $true)][string]$Name)

    $path = Join-Path $testRoot $Name
    New-Item -ItemType Directory -Force -Path $path | Out-Null
    [void](Invoke-GitChecked -Repository $path -Arguments @("init", "--quiet"))
    [void](Invoke-GitChecked -Repository $path -Arguments @(
            "config", "user.name", "Hygiene Test"))
    [void](Invoke-GitChecked -Repository $path -Arguments @(
            "config", "user.email", "hygiene@example.invalid"))
    [System.IO.File]::WriteAllText(
        (Join-Path $path "README.txt"), "baseline`n", $utf8NoBom)
    [void](Invoke-GitChecked -Repository $path -Arguments @("add", "README.txt"))
    [void](Invoke-GitChecked -Repository $path -Arguments @(
            "commit", "--quiet", "-m", "baseline"))
    return $path
}

function New-SizedFile {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][long]$Bytes
    )

    $stream = [System.IO.File]::Open(
        $Path,
        [System.IO.FileMode]::Create,
        [System.IO.FileAccess]::Write,
        [System.IO.FileShare]::None)
    try {
        $stream.SetLength($Bytes)
    }
    finally {
        $stream.Dispose()
    }
}

function Invoke-Hygiene {
    param(
        [Parameter(Mandatory = $true)][string]$Repository,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )

    $lines = & pwsh -NoLogo -NoProfile -File $hygieneScript `
        -RepositoryRoot $Repository @Arguments 2>&1
    $exitCode = $LASTEXITCODE
    return [pscustomobject]@{
        ExitCode = $exitCode
        Output = ($lines | Out-String)
    }
}

try {
    $warningRepo = New-TestRepository -Name "warning"
    New-SizedFile -Path (Join-Path $warningRepo "warn.bin") -Bytes 20MB
    [void](Invoke-GitChecked -Repository $warningRepo -Arguments @(
            "add", "warn.bin"))
    $warningResult = Invoke-Hygiene -Repository $warningRepo -Arguments @(
        "-Staged")
    Assert-True ($warningResult.ExitCode -eq 0) `
        "20 MiB 应只提醒不阻断: $($warningResult.Output)"
    Assert-True ($warningResult.Output -match "20 MiB.*提醒") `
        "20 MiB 输出应包含提醒: $($warningResult.Output)"

    $blockRepo = New-TestRepository -Name "block"
    $baseCommit = (Invoke-GitChecked -Repository $blockRepo -Arguments @(
            "rev-parse", "HEAD")).Trim()
    New-SizedFile -Path (Join-Path $blockRepo "block.bin") -Bytes 50MB
    [void](Invoke-GitChecked -Repository $blockRepo -Arguments @(
            "add", "block.bin"))
    $blockResult = Invoke-Hygiene -Repository $blockRepo -Arguments @(
        "-Staged")
    Assert-True ($blockResult.ExitCode -eq 1) `
        "50 MiB 应阻断: $($blockResult.Output)"
    Assert-True ($blockResult.Output -match "50 MiB.*门禁") `
        "50 MiB 输出应包含阻断原因: $($blockResult.Output)"

    [void](Invoke-GitChecked -Repository $blockRepo -Arguments @(
            "commit", "--quiet", "-m", "add block"))
    [void](Invoke-GitChecked -Repository $blockRepo -Arguments @(
            "rm", "--quiet", "block.bin"))
    [void](Invoke-GitChecked -Repository $blockRepo -Arguments @(
            "commit", "--quiet", "-m", "remove block"))
    $rangeResult = Invoke-Hygiene -Repository $blockRepo -Arguments @(
        "-Range", "$baseCommit..HEAD")
    Assert-True ($rangeResult.ExitCode -eq 1 -and
        $rangeResult.Output -match "block.bin") `
        "Ranges 应检查历史中曾加入后删除的大 blob: $($rangeResult.Output)"

    $absoluteRepo = New-TestRepository -Name "absolute"
    New-SizedFile -Path (Join-Path $absoluteRepo "absolute.bin") -Bytes 100MB
    [void](Invoke-GitChecked -Repository $absoluteRepo -Arguments @(
            "add", "absolute.bin"))
    $absoluteResult = Invoke-Hygiene -Repository $absoluteRepo -Arguments @(
        "-Staged")
    Assert-True ($absoluteResult.ExitCode -eq 1 -and
        $absoluteResult.Output -match "100 MiB 绝对门禁") `
        "100 MiB 应触发绝对门禁: $($absoluteResult.Output)"

    $lfsRepo = New-TestRepository -Name "lfs"
    $pointer = @(
        "version https://git-lfs.github.com/spec/v1"
        "oid sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
        "size 123456789"
    ) -join "`n"
    [System.IO.File]::WriteAllText(
        (Join-Path $lfsRepo "asset.bin"), $pointer + "`n", $utf8NoBom)
    [void](Invoke-GitChecked -Repository $lfsRepo -Arguments @(
            "add", "asset.bin"))
    $lfsResult = Invoke-Hygiene -Repository $lfsRepo -Arguments @(
        "-Staged", "-WarningBytes", "64", "-BlockBytes", "96",
        "-AbsoluteLimitBytes", "128")
    Assert-True ($lfsResult.ExitCode -eq 0 -and
        $lfsResult.Output -match "0 个提醒") `
        "Git LFS pointer 必须被忽略: $($lfsResult.Output)"

    $hooksRepo = New-TestRepository -Name "hooks"
    $installHooksScript = Join-Path $repoRoot "Tools\InstallGitHooks.ps1"
    $hookLines = & pwsh -NoLogo -NoProfile -File $installHooksScript `
        -RepositoryRoot $hooksRepo 2>&1
    $hookExitCode = $LASTEXITCODE
    Assert-True ($hookExitCode -eq 0) `
        "InstallGitHooks 应成功: $($hookLines | Out-String)"
    foreach ($hookName in @("pre-commit", "pre-push")) {
        $hookPath = Join-Path $hooksRepo ".git\hooks\$hookName"
        Assert-True (Test-Path -LiteralPath $hookPath -PathType Leaf) `
            "应安装 $hookName"
        $hookContent = Get-Content -Raw -Encoding utf8 -LiteralPath $hookPath
        Assert-True ($hookContent -match "CheckRepositoryHygiene" -and
            $hookContent -match "dsm-engine-generated-hook") `
            "$hookName 应调用仓库卫生门禁并带有托管标记"
    }

    Write-Output "仓库卫生门禁测试通过"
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
