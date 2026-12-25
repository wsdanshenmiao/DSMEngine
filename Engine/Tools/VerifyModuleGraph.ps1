param(
    [string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path,
    [string]$Manifest = '',
    [string]$ProjectFile = '',
    [string]$RuntimeManifest = '',
    [string]$ConfigurationDirectory = '',
    [switch]$SkipRuntimeManifest,
    [switch]$Json
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath $Root).Path
if (-not $Manifest) {
    $generatedManifest = Join-Path $repoRoot 'build/cmake/engine/generated/dsm_modules.json'
    if (Test-Path -LiteralPath $generatedManifest -PathType Leaf) {
        $Manifest = $generatedManifest
    }
}

$errors = [System.Collections.Generic.List[string]]::new()
$byId = @{}
$targetOwners = @{}
$modules = @()
$data = $null
$hasManifest = -not [string]::IsNullOrWhiteSpace($Manifest)
if ($hasManifest) {
    if (-not (Test-Path -LiteralPath $Manifest -PathType Leaf)) {
        throw "CMake 生成的模块图不存在: $Manifest"
    }
    try {
        $data = Get-Content -Raw -Encoding UTF8 -LiteralPath $Manifest | ConvertFrom-Json
    } catch {
        throw "CMake 生成的模块图 JSON 无效: $Manifest"
    }
    $modules = @($data.engineModules)
}

function Add-Error([string]$Message) {
    $script:errors.Add($Message)
}

function Get-RepoRelativePath([string]$Path) {
    return ([System.IO.Path]::GetRelativePath($repoRoot, $Path) -replace '\\', '/')
}

function Get-ContainedPath([string]$BaseDirectory, [string]$RelativePath) {
    if ([string]::IsNullOrWhiteSpace($RelativePath) -or
        [System.IO.Path]::IsPathRooted($RelativePath) -or
        $RelativePath.StartsWith('/', [StringComparison]::Ordinal) -or
        $RelativePath.StartsWith('\', [StringComparison]::Ordinal)) {
        return $null
    }
    $baseFull = [System.IO.Path]::GetFullPath($BaseDirectory).TrimEnd('\', '/')
    $candidate = [System.IO.Path]::GetFullPath((Join-Path $baseFull $RelativePath))
    $prefix = $baseFull + [System.IO.Path]::DirectorySeparatorChar
    if (-not $candidate.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
        return $null
    }
    return $candidate
}

if ($hasManifest) {
    if ($data.schemaVersion -ne 1) {
        Add-Error "CMake 生成的模块图 schemaVersion 必须为 1: $Manifest"
    }
    foreach ($module in $modules) {
        if (-not $module.id) {
            Add-Error 'CMake 生成的模块图存在缺少 id 的模块'
            continue
        }
        if ($byId.ContainsKey($module.id)) {
            Add-Error "重复模块 id: $($module.id)"
            continue
        }
        $byId[$module.id] = $module
        if ($targetOwners.ContainsKey($module.id)) {
            Add-Error "重复目标名: $($module.id)"
        } else {
            $targetOwners[$module.id] = 'CMake generated module graph'
        }
    }

    foreach ($module in $modules) {
        $deps = @($module.publicDeps) + @($module.privateDeps)
        foreach ($dep in $deps) {
            if (-not $dep) { continue }
            if (-not $byId.ContainsKey($dep)) {
                Add-Error "未知依赖: $($module.id) -> $dep"
                continue
            }
            $isRuntimeFacade = $module.id -eq 'DSMEngineRuntime'
            if (-not $isRuntimeFacade -and
                $byId[$dep].type -eq 'static' -and $module.type -ne 'static') {
                Add-Error "产品目标 $($module.id) 不得直接依赖内部静态模块 $dep"
            }
        }
    }

    $usedExternalSystems = @{}
    foreach ($module in $modules) {
        foreach ($system in @($module.externalSystems)) {
            if ($system) { $usedExternalSystems[[string]$system] = $true }
        }
    }
    foreach ($system in $usedExternalSystems.Keys) {
        $deploymentProperty = $data.externalDeployments.PSObject.Properties[$system]
        if (-not $deploymentProperty) {
            if ($system -in @('DXC', 'Streamline')) {
                Add-Error "CMake 模块图缺少外部系统部署定义: $system"
            }
            continue
        }
        $deployment = $deploymentProperty.Value
        $files = @($deployment.files)
        if ($files.Count -eq 0) {
            Add-Error "外部系统 $system 没有运行文件列表"
        }
        if ($system -eq 'DXC' -and [string]::IsNullOrWhiteSpace([string]$deployment.version)) {
            Add-Error 'CMake 模块图的 DXC 部署缺少固定版本'
        }
        if ($deployment.source) {
            $sourceDirectory = Join-Path $repoRoot ([string]$deployment.source)
            if (-not (Test-Path -LiteralPath $sourceDirectory -PathType Container)) {
                Add-Error "外部系统 $system 源目录不存在: $sourceDirectory"
            } else {
                foreach ($file in $files) {
                    if (-not (Test-Path -LiteralPath (Join-Path $sourceDirectory ([string]$file)) -PathType Leaf)) {
                        Add-Error "外部系统 $system 缺少运行文件: $file"
                    }
                }
            }
        }
    }

    $state = @{}
    $stack = [System.Collections.Generic.List[string]]::new()
    function Visit-Module([string]$Id) {
        if ($state[$Id] -eq 1) {
            Add-Error ("循环依赖: " + (($stack + $Id) -join ' -> '))
            return
        }
        if ($state[$Id] -eq 2) { return }
        $state[$Id] = 1
        $stack.Add($Id)
        $module = $byId[$Id]
        if ($module) {
            foreach ($dep in (@($module.publicDeps) + @($module.privateDeps))) {
                if ($dep -and $byId.ContainsKey($dep)) { Visit-Module $dep }
            }
        }
        [void]$stack.RemoveAt($stack.Count - 1)
        $state[$Id] = 2
    }
    foreach ($id in $byId.Keys) { Visit-Module $id }
}

function Test-StringArray($Value, [string]$Label) {
    if ($null -eq $Value) { return @() }
    if ($Value -is [string]) {
        Add-Error "$Label 必须是数组"
        return @()
    }
    $items = @($Value | ForEach-Object { [string]$_ })
    if (($items | Where-Object { [string]::IsNullOrWhiteSpace($_) }).Count -gt 0) {
        Add-Error "$Label 含空值"
    }
    if (($items | Group-Object | Where-Object { $_.Count -gt 1 }).Count -gt 0) {
        Add-Error "$Label 含重复值"
    }
    return $items
}

$pluginIds = @{}
$pluginCount = 0
function Read-SourcePluginManifest([System.IO.FileInfo]$File, [string]$Category) {
    try {
        $manifest = Get-Content -Raw -Encoding UTF8 -LiteralPath $File.FullName | ConvertFrom-Json
    } catch {
        Add-Error "插件 manifest JSON 无效: $($File.FullName): $($_.Exception.Message)"
        return $null
    }
    foreach ($required in @(
            'schemaVersion', 'id', 'displayName', 'version', 'buildTarget', 'module', 'entry',
            'hosts', 'loadPhase', 'engineApi', 'editorApi', 'pluginAbi',
            'requires', 'provides', 'capabilities')) {
        if ($manifest.PSObject.Properties.Name -notcontains $required) {
            Add-Error "插件源码 manifest 缺少 ${required}: $($File.FullName)"
            return $null
        }
    }
    if ($manifest.schemaVersion -ne 1) {
        Add-Error "插件源码 manifest schemaVersion 必须为 1: $($File.FullName)"
    }
    if ([int]$manifest.pluginAbi -ne 2) {
        Add-Error "插件源码 manifest pluginAbi 必须为 2: $($File.FullName)"
    }
    if ($manifest.buildTarget -isnot [string] -or
        [string]::IsNullOrWhiteSpace([string]$manifest.buildTarget)) {
        Add-Error "插件源码 manifest buildTarget 必须是构建目标名字符串: $($File.FullName)"
    }
    if ($manifest.PSObject.Properties.Name -contains 'target') {
        Add-Error "插件源码 manifest 不得包含部署字段 target，构建目标请使用 buildTarget: $($File.FullName)"
    }
    foreach ($generatedOnly in @('engineBuildId', 'sha256')) {
        if ($manifest.PSObject.Properties.Name -contains $generatedOnly) {
            Add-Error "插件源码 manifest 不得包含生成字段 $generatedOnly`: $($File.FullName)"
        }
    }
    if (@('runtime', 'editor') -notcontains [string]$manifest.loadPhase -and
        @('engine', 'project', 'editor') -notcontains [string]$manifest.loadPhase) {
        Add-Error "插件 loadPhase 无效: $($File.FullName)"
    }
    $hosts = @(Test-StringArray $manifest.hosts "插件 hosts: $($File.Name)")
    if ($hosts.Count -eq 0) {
        Add-Error "插件 hosts 不能为空: $($File.FullName)"
    }
    foreach ($hostName in $hosts) {
        if ($hostName -notin @('runtime', 'editor')) {
            Add-Error "插件 hosts 含未知值 [$hostName]: $($File.FullName)"
        }
    }
    $phase = [string]$manifest.loadPhase
    if (($hosts -contains 'runtime') -and ($hosts -notcontains 'editor')) {
        if ($phase -notin @('engine', 'project')) {
            Add-Error "仅 Runtime 插件只允许 engine/project 阶段: $($File.FullName)"
        }
    } elseif (($hosts -contains 'editor') -and ($hosts -notcontains 'runtime')) {
        if ($phase -notin @('project', 'editor')) {
            Add-Error "仅 Editor 插件只允许 project/editor 阶段: $($File.FullName)"
        }
    } elseif ($hosts -contains 'runtime' -and $hosts -contains 'editor') {
        if ($phase -notin @('engine', 'project')) {
            Add-Error "双 Host 插件只允许 engine/project 阶段: $($File.FullName)"
        }
    }
    foreach ($arrayField in @('requires', 'provides', 'capabilities')) {
        [void](Test-StringArray $manifest.$arrayField "插件 $arrayField`: $($File.Name)")
    }
    $id = [string]$manifest.id
    if ([string]::IsNullOrWhiteSpace($id)) {
        Add-Error "插件 id 为空: $($File.FullName)"
    } elseif ($pluginIds.ContainsKey($id)) {
        Add-Error "插件 ID 重复: $id ($($File.FullName), $($pluginIds[$id]))"
    } else {
        $pluginIds[$id] = $File.FullName
    }
    $target = [string]$manifest.buildTarget
    if ($targetOwners.ContainsKey($target)) {
        Add-Error "$Category 插件 target 与现有目标重名: $target ($($File.FullName))"
    } else {
        $targetOwners[$target] = $File.FullName
    }
    return [pscustomobject]@{
        Id = $id
        Target = $target
        Hosts = $hosts
        Phase = $phase
        File = $File.FullName
    }
}

function Test-RuntimeManifestFile([string]$ManifestPath, $ProjectDescriptor, [string]$ProjectRoot) {
    try {
        $manifest = Get-Content -Raw -Encoding UTF8 -LiteralPath $ManifestPath | ConvertFrom-Json
    } catch {
        Add-Error "Runtime manifest JSON 无效: $ManifestPath"
        return
    }
    if ($manifest.schemaVersion -ne 1 -or
        [string]$manifest.projectId -ne [string]$ProjectDescriptor.projectId) {
        Add-Error "Runtime manifest schema 或 projectId 不匹配: $ManifestPath"
        return
    }
    if (-not $manifest.target -or $manifest.target.os -ne 'windows' -or
        $manifest.target.architecture -ne 'x64' -or $manifest.engineApi -ne 1) {
        Add-Error "Runtime manifest 平台/架构/Engine API 不匹配: $ManifestPath"
    }
    $declaredModules = @($ProjectDescriptor.runtime.modules)
    $manifestModules = @($manifest.modules)
    if ($manifestModules.Count -ne $declaredModules.Count) {
        Add-Error "Runtime manifest 模块数量与项目描述不一致: $ManifestPath"
    }
    $manifestRoot = Split-Path -Parent $ManifestPath
    foreach ($declared in $declaredModules) {
        $id = [string]$declared.id
        $entry = $manifestModules | Where-Object { [string]$_.id -eq $id } | Select-Object -First 1
        if (-not $entry) {
            Add-Error "Runtime manifest 缺少模块 $id`: $ManifestPath"
            continue
        }
        $modulePath = Get-ContainedPath $manifestRoot ([string]$entry.path)
        if (-not $modulePath -or -not (Test-Path -LiteralPath $modulePath -PathType Leaf)) {
            Add-Error "Runtime manifest 模块路径无效或不存在: $id -> $($entry.path)"
        }
        if ($entry.abiMajor -ne 2 -or $entry.abiMinor -gt 0) {
            Add-Error "Runtime manifest 模块 ABI 不匹配: $id"
        }
    }
}

$projectCount = 0
$selectedProjectFull = if ($ProjectFile) {
    if ([System.IO.Path]::IsPathRooted($ProjectFile)) {
        [System.IO.Path]::GetFullPath($ProjectFile)
    } else {
        [System.IO.Path]::GetFullPath((Join-Path $repoRoot $ProjectFile))
    }
} else { '' }
if ($selectedProjectFull -and -not (Test-Path -LiteralPath $selectedProjectFull -PathType Leaf)) {
    Add-Error "项目描述不存在: $selectedProjectFull"
}

$projectDirectories = @()
if ($selectedProjectFull) {
    if (Test-Path -LiteralPath $selectedProjectFull -PathType Leaf) {
        if ([string]::Equals(
                [System.IO.Path]::GetExtension($selectedProjectFull),
                '.dsmproj',
                [StringComparison]::OrdinalIgnoreCase)) {
            $projectDirectories = @(Get-Item -LiteralPath (Split-Path -Parent $selectedProjectFull))
        } else {
            Add-Error "ProjectFile 必须使用 .dsmproj 扩展名: $selectedProjectFull"
        }
    }
} else {
    $projectRootPath = Join-Path $repoRoot 'Projects'
    if (Test-Path -LiteralPath $projectRootPath -PathType Container) {
        $projectDirectories = @(
            Get-ChildItem -LiteralPath $projectRootPath -Directory | Sort-Object Name)
    }
}

if ($projectDirectories.Count -gt 0) {
    foreach ($projectDirectory in $projectDirectories) {
        $projectFiles = @(Get-ChildItem -LiteralPath $projectDirectory.FullName -Filter '*.dsmproj' -File)
        if ($projectFiles.Count -eq 0) { continue }
        if ($projectFiles.Count -gt 1) {
            Add-Error "每个项目目录只能有一个 .dsmproj: $($projectDirectory.FullName)"
            continue
        }
        $descriptorFile = $projectFiles[0]
        $projectCount++
        try {
            $descriptor = Get-Content -Raw -Encoding UTF8 -LiteralPath $descriptorFile.FullName | ConvertFrom-Json
        } catch {
            Add-Error "项目描述 JSON 无效: $($descriptorFile.FullName)"
            continue
        }
        if ($descriptor.schemaVersion -ne 1 -or
            [string]::IsNullOrWhiteSpace([string]$descriptor.projectId) -or
            [string]::IsNullOrWhiteSpace([string]$descriptor.displayName)) {
            Add-Error "项目描述必须使用 schemaVersion=1 并提供 projectId/displayName: $($descriptorFile.FullName)"
        }
        foreach ($forbiddenTopLevel in @('modules', 'plugins', 'tools')) {
            if ($descriptor.PSObject.Properties.Name -contains $forbiddenTopLevel) {
                Add-Error "项目描述顶层不得出现 $forbiddenTopLevel，请放入 runtime/editor/build 命名空间: $($descriptorFile.FullName)"
            }
        }
        if (-not $descriptor.runtime -or -not $descriptor.runtime.modules) {
            Add-Error "项目描述缺少 runtime.modules: $($descriptorFile.FullName)"
        } else {
            $moduleEntries = @($descriptor.runtime.modules)
            $ids = @{}
            foreach ($entry in $moduleEntries) {
                $id = [string]$entry.id
                $target = [string]$entry.target
                if ([string]::IsNullOrWhiteSpace($id) -or [string]::IsNullOrWhiteSpace($target)) {
                    Add-Error "runtime.modules 条目缺少 id/target: $($descriptorFile.FullName)"
                    continue
                }
                if ($ids.ContainsKey($id)) {
                    Add-Error "重复 runtime module id: $id"
                } else {
                    $ids[$id] = $true
                }
                if ($targetOwners.ContainsKey($target)) {
                    Add-Error "项目模块 target 重名: $target"
                } else {
                    $targetOwners[$target] = $descriptorFile.FullName
                }
                $sourceDirectory = if ($moduleEntries.Count -eq 1) {
                    Join-Path $projectDirectory.FullName 'Source'
                } else {
                    Join-Path (Join-Path $projectDirectory.FullName 'Source') $target
                }
                if (-not (Test-Path -LiteralPath $sourceDirectory -PathType Container) -or
                    @(Get-ChildItem -LiteralPath $sourceDirectory -Filter '*.cpp' -File).Count -eq 0) {
                    Add-Error "项目 Runtime 模块缺少源码: $target -> $sourceDirectory"
                }
            }
            if ($descriptor.runtime.contentRoot) {
                $contentRoot = Get-ContainedPath $projectDirectory.FullName ([string]$descriptor.runtime.contentRoot)
                if (-not $contentRoot -or -not (Test-Path -LiteralPath $contentRoot -PathType Container)) {
                    Add-Error "项目 runtime.contentRoot 无效: $($descriptorFile.FullName)"
                } elseif ($descriptor.runtime.startupScene) {
                    $startupScene = [string]$descriptor.runtime.startupScene
                    if (-not $startupScene.StartsWith('/Game/', [StringComparison]::Ordinal) -or
                        -not $startupScene.EndsWith('.dsmscene', [StringComparison]::OrdinalIgnoreCase)) {
                        Add-Error "runtime.startupScene 必须使用 /Game/ 下的 .dsmscene: $startupScene"
                    } else {
                        $relativeScene = $startupScene.Substring(6) -replace '/', [System.IO.Path]::DirectorySeparatorChar
                        $scenePath = Get-ContainedPath $contentRoot $relativeScene
                        if (-not $scenePath -or -not (Test-Path -LiteralPath $scenePath -PathType Leaf)) {
                            Add-Error "runtime.startupScene 不存在或越界: $startupScene"
                        }
                    }
                }
            }
        }

        $sourcePlugins = @{}
        $pluginRoot = Join-Path $projectDirectory.FullName 'Plugins'
        if (Test-Path -LiteralPath $pluginRoot -PathType Container) {
            foreach ($manifestFile in @(
                    Get-ChildItem -LiteralPath $pluginRoot -Recurse -Filter '*.dsmplugin.json' -File |
                        Sort-Object FullName)) {
                $plugin = Read-SourcePluginManifest $manifestFile 'project'
                if ($plugin) {
                    if ($sourcePlugins.ContainsKey($plugin.Id)) {
                        Add-Error "项目插件 ID 重复: $($plugin.Id)"
                    } else {
                        $sourcePlugins[$plugin.Id] = $plugin
                    }
                }
            }
        }

        $declaredRuntimePlugins = @{}
        if ($descriptor.runtime -and $descriptor.runtime.plugins) {
            foreach ($declared in @($descriptor.runtime.plugins)) {
                $id = [string]$declared.id
                if ([string]::IsNullOrWhiteSpace($id)) {
                    Add-Error "runtime.plugins 条目缺少 id: $($descriptorFile.FullName)"
                    continue
                }
                if ($declaredRuntimePlugins.ContainsKey($id)) {
                    Add-Error "runtime.plugins 声明重复: $id"
                } else {
                    $declaredRuntimePlugins[$id] = $true
                }
                if (-not $sourcePlugins.ContainsKey($id)) {
                    Add-Error "runtime.plugins 声明的插件没有源码 manifest: $id"
                } elseif ($sourcePlugins[$id].Hosts -notcontains 'runtime') {
                    Add-Error "runtime.plugins 声明的插件未提供 runtime host: $id"
                }
            }
        }

        $declaredEditorPlugins = @{}
        if ($descriptor.editor -and $descriptor.editor.plugins) {
            foreach ($declared in @($descriptor.editor.plugins)) {
                $id = [string]$declared.id
                if ([string]::IsNullOrWhiteSpace($id)) {
                    Add-Error "editor.plugins 条目缺少 id: $($descriptorFile.FullName)"
                    continue
                }
                if ($declaredEditorPlugins.ContainsKey($id)) {
                    Add-Error "editor.plugins 声明重复: $id"
                } else {
                    $declaredEditorPlugins[$id] = $true
                }
                if (-not $sourcePlugins.ContainsKey($id)) {
                    Add-Error "editor.plugins 声明的插件没有源码 manifest: $id"
                } elseif ($sourcePlugins[$id].Hosts -notcontains 'editor') {
                    Add-Error "editor.plugins 声明的插件未提供 editor host: $id"
                }
            }
        }

        foreach ($id in $sourcePlugins.Keys) {
            $plugin = $sourcePlugins[$id]
            if (-not $declaredRuntimePlugins.ContainsKey($id) -and
                -not $declaredEditorPlugins.ContainsKey($id)) {
                Add-Error "项目存在未在 runtime.plugins 或 editor.plugins 声明的插件: $id"
            }
            if ($plugin.Hosts -contains 'runtime' -and
                -not $declaredRuntimePlugins.ContainsKey($id)) {
                Add-Error "项目 Runtime 插件未在 runtime.plugins 声明: $id"
            }
            if ($plugin.Hosts -contains 'editor' -and
                -not $declaredEditorPlugins.ContainsKey($id)) {
                Add-Error "项目 Editor 插件未在 editor.plugins 声明: $id"
            }
        }

        if ($descriptor.build) {
            foreach ($group in @('tools')) {
                $groupIds = @{}
                foreach ($entry in @($descriptor.build.$group)) {
                    if ($null -eq $entry) { continue }
                    $id = [string]$entry.id
                    $target = [string]$entry.target
                    $source = [string]$entry.source
                    if ([string]::IsNullOrWhiteSpace($id) -or
                        [string]::IsNullOrWhiteSpace($target) -or
                        [string]::IsNullOrWhiteSpace($source)) {
                        Add-Error "build.$group 条目缺少 id/target/source: $($descriptorFile.FullName)"
                        continue
                    }
                    if ($groupIds.ContainsKey($id)) {
                        Add-Error "build.$group id 重复: $id"
                    } else {
                        $groupIds[$id] = $true
                    }
                    if ($targetOwners.ContainsKey($target)) {
                        Add-Error "项目 $group target 重名: $target"
                    } else {
                        $targetOwners[$target] = $descriptorFile.FullName
                    }
                    $sourcePath = Get-ContainedPath $projectDirectory.FullName $source
                    if (-not $sourcePath -or -not (Test-Path -LiteralPath $sourcePath -PathType Container)) {
                        Add-Error "项目目标源码目录不存在或越界: $source"
                    }
                }
            }
        }

        if (-not $SkipRuntimeManifest) {
            $runtimeManifestFiles = @(
                Get-ChildItem -LiteralPath $projectDirectory.FullName -Recurse -Filter '*.runtime.json' -File |
                    Where-Object { $_.FullName -notmatch '[\\/]Intermediate[\\/]' })
            if (-not [string]::IsNullOrWhiteSpace($ConfigurationDirectory)) {
                $runtimeManifestFiles = @(
                    $runtimeManifestFiles |
                        Where-Object { $_.Directory.Name -eq $ConfigurationDirectory })
            }
            foreach ($generatedManifest in $runtimeManifestFiles) {
                Test-RuntimeManifestFile $generatedManifest.FullName $descriptor $projectDirectory.FullName
            }
        }
    }
}

if ($RuntimeManifest -and -not $SkipRuntimeManifest) {
    $runtimeManifestFull = if ([System.IO.Path]::IsPathRooted($RuntimeManifest)) {
        [System.IO.Path]::GetFullPath($RuntimeManifest)
    } else {
        [System.IO.Path]::GetFullPath((Join-Path $repoRoot $RuntimeManifest))
    }
    if (-not (Test-Path -LiteralPath $runtimeManifestFull -PathType Leaf)) {
        Add-Error "RuntimeManifest 不存在: $runtimeManifestFull"
    } elseif ($selectedProjectFull -and (Test-Path -LiteralPath $selectedProjectFull -PathType Leaf)) {
        $selectedDescriptor = Get-Content -Raw -Encoding UTF8 -LiteralPath $selectedProjectFull | ConvertFrom-Json
        Test-RuntimeManifestFile $runtimeManifestFull $selectedDescriptor (Split-Path -Parent $selectedProjectFull)
    }
}

$enginePluginsPath = Join-Path $repoRoot 'Engine/Plugins'
if (Test-Path -LiteralPath $enginePluginsPath -PathType Container) {
    foreach ($manifestFile in @(
            Get-ChildItem -LiteralPath $enginePluginsPath -Recurse -Filter '*.dsmplugin.json' -File |
                Sort-Object FullName)) {
        [void](Read-SourcePluginManifest $manifestFile 'engine')
    }
}

$manifestPath = if ($hasManifest) { (Resolve-Path -LiteralPath $Manifest).Path } else { $null }
$result = [ordered]@{
    ok = ($errors.Count -eq 0)
    manifest = $manifestPath
    moduleCount = $modules.Count
    projectCount = $projectCount
    pluginCount = $pluginIds.Count
    errors = @($errors)
}

if ($Json) {
    $result | ConvertTo-Json -Depth 8
} else {
    if ($result.ok) {
        if ($hasManifest) {
            Write-Output "模块图检查通过：$($result.moduleCount) 个 Engine 模块，$projectCount 个项目，$($pluginIds.Count) 个插件"
        } else {
            Write-Output "模块图检查通过：$projectCount 个项目，$($pluginIds.Count) 个插件（尚未加载 CMake 生成的模块图）"
        }
    } else {
        $errors | ForEach-Object { Write-Error $_ }
    }
}
if (-not $result.ok) { exit 1 }
