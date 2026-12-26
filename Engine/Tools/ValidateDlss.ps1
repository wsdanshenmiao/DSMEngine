[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [string]$Project = "Projects/PBR/PBR.dsmproj",
    [string]$Scene = "/Game/Scenes/DlssValidation.dsmscene",
    [string]$Resolution = "1600x1024",

    [ValidateRange(1, 100000)]
    [int]$Frames = 360,

    [ValidateRange(0, 10000)]
    [int]$Warmup = 60,

    [ValidateSet("benchmark", "events")]
    [string]$Scenario = "benchmark",

    [ValidateSet("forward", "deferred")]
    [string[]]$Pipelines = @("forward", "deferred"),

    [ValidateSet(
        "taa",
        "dlss-quality",
        "dlss-balanced",
        "dlss-performance",
        "dlss-ultra-performance",
        "dlaa")]
    [string[]]$Modes = @(
        "taa",
        "dlss-quality",
        "dlss-balanced",
        "dlss-performance",
        "dlss-ultra-performance",
        "dlaa"),

    [switch]$Screenshots,
    [ValidateRange(1, 100)]
    [int]$ScreenshotFrames = 1,
    [switch]$NsightCapture,
    [switch]$DebugLayer,
    [switch]$VSync,
    [string]$OutputDirectory = ""
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path

if ($Scenario -eq "events" -and -not $PSBoundParameters.ContainsKey("Warmup")) {
    $Warmup = 0
}
if ($NsightCapture -and -not $PSBoundParameters.ContainsKey("Modes")) {
    $Modes = @("dlss-quality")
}

$modeDisplay = @{
    "taa"                     = "TAA"
    "dlss-quality"            = "DLSS Quality"
    "dlss-balanced"           = "DLSS Balanced"
    "dlss-performance"        = "DLSS Performance"
    "dlss-ultra-performance"  = "DLSS Ultra Performance"
    "dlaa"                    = "DLAA"
}

function Resolve-RepoPath([string]$Value) {
    if ([System.IO.Path]::IsPathRooted($Value)) {
        return [System.IO.Path]::GetFullPath($Value)
    }
    return [System.IO.Path]::GetFullPath((Join-Path $repoRoot $Value))
}

function Quote-Argument([string]$Value) {
    return '"' + ($Value -replace '"', '\"') + '"'
}

function Invoke-DetachedAndWait(
    [string]$FilePath,
    [string[]]$Arguments) {
    $argumentLine = ($Arguments | ForEach-Object { Quote-Argument $_ }) -join " "
    $process = Start-Process `
        -FilePath $FilePath `
        -ArgumentList $argumentLine `
        -WorkingDirectory $repoRoot `
        -WindowStyle Hidden `
        -PassThru
    while (-not $process.HasExited) {
        Start-Sleep -Milliseconds 50
    }
    $exitCode = $process.ExitCode
    $process.Dispose()
    return $exitCode
}

function Invoke-CapturedProcess(
    [string]$FilePath,
    [string[]]$Arguments,
    [string]$StdOut,
    [string]$StdErr) {
    $startInfo = [System.Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = $FilePath
    $startInfo.WorkingDirectory = $repoRoot
    $startInfo.UseShellExecute = $false
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    foreach ($argument in $Arguments) {
        $startInfo.ArgumentList.Add($argument)
    }
    $outputDirectory = Split-Path -Parent $StdOut
    $errorDirectory = Split-Path -Parent $StdErr
    if ($outputDirectory) {
        New-Item -ItemType Directory -Force -Path $outputDirectory | Out-Null
    }
    if ($errorDirectory) {
        New-Item -ItemType Directory -Force -Path $errorDirectory | Out-Null
    }

    $process = [System.Diagnostics.Process]::Start($startInfo)
    $outputStream = [System.IO.File]::Open(
        $StdOut,
        [System.IO.FileMode]::Create,
        [System.IO.FileAccess]::Write,
        [System.IO.FileShare]::Read)
    $errorStream = [System.IO.File]::Open(
        $StdErr,
        [System.IO.FileMode]::Create,
        [System.IO.FileAccess]::Write,
        [System.IO.FileShare]::Read)
    try {
        $outputTask = $process.StandardOutput.BaseStream.CopyToAsync($outputStream)
        $errorTask = $process.StandardError.BaseStream.CopyToAsync($errorStream)
        $process.WaitForExit()
        $outputTask.GetAwaiter().GetResult()
        $errorTask.GetAwaiter().GetResult()
        return $process.ExitCode
    }
    finally {
        $outputStream.Dispose()
        $errorStream.Dispose()
        $process.Dispose()
    }
}

function Get-LogOffsets([string]$LogDirectory) {
    $offsets = @{}
    if (-not (Test-Path -LiteralPath $LogDirectory -PathType Container)) {
        return $offsets
    }
    foreach ($file in Get-ChildItem -LiteralPath $LogDirectory -Filter "*.log" -File) {
        $offsets[$file.FullName] = ([System.IO.FileInfo]::new($file.FullName)).Length
    }
    return $offsets
}

function Save-LogDelta(
    [hashtable]$BeforeOffsets,
    [string]$LogDirectory,
    [string]$Destination) {
    $content = ""
    for ($attempt = 0; $attempt -lt 20; $attempt++) {
        $chunks = New-Object System.Collections.Generic.List[string]
        if (Test-Path -LiteralPath $LogDirectory -PathType Container) {
            foreach ($file in Get-ChildItem -LiteralPath $LogDirectory -Filter "*.log" -File) {
                $offset = 0
                if ($BeforeOffsets.ContainsKey($file.FullName)) {
                    $offset = [int64]$BeforeOffsets[$file.FullName]
                }
                $currentLength = ([System.IO.FileInfo]::new($file.FullName)).Length
                if ($currentLength -le $offset) {
                    continue
                }
                $stream = [System.IO.File]::Open(
                    $file.FullName,
                    [System.IO.FileMode]::Open,
                    [System.IO.FileAccess]::Read,
                    [System.IO.FileShare]::ReadWrite)
                try {
                    [void]$stream.Seek($offset, [System.IO.SeekOrigin]::Begin)
                    $reader = [System.IO.StreamReader]::new($stream)
                    $chunks.Add($reader.ReadToEnd())
                    $reader.Dispose()
                }
                finally {
                    $stream.Dispose()
                }
            }
        }
        $content = $chunks -join ""
        if (-not [string]::IsNullOrEmpty($content)) {
            break
        }
        Start-Sleep -Milliseconds 50
    }
    if ([string]::IsNullOrEmpty($content)) {
        $latest = Get-ChildItem -LiteralPath $LogDirectory -Filter "*.log" -File |
            Sort-Object LastWriteTime -Descending |
            Select-Object -First 1
        $latestText = if ($null -ne $latest) {
            "最新日志 $($latest.Name) length=$(([System.IO.FileInfo]::new($latest.FullName)).Length) before=$($BeforeOffsets[$latest.FullName])"
        } else {
            "无日志文件"
        }
        $content = "未捕获到引擎日志增量。日志目录：$LogDirectory；起始偏移数量：$($BeforeOffsets.Count)；$latestText`n"
    }
    [System.IO.File]::WriteAllText($Destination, $content)
}

