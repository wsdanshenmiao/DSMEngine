add_executable(DSMEngineHost
    "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/RuntimeHostSupport.cpp")
target_compile_features(DSMEngineHost PRIVATE cxx_std_23)
target_compile_options(DSMEngineHost PRIVATE /utf-8)
target_include_directories(DSMEngineHost PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Public"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/RenderCore/Public")
target_link_libraries(DSMEngineHost PRIVATE
    DSMEngineProjectSdk
    EngineJson)
set_target_properties(DSMEngineHost PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}"
    PDB_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}")

dsm_register_engine_target(
    TARGET DSMEngineHost
    ID DSMEngineHost
    TYPE executable
    ROLE host
    OUTPUT_NAME DSMEngine
    PUBLIC_DEPS DSMEngineRuntime)
dsm_stage_target_closure(DSMEngineHost DSMEngineHost)
