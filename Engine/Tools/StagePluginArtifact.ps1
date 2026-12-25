param(
    [Parameter(Mandatory = $true)]
    [string]$Target,
    [Parameter(Mandatory = $true)]
    [string]$ModulePath,
    [Parameter(Mandatory = $true)]
    [string]$SourceManifest,
    [Parameter(Mandatory = $true)]
    [string[]]$OutputDirectories,
    [string]$BuildId = "development"
)

$ErrorActionPreference = "Stop"
if (-not (Test-Path -LiteralPath $ModulePath -PathType Leaf)) {
    throw "插件模块不存在: $ModulePath"
}
if (-not (Test-Path -LiteralPath $SourceManifest -PathType Leaf)) {
    throw "插件源码 manifest 不存在: $SourceManifest"
}

$module = Get-Item -LiteralPath $ModulePath
$pdbPath = [System.IO.Path]::ChangeExtension($module.FullName, ".pdb")

function Write-PluginManifest(
    [string]$ManifestSource,
    [string]$StagedModulePath,
    [string]$ManifestOutputPath,
    [string]$ManifestBuildId
) {
    $sourceText = Get-Content -Raw -Encoding UTF8 -LiteralPath $ManifestSource
    $manifest = $sourceText | ConvertFrom-Json
    $propertyNames = @($manifest.PSObject.Properties.Name)
    foreach ($required in @("schemaVersion", "id", "version", "hosts", "loadPhase", "entry", "pluginAbi")) {
        if ($propertyNames -notcontains $required) {
            throw "插件源码 manifest 缺少字段 ${required}: $ManifestSource"
        }
    }

    $stagedModule = Get-Item -LiteralPath $StagedModulePath
    $manifest | Add-Member -NotePropertyName module -NotePropertyValue $stagedModule.Name -Force
    $manifest | Add-Member -NotePropertyName engineBuildId -NotePropertyValue $ManifestBuildId -Force
    $manifest | Add-Member -NotePropertyName target -Force -NotePropertyValue ([pscustomobject][ordered]@{
        os = "windows"
        architecture = "x64"
    })
    $sha256 = [System.Security.Cryptography.SHA256]::Create()
    $moduleStream = [System.IO.File]::OpenRead($stagedModule.FullName)
    try {
        $hashBytes = $sha256.ComputeHash($moduleStream)
    } finally {
        $moduleStream.Dispose()
        $sha256.Dispose()
    }
    $hashText = ($hashBytes | ForEach-Object { $_.ToString("x2") }) -join ""
    $manifest | Add-Member -NotePropertyName sha256 -NotePropertyValue $hashText -Force

    $manifestParent = Split-Path -Parent $ManifestOutputPath
    if ($manifestParent) {
        [void](New-Item -ItemType Directory -Force -Path $manifestParent)
    }
    [System.IO.File]::WriteAllText(
        $ManifestOutputPath,
        (($manifest | ConvertTo-Json -Depth 10) + "`n"),
        [System.Text.UTF8Encoding]::new($false))
}

$outputDirectoryValues = @()
foreach ($entry in $OutputDirectories) {
    foreach ($part in ($entry -split ';')) {
        if (-not [string]::IsNullOrWhiteSpace($part)) {
            $outputDirectoryValues += $part
        }
    }
}

foreach ($directory in $outputDirectoryValues) {
    if ([string]::IsNullOrWhiteSpace($directory)) {
        throw "插件输出目录不能为空: $Target"
    }
    $outputDirectory = [System.IO.Path]::GetFullPath($directory)
    [void](New-Item -ItemType Directory -Force -Path $outputDirectory)
    $stagedModule = Join-Path $outputDirectory $module.Name
    $sameFile = [string]::Equals(
        [System.IO.Path]::GetFullPath($module.FullName),
        [System.IO.Path]::GetFullPath($stagedModule),
        [StringComparison]::OrdinalIgnoreCase)
    if (-not $sameFile) {
        Copy-Item -LiteralPath $module.FullName -Destination $stagedModule -Force
    }
    if (Test-Path -LiteralPath $pdbPath -PathType Leaf) {
        $stagedPdb = Join-Path $outputDirectory ([System.IO.Path]::GetFileName($pdbPath))
        if (-not [string]::Equals(
                [System.IO.Path]::GetFullPath($pdbPath),
                [System.IO.Path]::GetFullPath($stagedPdb),
                [StringComparison]::OrdinalIgnoreCase)) {
            Copy-Item -LiteralPath $pdbPath -Destination $stagedPdb -Force
        }
    }
    $manifestOutput = Join-Path $outputDirectory "$Target.dsmplugin.json"
    Write-PluginManifest $SourceManifest $stagedModule $manifestOutput $BuildId

    foreach ($sidecarName in @(
            "$Target.lib",
            "$Target.exp",
            "$Target.ilk",
            "compile.$Target.pdb")) {
        $sidecarPath = Join-Path $outputDirectory $sidecarName
        if (Test-Path -LiteralPath $sidecarPath -PathType Leaf) {
            Remove-Item -LiteralPath $sidecarPath -Force
        }
    }
}
