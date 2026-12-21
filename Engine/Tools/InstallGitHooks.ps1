[CmdletBinding()]
param(
    [switch]$Force,

    [string]$RepositoryRoot = ""
)

$ErrorActionPreference = "Stop"
if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = Join-Path $PSScriptRoot "../.."
}
$repoRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path
$hooksPathOutput = & git -C $repoRoot rev-parse --git-path hooks
if ($LASTEXITCODE -ne 0) {
    throw "无法定位 Git hooks 目录"
}
$hooksDirectory = if ([System.IO.Path]::IsPathRooted($hooksPathOutput)) {
    [System.IO.Path]::GetFullPath($hooksPathOutput)
}
else {
    [System.IO.Path]::GetFullPath((Join-Path $repoRoot $hooksPathOutput))
}
New-Item -ItemType Directory -Force -Path $hooksDirectory | Out-Null

$marker = "# dsm-engine-generated-hook"
$utf8NoBom = [System.Text.UTF8Encoding]::new($false)
$templates = @{
    "pre-commit" = @"
#!/usr/bin/env pwsh
$marker
`$ErrorActionPreference = "Stop"
`$repoRoot = (& git rev-parse --show-toplevel).Trim()
& (Join-Path `$repoRoot "Engine\Tools\CheckRepositoryHygiene.ps1") -Staged
exit `$LASTEXITCODE
"@
    "pre-push" = @"
#!/usr/bin/env pwsh
$marker
`$ErrorActionPreference = "Stop"
`$null = [Console]::In.ReadToEnd()
`$repoRoot = (& git rev-parse --show-toplevel).Trim()
& (Join-Path `$repoRoot "Engine\Tools\CheckRepositoryHygiene.ps1") -Range "origin/main..HEAD"
exit `$LASTEXITCODE
"@
}

foreach ($hookName in $templates.Keys | Sort-Object) {
    $hookPath = Join-Path $hooksDirectory $hookName
    if (Test-Path -LiteralPath $hookPath -PathType Leaf) {
        $existing = Get-Content -Raw -Encoding utf8 -LiteralPath $hookPath
        if (-not $existing.Contains($marker)) {
            if (-not $Force) {
                throw "已存在非 DSMEngine 管理的 hook: $hookPath；确认后使用 -Force"
            }
            $backupPath = "$hookPath.pre-dsm-hygiene.bak"
            if (-not (Test-Path -LiteralPath $backupPath)) {
                Copy-Item -LiteralPath $hookPath -Destination $backupPath
            }
        }
    }
    $content = ($templates[$hookName] -replace "`r`n", "`n").TrimEnd() + "`n"
    [System.IO.File]::WriteAllText($hookPath, $content, $utf8NoBom)
    Write-Output "已安装 $hookName`: $hookPath"
}
