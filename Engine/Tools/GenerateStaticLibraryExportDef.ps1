param(
    [string]$DumpBin = "",

    [Parameter(Mandatory = $true)]
    [string[]]$InputLibrary,

    [Parameter(Mandatory = $true)]
    [string]$OutputFile
)

$ErrorActionPreference = 'Stop'

if ([string]::IsNullOrWhiteSpace($DumpBin)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw "vswhere.exe not found: $vswhere"
    }

    $DumpBin = & $vswhere `
        -latest `
        -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -find 'VC\Tools\MSVC\**\bin\Hostx64\x64\dumpbin.exe' |
        Select-Object -Last 1
}

if ([string]::IsNullOrWhiteSpace($DumpBin) -or -not (Test-Path -LiteralPath $DumpBin)) {
    throw "dumpbin.exe not found: $DumpBin"
}
$symbols = [System.Collections.Generic.HashSet[string]]::new(
    [System.StringComparer]::Ordinal)

$explicitDataExports = [System.Collections.Generic.HashSet[string]]::new(
    [string[]]@(
        '?sm_GlobalContext@DSMEngine@DSM@@2UEngineGlobalContext@2@A',
        '?sm_Enable@PostEffectManager@DSM@@2_NA',
        '?sm_Setting@Shadows@DSM@@2UShadowSetting@2@A',
        '?sm_Active@Shadows@DSM@@0PEAV12@EA',
        '?sm_Settings@TaaPass@DSM@@0UTaaSettings@12@A'
    ),
    [System.StringComparer]::Ordinal)

$libraries = foreach ($item in $InputLibrary) {
    foreach ($part in $item.Split([char[]]@(';'), [System.StringSplitOptions]::RemoveEmptyEntries)) {
        $part.Trim()
    }
}
foreach ($library in $libraries) {
    if (-not (Test-Path -LiteralPath $library)) {
        throw "Static library not found: $library"
    }

    $dumpOutput = & $DumpBin /nologo /symbols $library
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to read static library symbols from $library, exit code: $LASTEXITCODE"
    }

    foreach ($line in $dumpOutput) {
        if ($line -notmatch '\bExternal\b' -or $line -match '\bUNDEF\b') {
            continue
        }

        $divider = $line.IndexOf('|')
        if ($divider -lt 0) {
            continue
        }

        $symbol = $line.Substring($divider + 1).Trim()
        if ([string]::IsNullOrWhiteSpace($symbol)) {
            continue
        }

        $symbol = $symbol.Split(
            [char[]]@(' ', "`t"),
            [System.StringSplitOptions]::RemoveEmptyEntries)[0]
        if ($symbol.Contains('=') -or
            $symbol.StartsWith('__') -or
            $symbol.StartsWith('??_G') -or
            $symbol.StartsWith('??_E') -or
            $explicitDataExports.Contains($symbol)) {
            continue
        }

        [void]$symbols.Add($symbol)
    }
}

if ($symbols.Count -eq 0) {
    throw "Static libraries have no exportable external symbols: $($libraries -join '; ')"
}

$outputDirectory = Split-Path -Parent $OutputFile
if (-not [string]::IsNullOrWhiteSpace($outputDirectory)) {
    New-Item -ItemType Directory -Force -Path $outputDirectory | Out-Null
}

$temporaryFile = "$OutputFile.tmp"
$writer = [System.IO.StreamWriter]::new(
    $temporaryFile,
    $false,
    [System.Text.UTF8Encoding]::new($false))
try {
    $writer.WriteLine('EXPORTS')
    foreach ($symbol in $symbols | Sort-Object) {
        $writer.WriteLine($symbol)
    }
}
finally {
    $writer.Dispose()
}

Move-Item -LiteralPath $temporaryFile -Destination $OutputFile -Force
Write-Output "Generated export definition: $OutputFile ($($symbols.Count) symbols)"