function Find-CaptureFile(
    [string]$Directory,
    [datetime]$Since,
    [System.Collections.Generic.HashSet[string]]$Existing) {
    if (-not (Test-Path -LiteralPath $Directory -PathType Container)) {
        return $null
    }
    return Get-ChildItem -LiteralPath $Directory -Filter "*.ngfx-capture" |
        Where-Object {
            $_.LastWriteTime -ge $Since.AddSeconds(-5) -and
            -not $Existing.Contains($_.FullName)
        } |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1
}

function Invoke-CaptureWithWatchdog(
    [string]$FilePath,
    [string[]]$Arguments,
    [string[]]$CaptureDirectories,
    [System.Collections.Generic.HashSet[string]]$Existing,
    [datetime]$Since) {
    $argumentLine = ($Arguments | ForEach-Object { Quote-Argument $_ }) -join " "
    $process = Start-Process `
        -FilePath $FilePath `
        -ArgumentList $argumentLine `
        -WorkingDirectory $repoRoot `
        -WindowStyle Hidden `
        -PassThru
    $deadline = (Get-Date).AddSeconds(180)
    $captured = $null
    $lastLength = -1
    $stableSince = $null
    try {
        while (-not $process.HasExited -and (Get-Date) -lt $deadline) {
            $found = $null
            foreach ($directory in $CaptureDirectories) {
                $candidate = Find-CaptureFile $directory $Since $Existing
                if ($null -ne $candidate -and
                    ($null -eq $found -or
                        $candidate.LastWriteTime -gt $found.LastWriteTime)) {
                    $found = $candidate
                }
            }
            if ($null -ne $found) {
                $captured = $found
                if ($found.Length -eq $lastLength) {
                    if ($null -eq $stableSince) {
                        $stableSince = Get-Date
                    }
                    elseif (((Get-Date) - $stableSince).TotalSeconds -ge 3) {
                        break
                    }
                }
                else {
                    $lastLength = $found.Length
                    $stableSince = $null
                }
            }
            Start-Sleep -Milliseconds 100
            $process.Refresh()
        }

        $watchdogTerminated = $false
        if (-not $process.HasExited -and $null -ne $captured) {
            $graceDeadline = (Get-Date).AddSeconds(15)
            while (-not $process.HasExited -and (Get-Date) -lt $graceDeadline) {
                Start-Sleep -Milliseconds 100
                $process.Refresh()
            }
            if (-not $process.HasExited) {
                Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
                $watchdogTerminated = $true
            }
        }
        elseif (-not $process.HasExited) {
            Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
            $watchdogTerminated = $true
        }

        $exitCode = if ($process.HasExited) { $process.ExitCode } else { -1 }
        if ($watchdogTerminated -and $null -ne $captured) {
            $exitCode = 0
        }
        return [pscustomobject]@{
            exitCode = $exitCode
            watchdogTerminated = $watchdogTerminated
            capture = $captured
        }
    }
    finally {
        $process.Dispose()
    }
}

function Get-EventNames($Summary) {
    if ($null -eq $Summary.events) {
        return @()
    }
    return @($Summary.events | ForEach-Object { [string]$_.name })
}

$projectFile = Resolve-RepoPath $Project
$projectRoot = Split-Path -Parent $projectFile
$projectBase = [System.IO.Path]::GetFileNameWithoutExtension($projectFile)
$runtimeManifest = Join-Path $projectRoot "Binaries/$Configuration/$projectBase.runtime.json"
$executable = Join-Path $repoRoot "Engine/Binaries/$Configuration/DSMEngine.exe"

foreach ($required in @($projectFile, $runtimeManifest, $executable)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "缺少运行验证产物：$required"
    }
}

$timestamp = Get-Date -Format "yyyyMMdd-HHmmss"
if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $runDirectory = Join-Path $repoRoot ".tmp/verification/dlss-validation/run-$timestamp"
} else {
    $runDirectory = Resolve-RepoPath $OutputDirectory
}
$resultsDirectory = Join-Path $runDirectory "results"
$logsDirectory = Join-Path $runDirectory "logs"
$screenshotsDirectory = Join-Path $runDirectory "screenshots"
$capturesDirectory = Join-Path $runDirectory "captures"
foreach ($directory in @($runDirectory, $resultsDirectory, $logsDirectory, $screenshotsDirectory, $capturesDirectory)) {
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
}

$results = New-Object System.Collections.Generic.List[object]
$anyFailed = $false
$startedAt = (Get-Date).ToString("o")
$engineLogDirectory = Join-Path $projectRoot "Saved/Logs"

foreach ($pipeline in $Pipelines) {
    foreach ($mode in $Modes) {
        $tag = "$pipeline-$mode-$Scenario"
        $stdoutPath = Join-Path $logsDirectory "$tag.log"
        $screenshotPath = ""
        if ($Screenshots) {
            $screenshotPath = Join-Path $screenshotsDirectory "$tag.png"
        }

        $arguments = @(
            "--project", $projectFile,
            "--runtime-manifest", $runtimeManifest,
            "--resolution=$Resolution",
            "--upscaler=$mode",
            "--dlss-validation=$Scenario",
            "--validation-output=$resultsDirectory",
            "--validation-tag=$tag",
            "--validation-frames", "$Frames",
            "--validation-warmup", "$Warmup"
        )
        if (-not [string]::IsNullOrWhiteSpace($Scene)) {
            $arguments += @("--scene", $Scene)
        }
        if ($pipeline -eq "deferred") {
            $arguments += "--deferred"
        }
        if ($DebugLayer) {
            $arguments += "--debug-layer"
        }
        if (-not $VSync) {
            $arguments += "--no-vsync"
        }
        if (-not [string]::IsNullOrWhiteSpace($screenshotPath)) {
            $arguments += "--validation-screenshot=$screenshotPath"
            $arguments += @("--validation-screenshot-frames", "$ScreenshotFrames")
        }

        $logOffsets = Get-LogOffsets $engineLogDirectory
        $exitCode = Invoke-DetachedAndWait $executable $arguments
        Save-LogDelta $logOffsets $engineLogDirectory $stdoutPath
        $summaryPath = Join-Path $resultsDirectory "$tag.json"
        $summary = $null
        if (Test-Path -LiteralPath $summaryPath -PathType Leaf) {
            $summary = Get-Content -LiteralPath $summaryPath -Raw | ConvertFrom-Json
        }

        $expectedMode = $modeDisplay[$mode]
        $observedMode = ""
        $modeOk = $false
        $evalOk = $false
        $optionOk = $false
        $debugOk = $false
        $objectsOk = $false
        $eventsOk = ($Scenario -ne "events")
        $screenshotOk = [string]::IsNullOrWhiteSpace($screenshotPath)
        $historyResets = 0
        $missingEvents = @()

        if (Test-Path -LiteralPath $stdoutPath -PathType Leaf) {
            $historyResets = @(
                Select-String -LiteralPath $stdoutPath -Pattern "时间历史重置" -ErrorAction SilentlyContinue
            ).Count
        }

        if ($null -ne $summary) {
            if ($Scenario -eq "events") {
                $observedMode = [string]$summary.initialUpscaler
            } else {
                $observedMode = [string]$summary.finalUpscaler
            }
            $modeOk = ($observedMode -eq $expectedMode)
            $debugOk = ([int]$summary.debugLayer.errorsDelta -eq 0)

            $isFixture = ($Scene -eq "/Game/Scenes/DlssValidation.dsmscene")
            $objectsOk = (-not $isFixture) -or
                ([bool]$summary.objects.moving -and [bool]$summary.objects.transparent)

            if ($Scenario -eq "benchmark") {
                if ($mode -eq "taa") {
                    $evalOk = ([int]$summary.dlss.sampleEvaluations -eq 0)
                    $optionOk = ([int]$summary.dlss.sessionOptionSets -eq 0)
                } else {
                    $evalOk = ([int]$summary.dlss.sampleEvaluations -eq $Frames -and
                        [int]$summary.dlss.sampleFailures -eq 0)
                    $maxOptionSets = if ($Warmup -gt 0) { 0 } else { 1 }
                    $optionOk = ([int]$summary.dlss.sampleOptionSets -le $maxOptionSets -and
                        [int]$summary.dlss.sessionOptionSets -le 1)
                }
            } else {
                $evalOk = ([int]$summary.dlss.sampleFailures -eq 0)
                $optionOk = $true
                $eventNames = Get-EventNames $summary
                $requiredEventPatterns = @(
                    "^resize_960x540$",
                    "^resize_restore$",
                    "^camera_teleport$",
                    "^camera_restore$",
                    "^fov_change$",
                    "^fov_restore$",
                    "^scene_reload$",
                    "^mode_switch_DLAA_ok$",
                    "^mode_switch_TAA_ok$"
                )
                foreach ($pattern in $requiredEventPatterns) {
                    if (-not ($eventNames | Where-Object { $_ -match $pattern })) {
                        $missingEvents += $pattern
                    }
                }
                $eventsOk = ($missingEvents.Count -eq 0 -and $historyResets -ge 6)
            }

            if (-not [string]::IsNullOrWhiteSpace($screenshotPath)) {
                $checkedScreenshot = $screenshotPath
                if ($ScreenshotFrames -gt 1) {
                    $base = [System.IO.Path]::GetFileNameWithoutExtension($screenshotPath)
                    $extension = [System.IO.Path]::GetExtension($screenshotPath)
                    $checkedScreenshot = Join-Path `
                        (Split-Path -Parent $screenshotPath) `
                        ("$base-00$extension")
                }
                $screenshotOk = (
                    (Test-Path -LiteralPath $checkedScreenshot -PathType Leaf) -and
                    ((Get-Item -LiteralPath $checkedScreenshot).Length -gt 0) -and
                    [bool]$summary.screenshot.success)
            }
        }

        $passed = (
            $exitCode -eq 0 -and
            $null -ne $summary -and
            $modeOk -and $evalOk -and $optionOk -and
            $debugOk -and $objectsOk -and $eventsOk -and $screenshotOk)
        if (-not $passed) {
            $anyFailed = $true
        }

        $entry = [pscustomobject]@{
            pipeline = $pipeline
            mode = $mode
            scenario = $Scenario
            resolution = $Resolution
            frames = $Frames
            warmup = $Warmup
            exitCode = $exitCode
            passed = $passed
            observedMode = $observedMode
            p50Ms = if ($null -ne $summary) { [double]$summary.frameMs.p50 } else { $null }
            p90Ms = if ($null -ne $summary) { [double]$summary.frameMs.p90 } else { $null }
            p99Ms = if ($null -ne $summary) { [double]$summary.frameMs.p99 } else { $null }
            maxMs = if ($null -ne $summary) { [double]$summary.frameMs.max } else { $null }
            longFrames = if ($null -ne $summary) { [int]$summary.stutters.over33_3ms } else { $null }
            hitches = if ($null -ne $summary) { [int]$summary.stutters.over2xP50 } else { $null }
            dlssEvaluations = if ($null -ne $summary) { [int]$summary.dlss.sampleEvaluations } else { $null }
            dlssOptionSets = if ($null -ne $summary) { [int]$summary.dlss.sampleOptionSets } else { $null }
            dlssVramWarnings = if ($null -ne $summary) { [int]$summary.dlss.sessionVramWarnings } else { $null }
            estimatedVramPeakBytes = if ($null -ne $summary) { [uint64]$summary.dlss.estimatedVramPeakBytes } else { $null }
            dxgiLocalUsagePeakBytes = if ($null -ne $summary) { [uint64]$summary.memory.dxgiLocalUsagePeakBytes } else { $null }
            dxgiLocalBudgetBytes = if ($null -ne $summary) { [uint64]$summary.memory.dxgiLocalBudgetBytes } else { $null }
            processPrivatePeakBytes = if ($null -ne $summary) { [uint64]$summary.memory.processPrivateBytesPeakBytes } else { $null }
            debugLayerErrors = if ($null -ne $summary) { [int]$summary.debugLayer.errorsAfter } else { $null }
            historyResetLogCount = $historyResets
            missingEvents = $missingEvents
            screenshot = $screenshotPath
            summaryPath = $summaryPath
            stdoutLog = $stdoutPath
        }
        $results.Add($entry)
    }
}

$summaryPath = Join-Path $runDirectory "summary.json"
$summaryCsvPath = Join-Path $runDirectory "summary.csv"
$aggregate = [pscustomobject]@{
    schemaVersion = 1
    startedAt = $startedAt
    completedAt = (Get-Date).ToString("o")
    configuration = $Configuration
    scene = $Scene
    resolution = $Resolution
    frames = $Frames
    warmup = $Warmup
    scenario = $Scenario
    vsync = [bool]$VSync
    results = $results
}
$aggregate | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath $summaryPath -Encoding UTF8
$results | Export-Csv -LiteralPath $summaryCsvPath -Encoding UTF8

$captureReports = @()
if ($NsightCapture) {
    $nsightRoot = "C:\Program Files\NVIDIA Corporation\Nsight Graphics 2026.4.1\host\windows-desktop-nomad-x64"
    $ngfx = Join-Path $nsightRoot "ngfx.exe"
    $ngfxReplay = Join-Path $nsightRoot "ngfx-replay.exe"
    $defaultCaptureDir = Join-Path $env:USERPROFILE "Documents/NVIDIA Nsight Graphics/GraphicsCaptures"
    if (-not (Test-Path -LiteralPath $ngfx -PathType Leaf)) {
        throw "未找到 Nsight Graphics：$ngfx"
    }

    foreach ($pipeline in $Pipelines) {
        foreach ($mode in $Modes) {
            if ($mode -eq "taa") {
                continue
            }
            $tag = "capture-$pipeline-$mode"
            $captureFrame = [Math]::Max(2, $Warmup + [Math]::Min(8, [Math]::Max(1, [int]($Frames / 2))))
            $arguments = @(
                "--project", $projectFile,
                "--runtime-manifest", $runtimeManifest,
                "--resolution=$Resolution",
                "--upscaler=$mode",
                "--dlss-validation=benchmark",
                "--validation-output=$resultsDirectory",
                "--validation-tag=$tag",
                "--validation-frames", "$([Math]::Max($Frames, 12))",
                "--validation-warmup", "$Warmup"
            )
            if (-not [string]::IsNullOrWhiteSpace($Scene)) {
                $arguments += @("--scene", $Scene)
            }
            if ($pipeline -eq "deferred") {
                $arguments += "--deferred"
            }
            if ($DebugLayer) {
                $arguments += "--debug-layer"
            }
            $argumentString = ($arguments | ForEach-Object {
                if ($_ -match '\s') { '"' + $_ + '"' } else { $_ }
            }) -join " "

            $existing = [System.Collections.Generic.HashSet[string]]::new()
            if (Test-Path -LiteralPath $defaultCaptureDir -PathType Container) {
                Get-ChildItem -LiteralPath $defaultCaptureDir -Filter "*.ngfx-capture" | ForEach-Object {
                    [void]$existing.Add($_.FullName)
                }
            }
            $captureStart = Get-Date
            $ngfxArgs = @(
                "--activity=Graphics Capture",
                "--platform", "Windows",
                "--output-dir=$capturesDirectory",
                "--exe=$executable",
                "--dir=$repoRoot",
                "--args=$argumentString",
                "--no-timeout",
                "--frame-count", "1",
                "--frame-index", "$captureFrame"
            )
            $captureLog = Join-Path $logsDirectory "$tag.ngfx.log"
            $captureResult = Invoke-CaptureWithWatchdog `
                $ngfx `
                $ngfxArgs `
                @($capturesDirectory, $defaultCaptureDir) `
                $existing `
                $captureStart
            $captureExitCode = $captureResult.exitCode
            "ngfx exit=$captureExitCode watchdogTerminated=$($captureResult.watchdogTerminated)`n$($ngfxArgs -join "`n")`n" |
                Set-Content -LiteralPath $captureLog -Encoding UTF8

            $captured = $captureResult.capture
            if ($null -eq $captured) {
                $captured = Find-CaptureFile $capturesDirectory $captureStart $existing
            }
            if ($null -eq $captured) {
                $captured = Find-CaptureFile $defaultCaptureDir $captureStart $existing
            }
            if ($null -eq $captured) {
                $anyFailed = $true
                $captureReports += [pscustomobject]@{
                    pipeline = $pipeline
                    mode = $mode
                    captureFrame = $captureFrame
                    passed = $false
                    error = "Nsight 未生成 capture 文件"
                    log = $captureLog
                }
                continue
            }

            $finalCapture = Join-Path $capturesDirectory "$tag.ngfx-capture"
            if ($captured.FullName -ne $finalCapture) {
                Move-Item -LiteralPath $captured.FullName -Destination $finalCapture -Force
            }

            $metadataPath = Join-Path $capturesDirectory "$tag.metadata.json"
            $functionsPath = Join-Path $capturesDirectory "$tag.functions.json"
            $objectsPath = Join-Path $capturesDirectory "$tag.objects.json"
            $logsPath = Join-Path $capturesDirectory "$tag.capture-logs.json"
            $screenshotPath = Join-Path $screenshotsDirectory "$tag.png"

            $null = Invoke-CapturedProcess $ngfxReplay @("--metadata", $finalCapture) $metadataPath (Join-Path $logsDirectory "$tag.metadata.err.log")
            $null = Invoke-CapturedProcess $ngfxReplay @("--metadata-functions", $finalCapture) $functionsPath (Join-Path $logsDirectory "$tag.functions.err.log")
            $null = Invoke-CapturedProcess $ngfxReplay @("--metadata-objects", $finalCapture) $objectsPath (Join-Path $logsDirectory "$tag.objects.err.log")
            $null = Invoke-CapturedProcess $ngfxReplay @("--metadata-logs", $finalCapture) $logsPath (Join-Path $logsDirectory "$tag.capture-logs.err.log")
            $null = Invoke-CapturedProcess $ngfxReplay @("--metadata-screenshot", $screenshotPath, $finalCapture) (Join-Path $logsDirectory "$tag.screenshot.log") (Join-Path $logsDirectory "$tag.screenshot.err.log")

            $functions = @()
            if (Test-Path -LiteralPath $functionsPath -PathType Leaf) {
                $functions = Get-Content -LiteralPath $functionsPath -Raw | ConvertFrom-Json
            }
            $evaluateCount = @($functions | Where-Object {
                $_.function_name -eq "NVSDK_NGX_D3D12_EvaluateFeature"
            }).Count
            $metadata = $null
            if (Test-Path -LiteralPath $metadataPath -PathType Leaf) {
                $metadata = Get-Content -LiteralPath $metadataPath -Raw | ConvertFrom-Json
                if ($metadata.PSObject.Properties.Name -contains "process_environment") {
                    $metadata.PSObject.Properties.Remove("process_environment")
                    $metadata | ConvertTo-Json -Depth 20 |
                        Set-Content -LiteralPath $metadataPath -Encoding UTF8
                }
            }
            $capturePassed = (
                $evaluateCount -eq 1 -and
                $null -ne $metadata -and
                [string]$metadata.captured_frame -eq "$captureFrame" -and
                (Test-Path -LiteralPath $screenshotPath -PathType Leaf) -and
                ((Get-Item -LiteralPath $screenshotPath).Length -gt 0))
            if (-not $capturePassed) {
                $anyFailed = $true
            }
            $captureReports += [pscustomobject]@{
                pipeline = $pipeline
                mode = $mode
                captureFrame = $captureFrame
                passed = $capturePassed
                evaluateCount = $evaluateCount
                capturedFrame = if ($null -ne $metadata) { [string]$metadata.captured_frame } else { "" }
                resolution = if ($null -ne $metadata) { [string]$metadata.resolution } else { "" }
                capture = $finalCapture
                metadata = $metadataPath
                functions = $functionsPath
                objects = $objectsPath
                captureLogs = $logsPath
                screenshot = $screenshotPath
                log = $captureLog
            }
        }
    }

    $captureSummaryPath = Join-Path $runDirectory "capture-summary.json"
    $captureReports | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath $captureSummaryPath -Encoding UTF8
}

$rows = $results | Select-Object `
    pipeline, mode, passed, p50Ms, p90Ms, p99Ms, maxMs, longFrames,
    dlssEvaluations, dlssOptionSets, dlssVramWarnings,
    estimatedVramPeakBytes, dxgiLocalUsagePeakBytes, debugLayerErrors
$rows | Format-Table -AutoSize | Out-String | Write-Output
Write-Output "验证输出目录: $runDirectory"
Write-Output "汇总 JSON: $summaryPath"
Write-Output "汇总 CSV : $summaryCsvPath"
if ($NsightCapture) {
    Write-Output "Capture 汇总: $(Join-Path $runDirectory 'capture-summary.json')"
}

if ($anyFailed) {
    exit 1
}
exit 0
