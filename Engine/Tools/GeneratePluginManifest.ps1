param(
    [Parameter(Mandatory = $true)]
    [string]$SourceManifest,
    [Parameter(Mandatory = $true)]
    [string]$ModulePath,
    [Parameter(Mandatory = $true)]
    [string]$OutputPath,
    [string]$BuildId = "development"
)

$ErrorActionPreference = "Stop"
if (-not (Test-Path -LiteralPath $SourceManifest -PathType Leaf)) {
    throw "插件源码 manifest 不存在: $SourceManifest"
}
if (-not (Test-Path -LiteralPath $ModulePath -PathType Leaf)) {
    throw "插件模块不存在: $ModulePath"
}

$manifest = Get-Content -Raw -Encoding UTF8 -LiteralPath $SourceManifest | ConvertFrom-Json
$propertyNames = @($manifest.PSObject.Properties.Name)
foreach ($required in @("schemaVersion", "id", "version", "hosts", "loadPhase", "entry", "pluginAbi")) {
    if ($propertyNames -notcontains $required) {
        throw "插件源码 manifest 缺少字段 ${required}: $SourceManifest"
    }
}

$moduleFile = Get-Item -LiteralPath $ModulePath
$manifest | Add-Member -NotePropertyName module -NotePropertyValue $moduleFile.Name -Force
$manifest | Add-Member -NotePropertyName engineBuildId -NotePropertyValue $BuildId -Force
$manifest | Add-Member -NotePropertyName target -Force -NotePropertyValue ([pscustomobject][ordered]@{
    os = "windows"
    architecture = "x64"
})
$sha256 = [System.Security.Cryptography.SHA256]::Create()
$moduleStream = [System.IO.File]::OpenRead($moduleFile.FullName)
try {
    $hashBytes = $sha256.ComputeHash($moduleStream)
} finally {
    $moduleStream.Dispose()
    $sha256.Dispose()
}
$hashText = ($hashBytes | ForEach-Object { $_.ToString("x2") }) -join ""
$manifest | Add-Member -NotePropertyName sha256 -NotePropertyValue $hashText -Force

$outputDirectory = Split-Path -Parent $OutputPath
if ($outputDirectory) {
    New-Item -ItemType Directory -Force -Path $outputDirectory | Out-Null
}
$manifest | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 -LiteralPath $OutputPath
