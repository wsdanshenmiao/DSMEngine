param(
    [Parameter(Mandatory = $true)]
    [string]$Target,
    [Parameter(Mandatory = $true)]
    [string]$SourceDirectory,
    [Parameter(Mandatory = $true)]
    [string]$Destination,
    [Parameter(Mandatory = $true)]
    [string]$ConfigDirectory,
    [ValidateSet("ON", "OFF")]
    [string]$Streamline = "ON",
    [string]$DxcRuntimeDirectory = "",
    [string]$Root = "",
    [Parameter(Mandatory = $true)]
    [string]$Manifest
)

$ErrorActionPreference = "Stop"
if (-not $Root) {
    $Root = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
}
$repoRoot = (Resolve-Path -LiteralPath $Root).Path
if (-not (Test-Path -LiteralPath $Manifest -PathType Leaf)) {
    throw "CMake 生成的模块图不存在: $Manifest"
}

$moduleData = Get-Content -Raw -Encoding UTF8 -LiteralPath $Manifest | ConvertFrom-Json
$byId = @{}
foreach ($module in @($moduleData.engineModules)) {
    $byId[[string]$module.id] = $module
}
if (-not $byId.ContainsKey($Target)) {
    throw "模块清单中不存在 staging 目标: $Target"
}

$visited = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
$sharedIds = [System.Collections.Generic.List[string]]::new()
$externalSystems = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)

function Visit-Module([string]$Id) {
    if (-not $visited.Add($Id)) { return }
    if (-not $byId.ContainsKey($Id)) {
        throw "模块依赖不存在: $Id"
    }
    $module = $byId[$Id]
    if ($module.type -eq "shared" -and $module.status -ne "legacy") {
        $sharedIds.Add($Id)
    }
    foreach ($system in @($module.externalSystems)) {
        if (-not [string]::IsNullOrWhiteSpace([string]$system)) {
            [void]$externalSystems.Add([string]$system)
        }
    }
    foreach ($dependency in @($module.publicDeps) + @($module.privateDeps)) {
        if (-not [string]::IsNullOrWhiteSpace([string]$dependency)) {
            Visit-Module ([string]$dependency)
        }
    }
}

Visit-Module $Target
$destinationFull = [System.IO.Path]::GetFullPath($Destination)
$sourceFull = [System.IO.Path]::GetFullPath($SourceDirectory)
$engineBinFull = Join-Path $repoRoot "Engine/Binaries/$ConfigDirectory"
[void](New-Item -ItemType Directory -Force -Path $destinationFull)

$searchDirectories = @($sourceFull, $engineBinFull, $destinationFull) |
    Where-Object { Test-Path -LiteralPath $_ -PathType Container } |
    Select-Object -Unique

function Resolve-DeployableFile([string]$FileName) {
    foreach ($directory in $searchDirectories) {
        $candidate = Join-Path $directory $FileName
        if (Test-Path -LiteralPath $candidate -PathType Leaf) {
            return (Resolve-Path -LiteralPath $candidate).Path
        }
    }
    return $null
}

$stagedFiles = [System.Collections.Generic.List[string]]::new()
function Copy-StagedFile([string]$From, [string]$To, [string]$Label) {
    $fromFull = [System.IO.Path]::GetFullPath($From)
    $toFull = [System.IO.Path]::GetFullPath($To)
    if ([string]::Equals($fromFull, $toFull, [StringComparison]::OrdinalIgnoreCase)) {
        return
    }
    $sourceInfo = Get-Item -LiteralPath $fromFull
    $lastError = $null
    for ($attempt = 0; $attempt -lt 20; ++$attempt) {
        if (Test-Path -LiteralPath $toFull -PathType Leaf) {
            $destinationInfo = Get-Item -LiteralPath $toFull
            if ($destinationInfo.Length -eq $sourceInfo.Length -and
                $destinationInfo.LastWriteTimeUtc -eq $sourceInfo.LastWriteTimeUtc) {
                return
            }
        }
        try {
            Copy-Item -LiteralPath $fromFull -Destination $toFull -Force
            return
        } catch {
            $lastError = $_
            Start-Sleep -Milliseconds 250
        }
    }
    throw "无法 staging $Label 文件 $From -> $To`: $($lastError.Exception.Message)"
}

function Copy-DeployableFile([string]$FileName, [string]$Label, [switch]$Optional) {
    $from = Resolve-DeployableFile $FileName
    if (-not $from) {
        if ($Optional) { return }
        throw "依赖闭包缺少 $Label 文件: $FileName（搜索: $($searchDirectories -join '; ')）"
    }
    $to = Join-Path $destinationFull $FileName
    Copy-StagedFile $from $to $Label
    if (-not $stagedFiles.Contains($FileName)) {
        $stagedFiles.Add($FileName)
    }
}

$sharedModuleOutputs = @()
foreach ($moduleId in $sharedIds) {
    $module = $byId[$moduleId]
    $outputName = if ($module.outputName) { [string]$module.outputName } else { $moduleId }
    Copy-DeployableFile "$outputName.dll" $moduleId
    Copy-DeployableFile "$outputName.pdb" $moduleId -Optional
    $sharedModuleOutputs += [ordered]@{
        id = $moduleId
        file = "$outputName.dll"
    }
}

$externalOutputs = @()
foreach ($system in $externalSystems) {
    $deployment = $moduleData.externalDeployments.$system
    if ($null -eq $deployment) {
        if ($system -in @("DXC", "Streamline")) {
            throw "模块清单缺少外部系统部署定义: $system"
        }
        continue
    }
    if ($deployment.feature -eq "streamline" -and $Streamline -ne "ON") {
        continue
    }

    $systemSource = $null
    if ($system -eq "DXC") {
        $candidates = @()
        if (-not [string]::IsNullOrWhiteSpace($DxcRuntimeDirectory)) {
            $candidates += $DxcRuntimeDirectory
        }
        $systemSource = $candidates |
            Where-Object {
                $directory = $_
                @($deployment.files | Where-Object {
                        Test-Path -LiteralPath (Join-Path $directory $_) -PathType Leaf
                    }).Count -eq @($deployment.files).Count
            } |
            Select-Object -First 1
        if (-not $systemSource) {
            throw "未找到 $system $($deployment.version) 运行库；请先运行 Engine/Tools/InstallDxc.ps1 或传入 -DxcRuntimeDirectory"
        }
    } else {
        $systemSource = Join-Path $repoRoot ([string]$deployment.source)
    }

    $files = @()
    foreach ($fileName in @($deployment.files)) {
        $from = Join-Path $systemSource ([string]$fileName)
        if (-not (Test-Path -LiteralPath $from -PathType Leaf)) {
            throw "$system 运行库文件不存在: $from"
        }
        $to = Join-Path $destinationFull ([string]$fileName)
        Copy-StagedFile $from $to $system
        $files += [string]$fileName
        if (-not $stagedFiles.Contains([string]$fileName)) {
            $stagedFiles.Add([string]$fileName)
        }
    }
    $externalOutputs += [ordered]@{
        system = $system
        files = $files
    }
}

$closure = [ordered]@{
    schemaVersion = 1
    target = $Target
    config = $ConfigDirectory
    streamline = ($Streamline -eq "ON")
    sharedModules = $sharedModuleOutputs
    externalSystems = $externalOutputs
    files = @($stagedFiles | Sort-Object)
}
$closurePath = Join-Path $destinationFull "dsm.$Target.closure.json"
[System.IO.File]::WriteAllText(
    $closurePath,
    (($closure | ConvertTo-Json -Depth 8) + "`n"),
    [System.Text.UTF8Encoding]::new($false))
