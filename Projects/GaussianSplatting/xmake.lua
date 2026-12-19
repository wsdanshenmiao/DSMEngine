target("GaussianSplatting")
    set_kind("binary")
    set_targetdir(path.join(os.projectdir(), "Projects", "GaussianSplatting", "Binaries", is_mode("debug") and "Debug" or "Release"))

    add_deps("DSMEngine", "DSMEditor")
    add_includedirs("Source/GaussianSplatting", {public = true})
    add_includedirs(path.join(os.projectdir(), "Engine", "Source"), {public = true})
    add_includedirs(path.join(os.projectdir(), "Engine"), {public = true})
    add_files("Source/GaussianSplatting/**.cpp")
    add_headerfiles("Source/GaussianSplatting/**.h")
    stage_runtime_dependencies(
        target,
        {"EngineThirdParty", "DSMEngine", "DSMEditor"},
        has_config("dsm_streamline") and streamline_runtime_files() or {})

target_end()
