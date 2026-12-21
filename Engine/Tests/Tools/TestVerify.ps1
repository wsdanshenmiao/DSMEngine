[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path
$verifyScript = Join-Path $repoRoot "Engine\Tools\Verify.ps1"
$verificationRoot = Join-Path $repoRoot "build\verification"
$testRoot = Join-Path $verificationRoot (
    "verify-tool-" + [Guid]::NewGuid().ToString("N"))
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

function Invoke-Verify {
    param(
        [Parameter(Mandatory = $true)][string]$Repository,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )

    $lines = & pwsh -NoLogo -NoProfile -NonInteractive -File $verifyScript `
        -RepositoryRoot $Repository @Arguments 2>&1
    $exitCode = $LASTEXITCODE
    return [pscustomobject]@{
        ExitCode = $exitCode
        Output = ($lines | Out-String)
    }
}

try {
    $repository = Join-Path $testRoot "repository"
    New-Item -ItemType Directory -Force -Path $repository | Out-Null
    [void](Invoke-GitChecked -Repository $repository -Arguments @(
            "init", "--quiet"))
    [void](Invoke-GitChecked -Repository $repository -Arguments @(
            "config", "user.name", "Verify Test"))
    [void](Invoke-GitChecked -Repository $repository -Arguments @(
            "config", "user.email", "verify@example.invalid"))
    $readme = Join-Path $repository "README.txt"
    [System.IO.File]::WriteAllText($readme, "baseline`n", $utf8NoBom)
    [void](Invoke-GitChecked -Repository $repository -Arguments @(
            "add", "README.txt"))
    [void](Invoke-GitChecked -Repository $repository -Arguments @(
            "commit", "--quiet", "-m", "baseline"))

    $passResult = Invoke-Verify -Repository $repository -Arguments @(
        "-Gate", "docs", "-Task", "success")
    Assert-True ($passResult.ExitCode -eq 0) `
        "docs gate 应通过: $($passResult.Output)"
    Assert-True ($passResult.Output -match '\[PASS\] docs') `
        "通过摘要应包含 PASS: $($passResult.Output)"
    Assert-True ($passResult.Output -notmatch 'VoidTaskResult') `
        "摘要不应泄漏异步任务返回值: $($passResult.Output)"

    $passStatusPath = Get-ChildItem -LiteralPath (
        Join-Path $repository ".tmp\verification\success\docs") `
        -Recurse -Filter "status.raw.json" -File |
        Select-Object -First 1 -ExpandProperty FullName
    Assert-True (-not [string]::IsNullOrWhiteSpace($passStatusPath)) `
        "应生成通过状态文件"
    $passStatus = Get-Content -Raw -Encoding utf8 -LiteralPath $passStatusPath |
        ConvertFrom-Json
    Assert-True ($passStatus.status -eq "pass" -and
        $passStatus.exit_code -eq 0 -and
        $passStatus.gate -eq "docs" -and
        -not [string]::IsNullOrWhiteSpace($passStatus.started_at) -and
        -not [string]::IsNullOrWhiteSpace($passStatus.ended_at)) `
        "通过状态字段不正确: $($passStatus | ConvertTo-Json -Compress)"
    foreach ($artifact in $passStatus.artifacts) {
        Assert-True (Test-Path -LiteralPath (Join-Path $repository $artifact)) `
            "日志产物不存在: $artifact"
    }

    [System.IO.File]::WriteAllText($readme, "baseline `n", $utf8NoBom)
    $failResult = Invoke-Verify -Repository $repository -Arguments @(
        "-Gate", "docs", "-Task", "failure")
    Assert-True ($failResult.ExitCode -eq 1) `
        "有空白错误的 docs gate 应失败: $($failResult.Output)"
    Assert-True ($failResult.Output -match '\[FAIL\] docs' -and
        $failResult.Output -match 'trailing whitespace') `
        "失败摘要应包含状态和关键诊断: $($failResult.Output)"

    $failStatusPath = Get-ChildItem -LiteralPath (
        Join-Path $repository ".tmp\verification\failure\docs") `
        -Recurse -Filter "status.raw.json" -File |
        Select-Object -First 1 -ExpandProperty FullName
    $failStatus = Get-Content -Raw -Encoding utf8 -LiteralPath $failStatusPath |
        ConvertFrom-Json
    Assert-True ($failStatus.status -eq "fail" -and
        $failStatus.exit_code -ne 0 -and
        @($failStatus.diagnostics).Count -gt 0) `
        "失败状态字段不正确: $($failStatus | ConvertTo-Json -Compress)"

    $missingArgument = Invoke-Verify -Repository $repository -Arguments @(
        "-Gate", "cmake-build")
    Assert-True ($missingArgument.ExitCode -ne 0 -and
        $missingArgument.Output -match '-Target') `
        "缺少 Target 时应拒绝执行: $($missingArgument.Output)"

    $outsideOutput = Invoke-Verify -Repository $repository -Arguments @(
        "-Gate", "docs", "-OutputRoot", "..\outside")
    Assert-True ($outsideOutput.ExitCode -ne 0 -and
        $outsideOutput.Output -match 'OutputRoot') `
        "输出目录不得越出仓库: $($outsideOutput.Output)"

    Write-Output "验证包装器测试通过"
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
