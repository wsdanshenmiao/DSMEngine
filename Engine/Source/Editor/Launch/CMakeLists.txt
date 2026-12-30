add_executable(DSMEditorHost
    "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Launch/RuntimeHostSupport.cpp")
target_compile_features(DSMEditorHost PRIVATE cxx_std_23)
target_compile_options(DSMEditorHost PRIVATE /utf-8)
target_include_directories(DSMEditorHost PRIVATE
    "${CMAKE_SOURCE_DIR}/Engine/Source/Editor/Public"
    "${CMAKE_SOURCE_DIR}/Engine"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Launch"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Core/Public"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Framework/Public/Common"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Framework/Public/Ecs"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Framework/Public/Gameplay"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Render/Public"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/RenderCore/Public"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/EngineRuntime/Public")
target_link_libraries(DSMEditorHost PRIVATE
    DSMEditor
    DSMImGui
    DSMEngineRuntime
    EngineJson)
set_target_properties(DSMEditorHost PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}"
    PDB_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}")

dsm_register_engine_target(
    TARGET DSMEditorHost
    ID DSMEditorHost
    TYPE executable
    ROLE host
    OUTPUT_NAME DSMEditorHost
    PUBLIC_DEPS DSMEditor DSMImGui DSMEngineRuntime
    EXTERNAL_SYSTEMS ImGui)
dsm_stage_target_closure(DSMEditorHost DSMEditorHost)
