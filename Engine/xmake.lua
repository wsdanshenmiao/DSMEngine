local enableStreamline = has_config("dsm_streamline")
local streamlineLinks = enableStreamline and { "sl.interposer" } or {}

local function isNewerThan(source, destination)
    return not os.isfile(destination) or os.mtime(source) > os.mtime(destination)
end

local function enableStaticRuntimeExports()
    local configName = is_mode("debug") and "Debug" or "Release"
    local configSuffix = has_config("dsm_streamline") and "" or "-Capture"
    local exportDef = path.join(
        os.projectdir(),
        "build",
        ".gens",
        "static-runtime",
        configName .. configSuffix,
        "DSMEngine",
        "DSMEngine.def")
    local exportScript = path.join(
        os.projectdir(),
        "Tools",
        "GenerateStaticLibraryExportDef.ps1")

    add_shflags("/DEF:" .. exportDef, { force = true })

    before_link(function(target)
        local core = target:dep("DSMEngineCore")
        assert(core, "DSMEngine 缺少 DSMEngineCore 依赖")
        target:add("shflags", "/WHOLEARCHIVE:" .. core:targetfile(), { force = true })
        if not isNewerThan(core:targetfile(), exportDef) and
            not isNewerThan(exportScript, exportDef) then
            return
        end
        os.execv("powershell.exe", {
            "-NoProfile",
            "-ExecutionPolicy",
            "Bypass",
            "-File",
            exportScript,
            "-InputLibrary",
            core:targetfile(),
            "-OutputFile",
            exportDef
        })
    end)
end

target("DSMEngineCore")
    set_kind("static")
    set_targetdir(engineBinDir)
    add_defines("DSMENGINE_EXPORTS")

    add_deps("EngineThirdParty")
    add_packages("assimp")
    -- 提供 <dxcapi.h>、dxcompiler.lib，并让 dxcompiler.dll / dxil.dll 进入运行环境。
    add_packages("directxshadercompiler")
    add_links("dxcompiler")
    add_defines("DSM_ENABLE_STREAMLINE=" .. (enableStreamline and "1" or "0"))
    add_includedirs(path.join(os.projectdir(), "Engine", "ThirdParty", "Streamline", "include"), {public = true})
    add_linkdirs(path.join(os.projectdir(), "Engine", "ThirdParty", "Streamline", "lib", "x64"))
    add_links(streamlineLinks)

    add_includedirs(path.join(os.projectdir(), "Engine", "Source"), {public = true})
    add_includedirs(path.join(os.projectdir(), "Engine"), {public = true})
    add_files("Source/Runtime/**.cpp")
    add_headerfiles("Source/Runtime/**.h")
target_end()

target("DSMEngine")
    set_kind("shared")
    set_targetdir(engineBinDir)
    add_defines("DSMENGINE_EXPORTS")

    add_deps("DSMEngineCore", { inherit = false })
    add_deps("EngineThirdParty")
    add_packages("assimp")
    add_packages("directxshadercompiler")
    add_links("dxcompiler")
    add_linkdirs(path.join(os.projectdir(), "Engine", "ThirdParty", "Streamline", "lib", "x64"))
    add_links(streamlineLinks)
    add_includedirs(path.join(os.projectdir(), "Engine", "Source"), {public = true})
    add_includedirs(path.join(os.projectdir(), "Engine"), {public = true})
    add_files("Source/EngineModule.cpp")
    enableStaticRuntimeExports()
target_end()

target("DSMEditor")
    set_kind("shared")
    set_targetdir(engineBinDir)
    add_rules("utils.symbols.export_all", {
        export_classes = true,
        export_filter = dsm_export_filter
    })
    add_defines("DSMEDITOR_EXPORTS")

    add_deps("DSMEngine", "EngineThirdParty")
    add_includedirs(path.join(os.projectdir(), "Engine", "Source"), {public = true})
    add_includedirs(path.join(os.projectdir(), "Engine"), {public = true})
    add_files("Source/Editor/**.cpp")
    add_headerfiles("Source/Editor/**.h")
target_end()
