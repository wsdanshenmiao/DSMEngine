    target("VirtualFileSystemTests")
        set_kind("binary")
        set_targetdir(path.join(os.projectdir(), "build", "verification", "virtual-path-2026-09-28"))
        add_deps("DSMEngine")
        add_includedirs(path.join(os.projectdir(), "Engine", "Source"), {public = true})
        add_includedirs(path.join(os.projectdir(), "Engine"), {public = true})
        add_files("VirtualFileSystem/VirtualFileSystemTests.cpp")
        stage_runtime_dependencies(
            target,
            {"EngineThirdParty", "DSMEngine"},
            has_config("dsm_streamline") and streamline_runtime_files() or {})
    target_end()

    target("TemporalAATests")
        set_kind("binary")
        set_targetdir(path.join(os.projectdir(), "build", "verification", "temporal-aa"))
        add_deps("DSMEngine")
        add_includedirs(path.join(os.projectdir(), "Engine", "Source"))
        add_includedirs(path.join(os.projectdir(), "Engine"))
        add_files("TemporalAA/TemporalAATests.cpp")
        stage_runtime_dependencies(
            target,
            {"EngineThirdParty", "DSMEngine"},
            has_config("dsm_streamline") and streamline_runtime_files() or {})
    target_end()

    target("SceneBoundsTests")
        set_kind("binary")
        set_targetdir(path.join(os.projectdir(), "build", "verification", "scene-bounds"))
        set_objectdir(path.join(os.projectdir(), "build", "verification", "scene-bounds", "obj"))
        add_deps("DSMEngine")
        add_includedirs(path.join(os.projectdir(), "Engine", "Source"))
        add_includedirs(path.join(os.projectdir(), "Engine"))
        add_files("SceneBounds/SceneBoundsTests.cpp")
        stage_runtime_dependencies(
            target,
            {"EngineThirdParty", "DSMEngine"},
            has_config("dsm_streamline") and streamline_runtime_files() or {})
    target_end()

    target("ShaderCacheTests")
        set_kind("binary")
        set_targetdir(path.join(os.projectdir(), "build", "verification", "shader-cache"))
        add_deps("DSMEngine")
        add_includedirs(path.join(os.projectdir(), "Engine", "Source"))
        add_includedirs(path.join(os.projectdir(), "Engine"))
        add_files("ShaderCache/ShaderCacheTests.cpp")
        stage_runtime_dependencies(
            target,
            {"EngineThirdParty", "DSMEngine"},
            has_config("dsm_streamline") and streamline_runtime_files() or {})
    target_end()

    target("RenderGraphCompilerTests")
        set_kind("binary")
        set_targetdir(path.join(os.projectdir(), "build", "verification", "render-graph"))
        add_deps("DSMEngine")
        add_includedirs(path.join(os.projectdir(), "Engine", "Source"))
        add_includedirs(path.join(os.projectdir(), "Engine"))
        add_files("RenderGraph/RenderGraphCompilerTests.cpp")
        stage_runtime_dependencies(
            target,
            {"EngineThirdParty", "DSMEngine"},
            has_config("dsm_streamline") and streamline_runtime_files() or {})
    target_end()

    target("RenderGraphTests")
        set_kind("binary")
        set_targetdir(path.join(os.projectdir(), "build", "verification", "render-graph"))
        add_deps("DSMEngine")
        add_includedirs(path.join(os.projectdir(), "Engine", "Source"))
        add_includedirs(path.join(os.projectdir(), "Engine"))
        add_files("RenderGraph/RenderGraphTests.cpp")
        stage_runtime_dependencies(
            target,
            {"EngineThirdParty", "DSMEngine"},
            has_config("dsm_streamline") and streamline_runtime_files() or {})
    target_end()
