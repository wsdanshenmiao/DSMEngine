set_project("DSMEngine")

if is_os("windows") then
    add_defines("UNICODE")
    add_defines("_UNICODE")
    add_defines("SPDLOG_WCHAR_TO_UTF8_SUPPORT")
    add_defines("SPDLOG_UTF8_TO_WCHAR_CONSOLE")
end

add_rules("mode.debug", "mode.release")
set_languages("c11", "cxx23")
set_toolchains("msvc")
set_encodings("utf-8")
set_runtimes(is_mode("debug") and "MDd" or "MD")

option("dsm_streamline")
    set_default(true)
    set_showmenu(true)
    set_description("Enable NVIDIA Streamline and DLSS support")
option_end()

local configName = is_mode("debug") and "Debug" or "Release"
local streamlineEnabled = has_config("dsm_streamline")
local runtimeSuffix = streamlineEnabled and "" or "-Capture"
binDir = path.join(os.projectdir(), "bin", string.lower(configName))
engineBinDir = path.join(os.projectdir(), "build", "engine", configName .. runtimeSuffix)
thirdPartyBinDir = path.join(os.projectdir(), "build", "thirdparty", configName .. runtimeSuffix)
streamlineRuntimeDir = path.join(
    os.projectdir(), "Engine", "ThirdParty", "Streamline", "bin", "x64")

local function find_target_dependency(target, name, visited)
    visited = visited or {}
    if visited[target:name()] then
        return nil
    end
    visited[target:name()] = true

    local dependency = target:dep(name)
    if dependency then
        return dependency
    end
    for _, child in pairs(target:deps()) do
        dependency = find_target_dependency(child, name, visited)
        if dependency then
            return dependency
        end
    end
    return nil
end

local function copy_runtime_file(os_api, targetDir, filepath)
    if filepath and os_api.isfile(filepath) then
        os_api.cp(filepath, targetDir)
    end
end

local explicit_data_exports = {
    ["?sm_GlobalContext@DSMEngine@DSM@@2UEngineGlobalContext@2@A"] = true,
    ["?sm_Enable@PostEffectManager@DSM@@2_NA"] = true,
    ["?sm_Setting@Shadows@DSM@@2UShadowSetting@2@A"] = true,
    ["?sm_Active@Shadows@DSM@@0PEAV12@EA"] = true,
    ["?sm_Settings@TaaPass@DSM@@0UTaaSettings@12@A"] = true
}

function dsm_export_filter(symbol)
    if explicit_data_exports[symbol] or symbol:find("=") then
        return false
    end
    if symbol:startswith("__") or symbol:startswith("??_G") or symbol:startswith("??_E") then
        return false
    end
    return true
end

function streamline_runtime_files()
    local dllNames = {
        "NvLowLatencyVk.dll",
        "nvngx_dlss.dll",
        "sl.common.dll",
        "sl.dlss.dll",
        "sl.interposer.dll",
        "sl.pcl.dll"
    }
    local dllPaths = {}
    for _, dllName in ipairs(dllNames) do
        table.insert(dllPaths, path.join(streamlineRuntimeDir, dllName))
    end
    return dllPaths
end

function stage_runtime_dependencies(target, dependencyNames, extraRuntimeFiles)
    after_build(function(target)
        local targetDir = target:targetdir()
        for _, name in ipairs(dependencyNames) do
            local dependency = find_target_dependency(target, name)
            if dependency then
                copy_runtime_file(os, targetDir, dependency:targetfile())
                copy_runtime_file(
                    os,
                    targetDir,
                    path.join(dependency:targetdir(), dependency:name() .. ".pdb"))
            end
        end

        for _, runtimeFile in ipairs(extraRuntimeFiles or {}) do
            copy_runtime_file(os, targetDir, runtimeFile)
        end

        local packageTargets = {target, find_target_dependency(target, "DSMEngine")}
        for _, packageTarget in ipairs(packageTargets) do
            if packageTarget then
                for _, package in pairs(packageTarget:pkgs()) do
                    if package:name() == "directxshadercompiler" then
                        for _, dll in ipairs(os.files(path.join(package:installdir(), "bin", "*.dll"))) do
                            copy_runtime_file(os, targetDir, dll)
                        end
                    end
                end
            end
        end
    end)
end

if is_mode("debug") then
    set_symbols("debug")
    set_optimize("none")
end
-- 自定义构建规则

-- 添加系统依赖库。
add_syslinks("d3d12", "dxgi", "d3dcompiler", "dxguid", "user32", "comdlg32")

-- DXC 运行库（dxcompiler.dll / dxil.dll）改由 xmake 包 directxshadercompiler 提供，
-- 见 Engine/ThirdParty/xmake.lua。包只提供库与头文件，构建期不再向输出目录复制 DLL。

includes("Engine/ThirdParty")
includes("Engine")
includes("Projects/PBR")
includes("Projects/RayTracing")
includes("Projects/GaussianSplatting")
includes("Tests")
