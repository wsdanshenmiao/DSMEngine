local configName = is_mode("debug") and "Debug" or "Release"
local targetConfig = configName .. (has_config("dsm_streamline") and "" or "-Capture")

target("PBR")
    set_kind("binary")
    set_targetdir(path.join(os.projectdir(), "Projects", "PBR", "Binaries", targetConfig))

    add_deps("DSMEngine", "DSMEditor")
    add_includedirs(path.join(os.projectdir(), "Engine", "Source"), {public = true})
    add_includedirs(path.join(os.projectdir(), "Engine"), {public = true})
    add_files("Source/PBR/**.cpp")
    add_headerfiles("Source/PBR/**.h")
    stage_runtime_dependencies(
        target,
        {"EngineThirdParty", "DSMEngine", "DSMEditor"},
        has_config("dsm_streamline") and streamline_runtime_files() or {})

target_end()
